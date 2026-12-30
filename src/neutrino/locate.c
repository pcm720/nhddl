#include "backends/backends.h"
#include "config/common.h"
#include "config/config.h"
#include "devices/hdd.h"
#include "dprintf.h"
#include "neutrino/neutrino.h"
#include <errno.h>
#include <fcntl.h>
#include <ps2sdkapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Neutrino ELF path relative to CWD
static const char neutrinoCWDPath[] = "neutrino.elf";
// Neutrino ELF path relative to storage root
static const char neutrinoRootPath[] = "/neutrino/neutrino.elf";

// Tests if file exists by opening it
static int testPath(const char *filepath) {
  DPRINTF("neutrino/locate: trying %s\n", filepath);
  int fd = open(filepath, O_RDONLY);
  if (fd < 0) {
    return fd;
  }
  close(fd);
  return 0;
}

int findNeutrinoELF(char path[PATH_MAX]) {
  // If path is set in config and the file exists, use it first
  const char *configPath = getNeutrinoPath();
  if (configPath[0]) {
    // Handle HDD path
    if (!strncmp(configPath, "hdd", 3)) {
      char *pfsMount = mountPFSPartition(configPath, 0x1);
      if (pfsMount) {
        char *pfsPath = toPFSPath(configPath, pfsMount);
        free(pfsMount);
        if (pfsPath) {
          snprintf(path, PATH_MAX, "%s", pfsPath);
          free(pfsPath);
          if (!testPath(path))
            return 0;
        }
      }
    } else {
      snprintf(path, PATH_MAX, "%s", configPath);
      if (!testPath(path))
        return 0;
    }
  }

  // Try CWD next
  const char *cwd = getNHDDLRoot();
  if (cwd) {
    joinDevicePath(path, PATH_MAX, cwd, neutrinoCWDPath);
    if (!testPath(path))
      return 0;

    // Try the root of CWD device
    char mount[16];
    const char *cwdMount = strchr(cwd, ':');
    if (cwdMount) {
      size_t mlen = (size_t)(cwdMount - cwd + 1);
      if (mlen < sizeof(mount)) {
        memcpy(mount, cwd, mlen);
        mount[mlen] = '\0';
        joinDevicePath(path, PATH_MAX, mount, neutrinoRootPath);
        if (!testPath(path))
          return 0;
      }
    }
  }

  // Try enabled backends
  struct BackendDevice *device;
  int n = getBackendDeviceCount();
  for (int i = 0; i < n; i++) {
    struct BackendDevice *dev = getBackendDeviceAt(i);
    if (!dev || dev->type == Device_None)
      break;

    if (dev->type == Device_HDD && remountHDLMetadata(dev))
      continue;
    if (dev->metadev)
      device = dev->metadev;
    else
      device = dev;
    if (device->mountpoint) {
      joinDevicePath(path, PATH_MAX, device->mountpoint, neutrinoRootPath);
      if (!testPath(path))
        return 0;
    }
  }

  return -ENOENT;
}

char *getNeutrinoVersion() {
  char versionFilePath[PATH_MAX];
  if (findNeutrinoELF(versionFilePath))
    return strdup("not found");

  // Replace the ELF filename with version.txt.
  char *slash = strrchr(versionFilePath, '/');
  if (!slash)
    return strdup("");
  snprintf(slash + 1, sizeof(versionFilePath) - (slash + 1 - versionFilePath), "version.txt");

  // Open version.txt
  FILE *file = fopen(versionFilePath, "r");
  if (file == NULL)
    return strdup("");

  // Read the first line into versionFilePath, reusing it
  if (fgets(&versionFilePath[0], sizeof(versionFilePath) - 1, file) == NULL) {
    fclose(file);
    return strdup("");
  }

  fclose(file);

  // Trim newline
  size_t len = strlen(versionFilePath);
  if (len > 0 && versionFilePath[len - 1] == '\n') {
    versionFilePath[len - 1] = '\0';
  }

  return strdup(versionFilePath);
}
