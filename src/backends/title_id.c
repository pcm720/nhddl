// Gets title ID from PS2 DVD
#include "dprintf.h"
#include <errno.h>
#include <fcntl.h>
#include <ps2sdkapi.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

//
// This code is based on isofs.irx and title ID parsing code from Neutrino
//

#define SECTOR_SIZE 2048
#define TOC_LBA 16
#define SYSTEM_CNF_NAME "SYSTEM.CNF;1"

struct dirTOCEntry {
  uint8_t length;
  uint8_t extAttrLength;
  uint32_t fileLBA;         // 2
  uint32_t fileLBA_bigend;  // 6
  uint32_t fileSize;        // 10
  uint32_t fileSize_bigend; // 14
  uint8_t dateStamp[6];     // 18
  uint8_t reserved1;        // 24
  uint8_t fileProperties;   // 25
  uint8_t reserved2[6];     // 26
  uint8_t filenameLength;   // 32
  char filename[128];       // 33
} __attribute__((packed));

static unsigned char iso_buf[SECTOR_SIZE];

// Reads Primary Volume Descriptor from specified LBA and extracts root directory LBA
static int getPVD(int fd, uint32_t *lba, uint32_t *length);
// Retrieves SYSTEM.CNF TOC entry using specified root directory TOC
static struct dirTOCEntry *getTOCEntry(int fd, uint32_t tocLBA, uint32_t tocLength);

// Loads SYSTEM.CNF from ISO and extracts title ID
char *getTitleID(const char *path) {
  // Open ISO
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    DPRINTF("backends/title_id: warning: %s: Failed to open file: %d\n", path, fd);
    return NULL;
  }

  // Get location of root directory entry
  uint32_t rootLBA = 0;
  uint32_t rootLength = 0;
  if (getPVD(fd, &rootLBA, &rootLength)) {
    DPRINTF("backends/title_id: warning: %s: Failed to parse ISO PVD\n", path);
    close(fd);
    return NULL;
  }

  // Get SYSTEM.CNF entry
  struct dirTOCEntry *tocEntry = getTOCEntry(fd, rootLBA, rootLength);
  if (tocEntry == NULL) {
    DPRINTF("backends/title_id: warning: %s: Failed to find SYSTEM.CNF\n", path);
    close(fd);
    return NULL;
  }

  // Read SYSTEM.CNF into the sector buffer with room for the terminator
  int64_t res = lseek64(fd, (int64_t)tocEntry->fileLBA * SECTOR_SIZE, SEEK_SET);
  if (res < 0) {
    DPRINTF("backends/title_id: warning: %s: Failed to seek to SYSTEM.CNF\n", path);
    close(fd);
    return NULL;
  }
  size_t size = tocEntry->fileSize;
  if (!size || size >= sizeof(iso_buf) || read(fd, iso_buf, size) != (ssize_t)size) {
    DPRINTF("backends/title_id: warning: %s: Failed to read SYSTEM.CNF\n", path);
    close(fd);
    return NULL;
  }
  close(fd);
  iso_buf[size] = '\0';

  const char *boot2Arg = strstr((const char *)iso_buf, "BOOT2");
  if (boot2Arg == NULL) {
    DPRINTF("backends/title_id: warning: %s: BOOT2 not found in SYSTEM.CNF\n", path);
    return NULL;
  }

  // Get the ELF file name from BOOT2
  static const char bootDevice[] = "cdrom0:\\";
  const char *name = strstr(boot2Arg, bootDevice);
  if (name) {
    name += sizeof(bootDevice) - 1;
    if (strcspn(name, "; \t\r\n/\\") == 11 && name[11] == ';')
      return strndup(name, 11);
  }
  DPRINTF("backends/title_id: warning: %s: File name not found in SYSTEM.CNF\n", path);
  return NULL;
}

// Reads Primary Volume Descriptor from specified LBA and extracts root directory LBA
static int getPVD(int fd, uint32_t *lba, uint32_t *length) {
  // Seek to PVD LBA
  int64_t res = lseek64(fd, (int64_t)TOC_LBA * SECTOR_SIZE, SEEK_SET);
  if (res < 0) {
    return -EIO;
  }
  // Read the sector
  if (read(fd, iso_buf, SECTOR_SIZE) == SECTOR_SIZE) {
    // Make sure the sector contains PVD (type code 1, identifier CD001)
    if ((iso_buf[0x00] == 1) && (!memcmp(&iso_buf[0x01], "CD001", 5))) {
      // Read root directory entry and get LBA and length
      struct dirTOCEntry *tocEntryPointer = (struct dirTOCEntry *)&iso_buf[0x9c];
      *lba = tocEntryPointer->fileLBA;
      *length = tocEntryPointer->fileSize;
      return 0;
    } else {
      return -EINVAL;
    }
  }
  return -EIO;
}

// Retrieves SYSTEM.CNF TOC entry using specified root directory TOC
static struct dirTOCEntry *getTOCEntry(int fd, uint32_t tocLBA, uint32_t tocLength) {
  // Read TOC entries
  int64_t res = 0;
  while (tocLength > 0) {
    // Seek to next LBA
    res = lseek64(fd, (int64_t)tocLBA * SECTOR_SIZE, SEEK_SET);
    if (res < 0) {
      return NULL;
    }
    // Read the sector
    if (read(fd, iso_buf, SECTOR_SIZE) != SECTOR_SIZE) {
      return NULL;
    }

    // Read directory entries until the end of sector
    size_t sectorLength = tocLength < SECTOR_SIZE ? tocLength : SECTOR_SIZE;
    const size_t headerLength = offsetof(struct dirTOCEntry, filename);
    size_t tocPos = 0;
    while (sectorLength - tocPos >= headerLength) {
      struct dirTOCEntry *tocEntryPointer = (struct dirTOCEntry *)&iso_buf[tocPos];
      size_t entryLength = tocEntryPointer->length;
      if (entryLength < headerLength || entryLength > sectorLength - tocPos)
        break;

      size_t nameLength = tocEntryPointer->filenameLength;
      if (nameLength == sizeof(SYSTEM_CNF_NAME) - 1 && nameLength <= entryLength - headerLength &&
          !memcmp(SYSTEM_CNF_NAME, tocEntryPointer->filename, nameLength))
        return tocEntryPointer;

      tocPos += entryLength;
    }

    // Get next sector LBA
    tocLength -= sectorLength;
    tocLBA++;
  }

  return NULL;
}
