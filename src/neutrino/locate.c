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

int getNeutrinoDirectory(char *out, size_t outSize, const char *path) {
  if (!path || !path[0] || !out || outSize < 2)
    return -EINVAL;

  const char *end = strrchr(path, '/');
  if (!end) {
    end = strchr(path, ':');
    if (!end) {
      memcpy(out, ".", 2);
      return 0;
    }
    end++;
  } else if (end == path || end[-1] == ':') {
    end++;
  }

  size_t len = (size_t)(end - path);
  if (len >= outSize)
    return -ENAMETOOLONG;
  memcpy(out, path, len);
  out[len] = '\0';
  return 0;
}

void getNeutrinoVersion(const char *elfPath, char *version, size_t versionSize) {
  if (!version || versionSize == 0)
    return;
  version[0] = '\0';
  if (versionSize == 1)
    return;

  char directory[PATH_MAX];
  if (getNeutrinoDirectory(directory, sizeof(directory), elfPath))
    return;

  char versionPath[PATH_MAX + sizeof("version.txt")];
  joinDevicePath(versionPath, sizeof(versionPath), directory, "version.txt");
  FILE *file = fopen(versionPath, "r");
  if (!file)
    return;
  if (fgets(version, versionSize, file))
    version[strcspn(version, "\r\n")] = '\0';
  else
    version[0] = '\0';
  fclose(file);
}
