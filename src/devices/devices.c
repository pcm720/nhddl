#include "devices/devices.h"
#include "backends/backends.h"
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
#include <libcdvd.h>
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
#define INT_MODULE(mod, device, argFunc, conflicting) {#mod, mod##_irx, &size_##mod##_irx, argFunc, device, conflicting}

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
IRX_DEFINE(smb_ioman);
IRX_DEFINE(nfs_ioman);
IRX_DEFINE(dvrdrv);
IRX_DEFINE(dvrmisc);
IRX_DEFINE(dvrfile);
IRX_DEFINE(ps2hdd_osd);
IRX_DEFINE(ps2fs);
IRX_DEFINE(rmmanx);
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
  moduleArgFunc argumentFunction; // Function used to initialize module arguments
  DeviceType type;                // Device type
  DeviceType conflictingDevices;  // Device types that conflict with this module (e.g. Device_MMCE for mx4sio)
} ModuleListEntry;

// Used to keep track of loaded devices and modules
uint32_t loadedModules = -1;
uint32_t loadedDevices = 0;
// PSX mode. Doesn't change between simple IOP resets
static int psxMode = 0;

// Initializes SMAP arguments
char *initMinistackArguments(uint32_t *argLength);
char *initSMBArguments(uint32_t *argLength);
char *initNFSArguments(uint32_t *argLength);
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
    INT_MODULE(ps2dev9, Device_ATA | Device_HDD | Device_UDPFS | Device_SMB | Device_NFS | Device_iLink | Device_DVR, NULL, Device_None),
    // BDM
    INT_MODULE(bdm, Device_ATA | Device_HDD | Device_USB | Device_MX4SIO | Device_iLink, NULL, Device_None),
    // FAT/exFAT
    INT_MODULE(bdmfs_fatfs, Device_ATA | Device_HDD | Device_USB | Device_MX4SIO | Device_iLink, NULL, Device_None),
    // Network devices
    INT_MODULE(smap, Device_UDPFS | Device_SMB | Device_NFS, NULL, Device_None),
    INT_MODULE(ministack, Device_UDPFS | Device_SMB | Device_NFS, &initMinistackArguments, Device_None),
    INT_MODULE(udpfs_ioman, Device_UDPFS, NULL, Device_None),
    // NFS and SMB are exclusive due to ministack supporting only one registered TCP handler
    INT_MODULE(smb_ioman, Device_SMB, &initSMBArguments, Device_NFS),
    INT_MODULE(nfs_ioman, Device_NFS, &initNFSArguments, Device_SMB),
    // PSX DVR
    INT_MODULE(dvrdrv, Device_DVR, NULL, Device_None),
    INT_MODULE(dvrmisc, Device_DVR, NULL, Device_None),
    INT_MODULE(rmmanx, Device_Remote | Device_DVR, NULL, Device_None),
    INT_MODULE(dvrfile, Device_DVR, NULL, Device_None),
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
static int loadMissingDeviceModules(DeviceType targetDevice);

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
        DPRINTF("devices: error: failed to load %s: %d\n", moduleList[i].name, ret);
        return ret;
      }
      // PS2Link already has iomanX/fileXio/dev9 loaded
      DPRINTF("devices: %s load returned %d (already present? continuing)\n", moduleList[i].name, ret);
    }
    loadedModules |= (1 << i);
    if (!strcmp(moduleList[i].name, "fileXio"))
      fileXioInit();
  }
  loadedDevices |= Device_Basic;
  return 0;
}

// Load basic modules, pad, and root device modules after an IOP reboot
static int finishBasicInit(void) {
  int res = loadDeviceModules(Device_Basic);
  if (res)
    return res;
  initPad();

  const char *root = getNHDDLRawRoot();
  if (root) {
    DeviceType rootType = guessDeviceType(root);
    if (rootType != Device_None && rootType != Device_Basic)
      loadDeviceModules(rootType);
  }
  return 0;
}

static void cleanupBackends(void) {
  if (loadedModules == -1)
    return;
  cleanupAllBackends(NULL);
  cleanupRootMount();
}

static void cleanupIOPMounts(void) {
  resetPFSMountTable();
  invalidateBackendMounts();
}

// Reboots IOP and initializes basic devices (doesn't change PSX mode)
int rebootIOP(void) {
  DPRINTF("devices: rebooting IOP\n");
  cleanupBackends();

  if (loadedDevices & Device_Basic)
    closePad();
  fileXioExit();
  while (!SifIopReset("", 0)) {
  };
  while (!SifIopSync()) {
  };
  cleanupIOPMounts();

  sceSifInitRpc(0);
  applyModuleLoadPatches();

  loadedModules = 0;
  loadedDevices = 0;
  return finishBasicInit();
}

int isPSXMode(void) { return psxMode; }

// Reboots IOP with rom0:OSDCNF, sends sceCdNoticeGameStart and reboots IOP
static int applyNoticeGameStart(u8 disableDVRP) {
  cleanupBackends();

  if (loadedDevices & Device_Basic)
    closePad();
  fileXioExit();

  while (!SifIopReset("rom0:UDNL rom0:OSDCNF", 0)) {
  };
  while (!SifIopSync()) {
  };
  cleanupIOPMounts();
  sceSifInitRpc(0);

  sceCdInit(SCECdINoD);
  u32 stat;
  int result;
  do {
    result = sceCdNoticeGameStart(disableDVRP, &stat);
  } while ((result == 0) || (stat & 0x80));
  sceCdInit(SCECdEXIT);

  while (!SifIopReset("", 0)) {
  };
  while (!SifIopSync()) {
  };
  sceSifInitRpc(0);
  applyModuleLoadPatches();

  loadedModules = 0;
  loadedDevices = 0;
  return 0;
}

// Enter PSX mode to enable DVR access
// Reloads basic modules
int enterPSXMode(void) {
  if (!isPSXConsole() || psxMode)
    return 0;

  DPRINTF("devices: entering PSX mode\n");
  if (applyNoticeGameStart(0))
    return -EIO;
  psxMode = 1;
  return finishBasicInit();
}

// Leave PSX mode. Reboots the IOP
int enterPS2Mode(void) {
  if (!isPSXConsole() || !psxMode)
    return 0;

  DPRINTF("devices: entering PS2 mode\n");
  if (applyNoticeGameStart(1))
    return -EIO;
  psxMode = 0;
  return 0;
}

// Load base modules on the current IOP without reset (keeps host paths available).
int initDevicesNoReset(void) {
  DPRINTF("devices: initializing without IOP reset\n");
  sceSifInitRpc(0);
  applyModuleLoadPatches();

  loadedModules = 0;
  loadedDevices = 0;
  psxMode = 0;
  int res = loadBasicModules(1);
  if (res)
    return res;
  initPad();
  return 0;
}

// Loads device modules
int loadDeviceModules(DeviceType dtype) {
  DeviceType reloadDevices = Device_None;
  DeviceType conflicts = getConflictingDeviceTypes(dtype);

  // Enter PSX mode only when DVR modules are first needed
  if ((dtype & Device_DVR) && !psxMode && isPSXConsole()) {
    reloadDevices = loadedDevices;
    if (enterPSXMode())
      return -EIO;
  } else if (loadedModules == -1 || (loadedDevices & conflicts)) {
    reloadDevices = loadedDevices;
    if (rebootIOP())
      return -EIO;
  }

  // Reload non-conflicting devices first
  DeviceType previousConflict = reloadDevices & conflicts;
  reloadDevices &= ~(conflicts | dtype | loadedDevices);
  for (DeviceType type = Device_ATA; type < Device_Remote; type <<= 1) {
    if ((reloadDevices & type) && loadMissingDeviceModules(type))
      DPRINTF("devices: failed to reload device %d after IOP reset\n", type);
  }

  if (loadedDevices & dtype)
    return 0;
  int ret = loadMissingDeviceModules(dtype);
  if (ret && previousConflict && loadMissingDeviceModules(previousConflict))
    DPRINTF("devices: failed to reload conflicting device %d\n", previousConflict);
  return ret;
}

static int loadMissingDeviceModules(DeviceType targetDevice) {
  int reinitPads = 0;
  for (int i = 0; i < MODULE_COUNT; i++) {
    if (loadedModules & (1 << i))
      continue; // Ignore already loaded modules

    if ((moduleList[i].irx != NULL) && (moduleList[i].size != NULL) && (moduleList[i].type & targetDevice)) {
      int ret = loadModule(&moduleList[i]);
      if (ret) {
        if (!strcmp(moduleList[i].name, "ppctty")) // ppctty will fail on non-PPC consoles
          continue;
        DPRINTF("devices: error: failed to load %s: %d\n", moduleList[i].name, ret);
        return ret;
      }
      loadedModules |= (1 << i);

      // Introduce delay to prevent ps2hdd module from hanging
      if (!strcmp(moduleList[i].name, "ata_bd"))
        sleep(1);

      // Explicitly init fileXio
      if (!strcmp(moduleList[i].name, "fileXio"))
        fileXioInit();

      if (moduleList[i].type & Device_Remote) {
        loadedDevices |= Device_Remote;
        reinitPads = 1;
      }
    }
  }
  loadedDevices |= targetDevice;

  if (reinitPads) {
    // Reinit pads
    closePad();
    initPad();
  }

  return 0;
}

// Loads module, executing argument function if it's present
int loadModule(ModuleListEntry *mod) {
  int ret, iopret = 0;
  uint32_t argLength = 0;
  char *argStr = NULL;

  DPRINTF("devices: loading %s\n", mod->name);

  // If module has an argument function, execute it
  if (mod->argumentFunction != NULL) {
    argStr = mod->argumentFunction(&argLength);
    if (!argStr)
      return -EINVAL;
  }

  ret = SifExecModuleBuffer(mod->irx, *mod->size, argLength, argStr, &iopret);
  free(argStr);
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
    DPRINTF("devices: error: dhcp IRX failed: %d\n", ret);
    SifFreeIopHeap(iop);
    return ret;
  }

  memset(&info, 0, sizeof(info));
  SyncDCache(&info, (uint8_t *)&info + sizeof(info));
  if (sceSifGetOtherData(&rdata, iop, &info, sizeof(info), 0) < 0) {
    DPRINTF("devices: error: failed to read DHCP result from IOP\n");
    SifFreeIopHeap(iop);
    return -EIO;
  }
  SifFreeIopHeap(iop);

  dhcp_netinfo_t *unc = UNCACHED_SEG(&info);
  if (unc->status != DHCP_STATUS_OK) {
    DPRINTF("devices: error: DHCP status %lu\n", (unsigned long)unc->status);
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
      DPRINTF("devices: error: DHCP failed: %d\n", dhret);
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

// Appends "key=value\0" into buf at *pos. Returns 0 on success.
static int appendNullArg(char *buf, size_t bufSize, size_t *pos, const char *key, const char *val) {
  if (!val)
    val = "";
  int n = snprintf(buf + *pos, bufSize - *pos, "%s=%s", key, val);
  if (n < 0 || (size_t)n + 1 >= bufSize - *pos)
    return -1;
  *pos += (size_t)n + 1; // Include trailing \0
  return 0;
}

char *initSMBArguments(uint32_t *argLength) {
  const NetworkConfig *nc = getNetworkConfig();
  if (!nc->smbSrv[0] || !nc->smbShare[0]) {
    DPRINTF("devices: error: smb.cnf missing srv/share\n");
    return NULL;
  }

  char *argStr = calloc(1, 512);
  if (!argStr)
    return NULL;
  size_t pos = 0;
  if (appendNullArg(argStr, 512, &pos, "ip", nc->ip) || appendNullArg(argStr, 512, &pos, "mask", nc->mask) ||
      appendNullArg(argStr, 512, &pos, "gw", nc->gw) || appendNullArg(argStr, 512, &pos, "srv", nc->smbSrv) ||
      appendNullArg(argStr, 512, &pos, "user", nc->smbUser) || appendNullArg(argStr, 512, &pos, "pass", nc->smbPass) ||
      appendNullArg(argStr, 512, &pos, "share", nc->smbShare)) {
    free(argStr);
    return NULL;
  }
  *argLength = (uint32_t)pos;
  return argStr;
}

char *initNFSArguments(uint32_t *argLength) {
  const NetworkConfig *nc = getNetworkConfig();
  if (!nc->nfsSrv[0] || !nc->nfsExport[0]) {
    DPRINTF("devices: error: nfs.cnf missing srv/export\n");
    return NULL;
  }

  char *argStr = calloc(1, 512);
  if (!argStr)
    return NULL;
  size_t pos = 0;
  char numBuf[16];
  if (appendNullArg(argStr, 512, &pos, "ip", nc->ip) || appendNullArg(argStr, 512, &pos, "mask", nc->mask) ||
      appendNullArg(argStr, 512, &pos, "gw", nc->gw) || appendNullArg(argStr, 512, &pos, "srv", nc->nfsSrv) ||
      appendNullArg(argStr, 512, &pos, "export", nc->nfsExport)) {
    free(argStr);
    return NULL;
  }
  if (nc->nfsUidSet) {
    snprintf(numBuf, sizeof(numBuf), "%d", nc->nfsUid);
    if (appendNullArg(argStr, 512, &pos, "uid", numBuf)) {
      free(argStr);
      return NULL;
    }
  }
  if (nc->nfsGidSet) {
    snprintf(numBuf, sizeof(numBuf), "%d", nc->nfsGid);
    if (appendNullArg(argStr, 512, &pos, "gid", numBuf)) {
      free(argStr);
      return NULL;
    }
  }
  *argLength = (uint32_t)pos;
  return argStr;
}
