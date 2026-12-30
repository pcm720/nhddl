#include "backends/backends.h"
#include "backends/cache.h"
#include "config/arguments.h"
#include "config/common.h"
#include "config/config.h"
#include "devices/devices.h"
#include "devices/hdd.h"
#include "devices/utils.h"
#include "dprintf.h"
#include "neutrino/netcfg.h"
#include "neutrino/neutrino.h"
#include "neutrino/neutrino_arg_defs.h"
#include "neutrino/neutrino_arg_marshal.h"
#include "ui/visual_game_id.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Arguments
static char isoArgument[] = "dvd";
static char bsdArgument[] = "bsd";
static char bsdfsArgument[] = "bsdfs";
static char qbArgument[] = "qb";

// Neutrino bsd values
#define BSD_ATA "ata"
#define BSD_MX4SIO "mx4sio"
#define BSD_UDPFS "udpfs"
#define BSD_USB "usb"
#define BSD_ILINK "ilink"
#define BSD_MMCE "mmce"
#define BSD_SMB "smb"
#define BSD_NFS "nfs"
#define BSD_DVR "dvr"

// Neutrino bsdfs values
#define BSDFS_HDL "hdl"

int launchELF(int argc, char *argv[]);

// Appends name=value only when name is not already in the list (CNF entry wins).
static void overrideArgument(ArgumentList *arguments, const char *name, char *value) {
  if (!arguments || !name || getArgument(arguments, name))
    return;
  appendArgument(arguments, newArgument(name, value));
}

// Copies the Neutrino ELF directory into out. Returns 0 on success.
static int getNeutrinoDirectory(char *out, size_t outSize, const char *path) {
  if (!path || !path[0] || !out || outSize == 0)
    return -EINVAL;
  const char *end = strrchr(path, '/');
  if (!end) {
    end = strchr(path, ':');
    if (!end)
      return -EINVAL;
    end++;
  } else if (end > path && end[-1] == ':') {
    end++;
  }
  size_t len = (size_t)(end - path);
  if (len == 0 || len >= outSize)
    return -EINVAL;
  memcpy(out, path, len);
  out[len] = '\0';
  return 0;
}

// Assembles argument lists into argv for loader.elf.
// Expects argv to hold the ELF path and the selected ISO, with room for arguments->total more entries.
// Known path args with empty values and `dvd` argument are skipped
static int assembleArgv(ArgumentList *arguments, char *argv[]) {
  Argument *curArg = arguments->first;
  int argCount = 2;
  int argSize = 0;

  while (curArg != NULL) {
    if (!curArg->isDisabled && strcmp(curArg->arg, isoArgument)) {
      int emptyVal = !curArg->value || !curArg->value[0];
      if (neutrinoIsPathArg(curArg->arg) && emptyVal) {
        curArg = curArg->next;
        continue;
      }
      argSize = strlen(curArg->arg) + (curArg->value ? strlen(curArg->value) : 0) + 3; // + \0, = and -
      char *value = calloc(sizeof(char), argSize);

      if (emptyVal)
        snprintf(value, argSize, "-%s", curArg->arg);
      else
        snprintf(value, argSize, "-%s=%s", curArg->arg, curArg->value);

      argv[argCount] = value;
      argCount++;
    }
    curArg = curArg->next;
  }

  return argCount;
}

// Join device mount onto known path args with relative values
static void resolvePathArgsForLaunch(ArgumentList *arguments, struct BackendDevice *dev) {
  if (!arguments || !dev)
    return;
  struct BackendDevice *pathDev = (dev->metadev) ? dev->metadev : dev;
  const char *mount = pathDev && pathDev->mountpoint ? pathDev->mountpoint : NULL;
  if (!mount || !mount[0])
    return;

  for (Argument *a = arguments->first; a; a = a->next) {
    if (!neutrinoIsPathArg(a->arg) || !a->value || !a->value[0] || strchr(a->value, ':'))
      continue;
    char full[PATH_MAX];
    joinDevicePath(full, sizeof(full), mount, a->value);
    if (!full[0])
      continue;
    free(a->value);
    a->value = strdup(full);
  }
}

// Launches target, passing arguments to Neutrino.
// Expects arguments to be initialized
int launchTarget(Target *target, ArgumentList *arguments) {
  if (!target || !target->device || !target->path || !target->path[0] || !arguments)
    return -EINVAL;

  struct BackendDevice *dev = target->device;
  char fullPathBuf[PATH_MAX];
  // Neturino uses the hdl: mountpoint for HDL BSD
  if (dev->type == Device_HDD) {
    int len = snprintf(fullPathBuf, sizeof(fullPathBuf), "hdl:%s", target->path);
    if (len < 0 || (size_t)len >= sizeof(fullPathBuf))
      return -ENAMETOOLONG;
  } else if (!dev->mountpoint || !dev->mountpoint[0]) {
    DPRINTF("neutrino: target has no device mountpoint\n");
    return -EINVAL;
  } else if (getTargetFullPath(target, fullPathBuf, sizeof(fullPathBuf))) {
    DPRINTF("neutrino: failed to build target path for %s\n", target->path);
    return -ENAMETOOLONG;
  }

  char neutrinoPath[PATH_MAX];
  if (findNeutrinoELF(neutrinoPath))
    return -ENOENT;

  // Get default BSD
  char *bsdValue;
  switch (dev->type) {
  case Device_MMCE:
    bsdValue = BSD_MMCE;
    break;
  case Device_HDD:
    overrideArgument(arguments, bsdfsArgument, BSDFS_HDL);
    bsdValue = BSD_ATA;
    break;
  case Device_ATA:
    bsdValue = BSD_ATA;
    break;
  case Device_MX4SIO:
    bsdValue = BSD_MX4SIO;
    break;
  case Device_UDPFS:
    bsdValue = BSD_UDPFS;
    break;
  case Device_USB:
    bsdValue = BSD_USB;
    break;
  case Device_iLink:
    bsdValue = BSD_ILINK;
    break;
  case Device_SMB:
    bsdValue = BSD_SMB;
    break;
  case Device_NFS:
    bsdValue = BSD_NFS;
    break;
  case Device_DVR:
    bsdValue = BSD_DVR;
    break;
  default:
    DPRINTF("neutrino: error: unsupported device\n");
    return -EINVAL;
  }

  // HDL doesn't support quickboot
  if (dev->type == Device_HDD)
    removeArgument(arguments, qbArgument);
  else
    overrideArgument(arguments, qbArgument, "");

  // Use the backend for network config and PSX mode selection unless CNF overrides it
  Argument *bsdArg = getArgument(arguments, bsdArgument);
  const char *effectiveBSD = bsdValue;
  if (bsdArg && !bsdArg->isDisabled && bsdArg->value && bsdArg->value[0]) {
    // Neutrino still detects the driver when explicitly given -bsd=no
    if (dev->type == Device_HDD || strcmp(bsdArg->value, "no"))
      effectiveBSD = bsdArg->value;
  } else if (dev->type == Device_HDD) {
    neutrinoArgMarshalValue(bsdArgument, bsdValue, 1, arguments);
  } else {
    while (getArgument(arguments, bsdArgument))
      removeArgument(arguments, bsdArgument);
  }

  char neutrinoDir[PATH_MAX];
  if (!getNeutrinoDirectory(neutrinoDir, sizeof(neutrinoDir), neutrinoPath)) {
    if (syncNeutrinoNetworkConfig(neutrinoDir, effectiveBSD))
      DPRINTF("neutrino: failed to update current network config in Neutrino\n");
  } else
    DPRINTF("neutrino: cannot derive Neutrino directory from %s\n", neutrinoPath);

  DPRINTF("neutrino: updating last launched title\n");
  if (updateLastLaunchedTitle(target))
    DPRINTF("neutrino: error: failed to update last launched title\n");

  // Enter PS2 mode before non-dvr Neutrino launches and reload modules for -qb
  if (strcmp(effectiveBSD, BSD_DVR) != 0 && isPSXMode()) {
    int pfsELF = !strncmp(neutrinoPath, "pfs", 3);
    DeviceType elfDevice = pfsELF ? Device_HDD : guessDeviceType(neutrinoPath);
    DPRINTF("neutrino: entering PS2 mode before launch\n");
    if (enterPS2Mode())
      return -EIO;
    int res = loadDeviceModules(Device_Basic);
    if (res)
      return res;
    if (dev->type != Device_DVR) {
      res = loadDeviceModules(dev->type);
      if (res)
        return res;
    }
    if (elfDevice != Device_None && elfDevice != Device_DVR && !isDeviceLoaded(elfDevice)) {
      res = loadDeviceModules(elfDevice);
      if (res)
        return res;
    }
    if (dev->type == Device_HDD && remountHDLMetadata(dev))
      return -EIO;
    if (pfsELF && findNeutrinoELF(neutrinoPath))
      return -ENOENT;
  }

  resolvePathArgsForLaunch(arguments, dev);

  // Cleanup storage devices before loading Neutrino
  cleanupAllBackends(neutrinoPath);
  if (!strncmp(getNHDDLRawRoot(), "hdd", 3)) {
    const char *root = getNHDDLRoot();
    if (root && strncmp(root, neutrinoPath, 5))
      cleanupRootMount(); // Do not unmount NHDDL root if Neutrino is on CWD
  }

  DPRINTF("neutrino: mounting VMC on MMCE devices\n");
  mmceMountVMC(target->id, neutrinoPath);

  // Assemble argv
  DPRINTF("neutrino: assembling argv\n");
  char **argv = malloc((arguments->total + 2) * sizeof(char *));
  argv[0] = strdup(neutrinoPath);
  size_t dvdArgSize = sizeof("-dvd=") + strlen(fullPathBuf);
  argv[1] = malloc(dvdArgSize);
  snprintf(argv[1], dvdArgSize, "-dvd=%s", fullPathBuf);
  int argCount = assembleArgv(arguments, argv);

  DPRINTF("neutrino: launching %s (%s) with arguments:\n", target->name, target->id ? target->id : "no title ID");
  for (int i = 0; i < argCount; i++)
    DPRINTF("%d: %s\n", i + 1, argv[i]);

  uiFlashVisualGameID(target->id);
  int res = launchELF(argCount, argv);
  for (int i = 0; i < argCount; i++)
    free(argv[i]);
  free(argv);
  return res;
}
