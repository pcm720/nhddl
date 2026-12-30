#include "dprintf.h"
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <kernel.h>
#include <sifrpc.h>
#include <startup.h>
#include <stdint.h>
#include <string.h>
#include <syscallnr.h>
#include <unistd.h>

extern char USER_MEM_START_ADDR[], ELF_STAGE_START_ADDR[];

static uintptr_t launchStageEnd __attribute__((section(".bss.bram")));
static uintptr_t launchMemoryEnd __attribute__((section(".bss.bram")));
static struct sargs launchArgs __attribute__((section(".bss.bram")));

static inline __attribute__((always_inline)) void wipeMemory(uintptr_t start, uintptr_t end) {
  for (uintptr_t address = start; address < end; address += 64) {
    asm volatile("sq $0, 0(%0)\n"
                 "sq $0, 16(%0)\n"
                 "sq $0, 32(%0)\n"
                 "sq $0, 48(%0)\n"
                 :
                 : "r"(address)
                 : "memory");
  }
}

static int stageELF(int fd, uintptr_t memoryEnd) {
  // The packed and unpacked Neutrino load segments leave this range free
  uintptr_t start = (uintptr_t)ELF_STAGE_START_ADDR;
  off_t fileSize = lseek(fd, 0, SEEK_END);
  if (fileSize < 0)
    return -EIO;
  if ((size_t)fileSize < sizeof(Elf32_Ehdr))
    return -ENOEXEC;
  size_t size = fileSize;
  // Align to 64 bytes for wipeMemory
  size_t stageSize = (size + 64 - 1) & ~(size_t)(64 - 1);

  // Read ELF into the buffer
  if (lseek(fd, 0, SEEK_SET) != 0)
    return -EIO;
  uint8_t *dest = (void *)start;
  while (size) {
    ssize_t count = read(fd, dest, size);
    if (count <= 0)
      return -EIO;
    dest += count;
    size -= (size_t)count;
  }

  // Make sure the file we read has valid magic
  const Elf32_Ehdr *elf = (const Elf32_Ehdr *)start;
  if (memcmp(elf->e_ident, ELFMAG, SELFMAG))
    return -ENOEXEC;

  launchStageEnd = start + stageSize;
  launchMemoryEnd = memoryEnd;
  return 0;
}

static inline __attribute__((always_inline)) uintptr_t loadELF(uintptr_t elfMem) {
  const Elf32_Ehdr *elf = (const Elf32_Ehdr *)elfMem;
  const Elf32_Phdr *segments = (const Elf32_Phdr *)(elfMem + elf->e_phoff);

  for (unsigned int i = 0; i < elf->e_phnum; i++) {
    // Copy program segments at their target addresses
    const Elf32_Phdr *segment = &segments[i];
    if (segment->p_type != PT_LOAD)
      continue;

    const uint8_t *src = (const uint8_t *)(elfMem + segment->p_offset);
    volatile uint8_t *dest = (volatile uint8_t *)(uintptr_t)segment->p_vaddr;
    for (size_t j = 0; j < segment->p_filesz; j++)
      dest[j] = src[j];
  }

  return elf->e_entry;
}

static inline __attribute__((always_inline)) void BRAM_FlushCache(int operation) {
  register int a0 asm("a0") = operation;
  asm volatile("li $3, %[nr]; syscall" : "+r"(a0) : [nr] "n"(__NR_FlushCache) : "v0", "v1", "memory");
}

__attribute__((used, noreturn, section(".text.bram"))) static void launchFromBRAM(void) {
  uintptr_t start = (uintptr_t)ELF_STAGE_START_ADDR;

  // Wipe user RAM before loading the segments
  wipeMemory((uintptr_t)USER_MEM_START_ADDR, start);
  wipeMemory(launchStageEnd, launchMemoryEnd);
  uintptr_t entry = loadELF(start);
  wipeMemory(start, launchStageEnd);

  BRAM_FlushCache(WRITEBACK_DCACHE);
  BRAM_FlushCache(INVALIDATE_ICACHE);

  register void *a0 asm("a0") = (void *)entry;
  register void *a1 asm("a1") = 0x0;
  register int a2 asm("a2") = launchArgs.argc;
  register char **a3 asm("a3") = launchArgs.argv;
  asm volatile("li $3, %[nr]; syscall" : "+r"(a0), "+r"(a1), "+r"(a2), "+r"(a3) : [nr] "n"(__NR__ExecPS2) : "v0", "v1", "memory");

  register int exitCode asm("a0") = -1;
  asm volatile("li $3, %[nr]; syscall" : "+r"(exitCode) : [nr] "n"(__NR_KExit) : "v0", "v1", "memory");
  __builtin_trap();
}

__attribute__((noinline, noreturn, section(".text.bram"))) static void launchOnBRAMStack(void) {
  asm volatile(".set push\n"
               ".set noreorder\n"
               "lui $sp, %%hi(__launch_stack_top)\n"
               "j launchFromBRAM\n"
               "addiu $sp, $sp, %%lo(__launch_stack_top)\n"
               ".set pop\n"
               :
               :
               : "memory");
  __builtin_unreachable();
}

// Copy the arguments to BRAM
static int copyLaunchArgs(int argc, char *argv[]) {
  // PS2SDK buffers reserve space only for 16 arguments and 256 bytes total
  if ((unsigned int)argc > MAX_ARGS)
    return -E2BIG;

  size_t size = 0;
  for (int i = 0; i < argc; i++)
    size += strlen(argv[i]) + 1;
  if (size > MAX_ARGLEN)
    return -E2BIG;

  char *dest = launchArgs.payload;
  for (int i = 0; i < argc; i++) {
    launchArgs.argv[i] = dest;
    dest = stpcpy(dest, argv[i]) + 1;
  }
  launchArgs.argc = argc;
  return 0;
}

int launchELF(int argc, char *argv[]) {
  int res = copyLaunchArgs(argc, argv);
  if (res)
    return res;

  int fd = open(argv[0], O_RDONLY);
  if (fd < 0)
    res = fd;
  else {
    res = stageELF(fd, (uintptr_t)GetMemorySize());
    close(fd);
  }
  if (res) {
    displayFatalError("Failed to load neutrino.elf: %d\n", res);
    __builtin_trap();
  }

  sceSifExitRpc();
  TerminateLibrary();
  // Switch to BRAM stack before wiping NHDDL memory
  launchOnBRAMStack();
}
