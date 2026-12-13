#include "devices/devices.h"
#include "config/config.h"
#include "config/netconfig.h"
#include "devices/hdd.h"
#include "devices/pad.h"
#include "devices/utils.h"
#include "dprintf.h"
#include "net/dhcp/include/result.h" // IOP module import
#include <debug.h>
#include <errno.h>
#include <fcntl.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <kernel.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>

// Macros for loading embedded IOP modules
#define IRX_DEFINE(mod)                                                                                                                              \
  extern unsigned char mod##_irx[] __attribute__((aligned(16)));                                                                                     \
  extern uint32_t size_##mod##_irx

// Defines moduleList entry for embedded module
#define INT_MODULE(mod, device, argFunc, conflicting) {#mod, mod##_irx, &size_##mod##_irx, 0, NULL, argFunc, device, conflicting}

// Embedded IOP modules
IRX_DEFINE(iomanX);
IRX_DEFINE(fileXio);
IRX_DEFINE(sio2man);
IRX_DEFINE(mcman);
IRX_DEFINE(mcserv);
IRX_DEFINE(freepad);
IRX_DEFINE(mmceman);
IRX_DEFINE(ps2dev9);
IRX_DEFINE(bdm);
IRX_DEFINE(bdmfs_fatfs);
IRX_DEFINE(ata_bd);
IRX_DEFINE(usbd_mini);
IRX_DEFINE(usbmass_bd_mini);
IRX_DEFINE(mx4sio_bd_mini);
IRX_DEFINE(iLinkman);
IRX_DEFINE(IEEE1394_bd_mini);
IRX_DEFINE(smap);
IRX_DEFINE(dhcp);
IRX_DEFINE(ministack);
IRX_DEFINE(udpfs_ioman);
IRX_DEFINE(ps2hdd_osd);
IRX_DEFINE(ps2fs);
#ifdef ENABLE_PRINTF
IRX_DEFINE(ppctty);
#endif

// Function used to initialize module arguments.
// Must set argLength and return non-null pointer to a argument string if successful.
// Returned pointer must point to dynamically allocated memory
typedef char *(*moduleArgFunc)(uint32_t *argLength);

typedef struct ModuleListEntry {
  char *name;                     // Module name
  unsigned char *irx;             // Pointer to IRX module
  uint32_t *size;                 // IRX size. Uses pointer to avoid compilation issues with internal modules
  uint32_t argLength;             // Total length of argument string
  char *argStr;                   // Module arguments
  moduleArgFunc argumentFunction; // Function used to initialize module arguments
  DeviceType type;                // Device type
  DeviceType conflictingDevices;  // Device types that conflict with this module (e.g. Device_MMCE for mx4sio)
} ModuleListEntry;

// Used to keep track of loaded devices and modules
uint32_t loadedModules = -1;
uint32_t loadedDevices = 0;

// Initializes SMAP arguments
char *initMinistackArguments(uint32_t *argLength);
// Initializes PS2HDD arguments
char *initPS2HDDArguments(uint32_t *argLength);
// Initializes PS2FS arguments
char *initPS2FSArguments(uint32_t *argLength);

// List of modules to load
static ModuleListEntry moduleList[] = {
//
// Base modules
//
#ifdef ENABLE_PRINTF
    INT_MODULE(ppctty, Device_Basic, NULL, Device_None),
#endif
    INT_MODULE(iomanX, Device_Basic, NULL, Device_None),
    INT_MODULE(fileXio, Device_Basic, NULL, Device_None),
    INT_MODULE(sio2man, Device_Basic, NULL, Device_None),
    INT_MODULE(mcman, Device_Basic, NULL, Device_None),
    INT_MODULE(mcserv, Device_Basic, NULL, Device_None),
    INT_MODULE(freepad, Device_Basic, NULL, Device_None),
    // MMCE driver
    INT_MODULE(mmceman, Device_MMCE, NULL, Device_None),
    //
    // Backend modules
    //
    // DEV9
    INT_MODULE(ps2dev9, Device_ATA | Device_HDD | Device_UDPFS | Device_iLink, NULL, Device_None),
    // BDM
    INT_MODULE(bdm, Device_ATA | Device_HDD | Device_USB | Device_MX4SIO | Device_iLink, NULL, Device_None),
    // FAT/exFAT
    INT_MODULE(bdmfs_fatfs, Device_ATA | Device_HDD | Device_USB | Device_MX4SIO | Device_iLink, NULL, Device_None),
    // UDPFS
    INT_MODULE(smap, Device_UDPFS, NULL, Device_None),
    INT_MODULE(ministack, Device_UDPFS, &initMinistackArguments, Device_None),
    INT_MODULE(udpfs_ioman, Device_UDPFS, NULL, Device_None),
    // exFAT on internal HDD
    INT_MODULE(ata_bd, Device_ATA | Device_HDD, NULL, Device_None),
    // USBD
    INT_MODULE(usbd_mini, Device_USB, NULL, Device_None),
    // USB Mass Storage
    INT_MODULE(usbmass_bd_mini, Device_USB, NULL, Device_None),
    // MX4SIO
    INT_MODULE(mx4sio_bd_mini, Device_MX4SIO, NULL, Device_None),
    // iLink
    INT_MODULE(iLinkman, Device_iLink, NULL, Device_None),
    // iLink Mass Storage
    INT_MODULE(IEEE1394_bd_mini, Device_iLink, NULL, Device_None),
    // PS2HDD driver
    INT_MODULE(ps2hdd_osd, Device_HDD, &initPS2HDDArguments, Device_None),
    // PFS driver
    INT_MODULE(ps2fs, Device_HDD, &initPS2FSArguments, Device_None),
};
#define MODULE_COUNT sizeof(moduleList) / sizeof(ModuleListEntry)

DeviceType getConflictingDeviceTypes(DeviceType type) {
  DeviceType result = Device_None;
  for (int i = 0; i < MODULE_COUNT; i++) {
    if (moduleList[i].type & type)
      result |= moduleList[i].conflictingDevices;
  }
  return result;
}

int isDeviceLoaded(DeviceType type) { return (loadedDevices & type) != 0; }

// Loads module, executing argument function if it's present
int loadModule(ModuleListEntry *mod);

// Apply EE-side patches needed before SifExecModuleBuffer
static void applyModuleLoadPatches(void) {
  sbv_patch_enable_lmb();
  sbv_patch_disable_prefix_check();
  if (loadedModules == -1)
    // Patching fileio twice can crash IOP when Neutrino tries to access files
    sbv_patch_fileio();
}

// Load Device_Basic modules; if tolerateFailures, keep going when a module is already resident (host:).
static int loadBasicModules(int tolerateFailures) {
  for (int i = 0; i < MODULE_COUNT; i++) {
    if (loadedModules & (1 << i))
      continue;
    if (!(moduleList[i].type & Device_Basic))
      continue;
    if ((moduleList[i].irx == NULL) || (moduleList[i].size == NULL))
      continue;

    int ret = loadModule(&moduleList[i]);
    if (ret) {
      if (!strcmp(moduleList[i].name, "ppctty"))
        continue;
      if (!tolerateFailures) {
        DPRINTF("devices error: failed to load %s: %d\n", moduleList[i].name, ret);
        return ret;
      }
      // PS2Link already has iomanX/fileXio/dev9 loaded
      DPRINTF("devices: %s load returned %d (already present? continuing)\n", moduleList[i].name, ret);
    }
    loadedModules |= (1 << i);
    if (!strcmp(moduleList[i].name, "fileXio"))
      fileXioInit();
    if (moduleList[i].argStr != NULL) {
      free(moduleList[i].argStr);
      moduleList[i].argStr = NULL;
    }
  }
  loadedDevices |= Device_Basic;
  return 0;
}

// Reboots IOP and initializes basic devices
int rebootIOP() {
  DPRINTF("devices: rebooting IOP\n");
  if (loadedModules != -1)
    cleanupRootMount();

  fileXioExit();
  while (!SifIopReset("", 0)) {
  };
  while (!SifIopSync()) {
  };

  // Initialize the RPC manager
  sceSifInitRpc(0);
  applyModuleLoadPatches();

  loadedModules = 0;
  loadedDevices = 0;
  int res = loadDeviceModules(Device_Basic);
  if (res)
    return res;
  // Initialize pad library
  initPad();

  // Ensure root device is always available
  const char *root = getNHDDLRawRoot();
  if (root) {
    DeviceType rootType = guessDeviceType(root);
    if (rootType != Device_None && rootType != Device_Basic)
      loadDeviceModules(rootType);
  }
  return 0;
}

// Load base modules on the current IOP without reset (keeps host paths available).
int initDevicesNoReset(void) {
  DPRINTF("devices: initializing without IOP reset\n");
  sceSifInitRpc(0);
  applyModuleLoadPatches();

  loadedModules = 0;
  loadedDevices = 0;
  int res = loadBasicModules(1);
  if (res)
    return res;
  initPad();
  return 0;
}

// Loads device modules
int loadDeviceModules(DeviceType dtype) {
  if (loadedModules == -1)
    rebootIOP();

  if (loadedDevices & dtype)
    return 0;

  uint32_t targetDevice = dtype;
  for (int i = 0; i < MODULE_COUNT; i++) {
    if (!(moduleList[i].type & dtype))
      continue;
    if (moduleList[i].conflictingDevices & loadedDevices) {
      // Requested type conflicts with already-loaded devices; reboot and reload non-conflicting
      targetDevice |= (loadedDevices & ~getConflictingDeviceTypes(dtype));
      rebootIOP();
      break;
    }
  }

  for (int i = 0; i < MODULE_COUNT; i++) {
    if (loadedModules & (1 << i))
      continue; // Ignore already loaded modules

    if ((moduleList[i].irx != NULL) && (moduleList[i].size != NULL) && (moduleList[i].type & targetDevice)) {
      int ret = loadModule(&moduleList[i]);
      if (ret) {
        if (!strcmp(moduleList[i].name, "ppctty")) // ppctty will fail on non-PPC consoles
          continue;
        DPRINTF("devices error: failed to load %s: %d\n", moduleList[i].name, ret);
        return ret;
      }
      loadedModules |= (1 << i);

      // Introduce delay to prevent ps2hdd module from hanging
      if (!strcmp(moduleList[i].name, "ata_bd"))
        sleep(1);

      // Explicitly init fileXio
      if (!strcmp(moduleList[i].name, "fileXio"))
        fileXioInit();
    }
    // Clean up arguments
    if (moduleList[i].argStr != NULL)
      free(moduleList[i].argStr);
  }
  loadedDevices |= targetDevice;
  return 0;
}

// Loads module, executing argument function if it's present
int loadModule(ModuleListEntry *mod) {
  int ret, iopret = 0;

  DPRINTF("devices: loading %s\n", mod->name);

  // If module has an arugment function, execute it
  if (mod->argumentFunction != NULL) {
    mod->argStr = mod->argumentFunction(&mod->argLength);
    if (mod->argStr == NULL)
      return -EINVAL;
  }

  ret = SifExecModuleBuffer(mod->irx, *mod->size, mod->argLength, mod->argStr, &iopret);
  if (ret >= 0)
    ret = 0;
  if (iopret == 1)
    ret = iopret;
  return ret;
}

static void formatIPAddress(uint32_t ip, char *buf, size_t bufSize) {
  snprintf(buf, bufSize, "%u.%u.%u.%u", (unsigned)((ip >> 24) & 0xff), (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 8) & 0xff),
           (unsigned)(ip & 0xff));
}

// Loads dhcp.irx and initializes IP config from the response
static int sendDHCPRequest(void) {
  dhcp_netinfo_t info __attribute__((aligned(64)));
  SifRpcReceiveData_t rdata;
  char arg[28];
  char ipStr[NET_IP_LEN];
  int modres = 0;
  int ret;
  void *iop;

  DPRINTF("devices: running DHCP module\n");

  if (SifInitIopHeap() < 0)
    return -EIO;

  // DHCP result is written to an IOP-heap buffer and copied back
  iop = SifAllocIopHeap(sizeof(dhcp_netinfo_t));
  if (!iop)
    return -ENOMEM;

  snprintf(arg, sizeof(arg), "buf=0x%08lx", (unsigned long)(uintptr_t)iop);
  ret = SifExecModuleBuffer(dhcp_irx, size_dhcp_irx, strlen(arg) + 1, arg, &modres);
  // MODULE_NO_RESIDENT_END (1) is the expected result for this module
  if (ret < 0) {
    DPRINTF("devices error: dhcp IRX failed: %d\n", ret);
    SifFreeIopHeap(iop);
    return ret;
  }

  memset(&info, 0, sizeof(info));
  SyncDCache(&info, (uint8_t *)&info + sizeof(info));
  if (sceSifGetOtherData(&rdata, iop, &info, sizeof(info), 0) < 0) {
    DPRINTF("devices error: failed to read DHCP result from IOP\n");
    SifFreeIopHeap(iop);
    return -EIO;
  }
  SifFreeIopHeap(iop);

  dhcp_netinfo_t *unc = UNCACHED_SEG(&info);
  if (unc->status != DHCP_STATUS_OK) {
    DPRINTF("devices error: DHCP status %lu\n", (unsigned long)unc->status);
    return -ETIMEDOUT;
  }
  formatIPAddress(unc->ip, ipStr, sizeof(ipStr));
  setIPAddress(ipStr);
  formatIPAddress(unc->mask, ipStr, sizeof(ipStr));
  setNetMask(ipStr);
  formatIPAddress(unc->gw, ipStr, sizeof(ipStr));
  setGateway(ipStr);
  DPRINTF("devices: DHCP lease acquired: IP: %s; Mask: %s; GW: %s\n", getIPAddress(), getNetMask(), getGateway());
  return 0;
}

// Builds IP address argument for ministack
char *initMinistackArguments(uint32_t *argLength) {
  // Try parsing IPCONFIG.DAT first
  if (strcmp(getIPAddress(), "dhcp") != 0) {
    if (getIPAddress()[0] == '\0' || getNetMask()[0] == '\0' || getGateway()[0] == '\0')
      parseIPCONFIGDAT();
  }

  if (!strcmp(getIPAddress(), "dhcp") || getIPAddress()[0] == '\0') {
    // Acquire a lease if IP is unset or explicitly "dhcp"
    int dhret = sendDHCPRequest();
    if (dhret) {
      DPRINTF("devices error: DHCP failed: %d\n", dhret);
      return NULL;
    }
  }

  // Make sure the IP address is valid
  if (getIPAddress()[0] == '\0' || !strcmp(getIPAddress(), "dhcp"))
    return NULL;

  char ipArg[19]; // 15 bytes for IP string + 3 bytes for 'ip='
  *argLength = 19;
  char *argStr = calloc(sizeof(char), 19);
  if (!argStr)
    return NULL;
  snprintf(argStr, sizeof(ipArg), "ip=%s", getIPAddress());
  return argStr;
}

// up to 4 descriptors, 20 buffers
static char ps2hddArguments[] = "-o"
                                "\0"
                                "4"
                                "\0"
                                "-n"
                                "\0"
                                "20";
// Sets arguments for PS2HDD modules
char *initPS2HDDArguments(uint32_t *argLength) {
  *argLength = sizeof(ps2hddArguments);

  char *argStr = malloc(sizeof(ps2hddArguments));
  memcpy(argStr, ps2hddArguments, sizeof(ps2hddArguments));
  return argStr;
}

// up to 4 mountpoints, up to 10 descriptors, 40 buffers
char ps2fsArguments[] = "-m\0"
                        "4\0"
                        "-o"
                        "\0"
                        "10"
                        "\0"
                        "-n"
                        "\0"
                        "40";
// Sets arguments for PS2HDD modules
char *initPS2FSArguments(uint32_t *argLength) {
  *argLength = sizeof(ps2fsArguments);

  char *argStr = malloc(sizeof(ps2fsArguments));
  memcpy(argStr, ps2fsArguments, sizeof(ps2fsArguments));
  return argStr;
}
