// Backend initialization functions
#include "backends/internal.h"
#include "backends/title_id.h"
#include "config/config.h"
#include "devices/devices.h"
#include "devices/hdd.h"
#include "devices/utils.h"
#include "dprintf.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int initHDL(struct BackendDevice *slot);
Target *scanPartition(char *deviceMountpoint, char *partitionName, uint32_t startSector);

// Probes devices of the given type, fills slots with findISO scan. Returns number of slots filled.
static int initDevice(struct BackendDevice *slot, DeviceType type, int probeAttempts) {
  char path[12];
  int maxDevices = getDeviceInfo(type, path, sizeof(path));
  if (maxDevices <= 0)
    return 0;

  size_t baseLen = strlen(path);
  int deviceCount = 0;

  for (int i = 0; i < maxDevices; i++) {
    if (i > 0)
      probeAttempts = 1;

    path[baseLen] = '0' + (char)i;
    path[baseLen + 1] = ':';
    path[baseLen + 2] = '\0';
    DIR *dir = NULL;
    for (int attempt = 0; attempt < probeAttempts; attempt++) {
      dir = opendir(path);
      if (dir)
        break;
      sleep(1);
    }
    if (!dir)
      continue;
    closedir(dir);

    slot->type = type;
    slot->index = (uint8_t)i;
    slot->mountpoint = strdup(path);
    slot->scan = &findISO;
    slot->sync = NULL;
    slot->cleanup = NULL;
    slot->metadev = NULL;
    slot->titles = NULL;
    slot->lastLaunchedTitleIdx = -1;
    DPRINTF("backends/init: found device %s\n", slot->mountpoint);
    slot++;
    deviceCount++;
  }
  return deviceCount;
}

// Initializes backend for the given device type (loads device modules, removes conflicting backends, runs backend init).
// device must be a single type (e.g. Device_MMCE or Device_HDD), not a mask. Call once per type.
// Returns number of devices added, or negative on error.
// If the backend for this type is already initialized, returns 0 without adding duplicate devices.
// If skipDeviceInit is 1, will skip initializing device modules
int initBackend(DeviceType device, int skipDeviceInit) {
  if (device == Device_None)
    return 0;

  if (getBackendDeviceCountByType(device) > 0)
    return 0; // Already initialized for this type. Ignore to avoid duplicate devices

  if (!skipDeviceInit) {
    DeviceType conflict = getConflictingDeviceTypes(device);
    // Refuse to init backend if our root is on a conflicting device
    const char *root = getNHDDLRawRoot();
    if (conflict && root && root[0] && (guessDeviceType(root) & conflict))
      return -EINVAL;

    int hadConflict = isDeviceLoaded(conflict);
    int ret = loadDeviceModules(device);
    if (hadConflict && !isDeviceLoaded(conflict))
      removeConflictingBackends(conflict);
    if (ret)
      return -EIO;
  }

  int nextSlot = getBackendDeviceCount();
  if (nextSlot >= MAX_DEVICES)
    return 0;

  struct BackendDevice *slot = &backendDevices[nextSlot];
  int added = 0;

  if (device == Device_HDD) {
    int n = initHDL(slot);
    if (n > 0)
      added = n;
  } else {
    added = initDevice(slot, device, (skipDeviceInit) ? 1 : getProbeDelayWithDefaults());
  }

  return added;
}

// Initializes device, backend and target for the given image path for forwarder boot and returns target.
// Returns NULL on error.
Target *initializeTargetForImage(const char *image) {
  // Get relative path to ISO and try to guess device type
  int relIdx = getRelativePathIdx((char *)image);
  DeviceType type = guessDeviceType(image);
  if ((relIdx < 0) || (type == Device_None)) {
    displayFatalError("Invalid image path\n");
    return NULL;
  }

  const char *relativePath = image + relIdx;
  const char *canonicalPath = image;
  char ataPath[PATH_MAX];
  if (type == Device_BDM) {
    // Default to exFAT partition on internal HDD for BDM
    snprintf(ataPath, sizeof(ataPath), "ata0:%s", relativePath);
    type = Device_ATA;
    canonicalPath = ataPath;
  }

  // Initialize device backend
  DPRINTF("devices/init: initializing target device\n");
  int res = initBackend(type, getNoInit());
  if (res < 0) {
    displayFatalError("Failed to init %s backend: %d\n", getDeviceString(type), res);
    return NULL;
  }
  struct BackendDevice *device = getBackendDeviceForPath(canonicalPath);
  if (!device) {
    displayFatalError("Target device not found\n");
    return NULL;
  }

  DPRINTF("devices/init: initializing target\n");
  Target *target = NULL;
  if (type == Device_HDD) {
    // Partition-backed target
    DPRINTF("devices/init: getting partition LBA and scanning HDL header\n");
    uint32_t lba = getHDDPartitionLBA(image);
    if (lba != -1)
      target = scanPartition(device->mountpoint, (char *)relativePath, lba);
  } else {
    // File-backed target
    res = open(canonicalPath, O_RDONLY);
    if (res >= 0) {
      close(res);

      // Create target entity
      DPRINTF("devices/init: initializing target data\n");
      target = calloc(sizeof(Target), 1);
      target->id = getTitleID(canonicalPath);
      target->path = strdup(relativePath);

      // Parse ISO name from path
      const char *isoName = strrchr(relativePath, '/');
      isoName = isoName ? isoName + 1 : relativePath;
      const char *fileext = strrchr(isoName, '.');
      if (fileext && (!strcmp(fileext, ".iso") || !strcmp(fileext, ".ISO")))
        target->name = strndup(isoName, (size_t)(fileext - isoName));
      else
        target->name = strdup(isoName);
      if (!target->name) {
        freeTarget(NULL, target);
        displayFatalError("Failed to allocate target name\n");
        return NULL;
      }
    }
  }
  if (!target) {
    displayFatalError("Target image not found\n");
    return NULL;
  }
  target->device = device;
  return target;
}
