#include "backends/backends.h"
#include "backends/target.h"
#include "backends/title_id.h"
#include "config/arguments.h"
#include "config/config.h"
#include "config/netconfig.h"
#include "config/nhddl.h"
#include "config/theme.h"
#include "devices/devices.h"
#include "devices/hdd.h"
#include "devices/utils.h"
#include "dprintf.h"
#include "forwarder.h"
#include "neutrino/neutrino.h"
#include "ui/ui_shared.h"
#include <ctype.h>
#include <debug.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <kernel.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Derives NHDDL root from argv[0]
// Returns 0 if root was set, negative if CWD could not be derived
static int guessRootDevice(char *argv0);

// Reboots IOP and loads modules needed for accessing the root device.
// Returns 0 on success, -ENXIO on critical error.
static int initRootDevice(char *argv0);

// Loads CNFs if the current root is available.
static int loadLauncherConfigs(void);

extern void uiMain(void);

int main(int argc, char *argv[]) {
  DPRINTF("*************\nNHDDL %s\nA Neutrino launcher by pcm720\n*************\n", GIT_VERSION);

  for (int i = 0; i < argc; i++)
    DPRINTF("argv[%d] = %s\n", i, argv[i]);

  // An HDD launch path identifies the partition, but its IOP drivers may be unavailable.
  DPRINTF("main: guessing NHDDL root\n");
  int rootFound = !guessRootDevice(argv[0]);
  int hddRoot = rootFound && guessDeviceType(getNHDDLRawRoot()) == Device_HDD;
  int configLoaded = rootFound && !hddRoot && loadLauncherConfigs();
  if (!configLoaded)
    DPRINTF("main: CWD not available before IOP reboot\n");

  // argv overrides CNF options
  parseArgv(argc, argv);

  int res;
  if (getImage() && (!hddRoot || getNoInit())) {
    // An HDD forwarder with -noinit explicitly uses the caller's IOP drivers.
    if (hddRoot && loadLauncherConfigs())
      parseArgv(argc, argv);
    goto forward;
  }

  // Read the theme while the boot device is still available.
  if (configLoaded) {
    loadThemeConfig();
    uiLoadThemeAssets();
  }
  DPRINTF("main: initializing root device\n");
  res = initRootDevice(argv[0]);
  if (res == -ENXIO) {
    displayFatalError("Failed to initialize modules\n");
    goto fail;
  }
  // Retry if the root was unavailable before the reboot.
  if (!res && !configLoaded && loadLauncherConfigs())
    parseArgv(argc, argv);
  if (getImage())
    goto forward;

  loadThemeConfig();
  uiLoadThemeAssets();
  DPRINTF("main: starting UI\n");
  uiMain();
  uiFreeThemeAssets();
  cleanupRootMount();
  cleanupAllBackends(NULL);
  return 0;

forward:
  res = forwardBoot();
  DPRINTF("main: error: failed to forward to Neutrino: %d\n", res);
fail:
  uiFreeThemeAssets();
  cleanupRootMount();
  cleanupAllBackends(NULL);
  sleep(10);
  return 1;
}

static int loadLauncherConfigs(void) {
  const char *root = getNHDDLRoot();
  if (!root || !root[0])
    return 0;

  loadOptions();
  loadIPConfigFile();
  loadSMBConfigFile();
  loadNFSConfigFile();
  return 1;
}

// Truncates argv[0] into cwd buffer as directory path.
// Returns 0 on success.
static int parseCWD(char *argv0, char *cwd, size_t cwdSize) {
  if (!argv0 || !cwd || cwdSize == 0)
    return -EINVAL;
  strncpy(cwd, argv0, cwdSize - 1);
  cwd[cwdSize - 1] = '\0';

  if (!strncmp(cwd, "host", 4)) {
    char *c = strrchr(cwd, '/');
    if (c) {
      *(++c) = '\0';
      return 0;
    }
    c = strchr(cwd, ':');
    if (!c)
      return -EINVAL;
    *(c + 1) = '\0';
    return 0;
  }

  char *temp = strrchr(cwd, '/');
  if (!temp)
    return -EINVAL;
  *(++temp) = '\0';
  return 0;
}

static int guessRootDevice(char *argv0) {
  if (!argv0)
    return -EINVAL;

  char cwd[PATH_MAX] = {0};
  if (parseCWD(argv0, cwd, sizeof(cwd)))
    return -EINVAL;

  if (!strncmp(cwd, "host", 4)) {
    setNHDDLRoot(cwd);
    DPRINTF("main: host root %s\n", cwd);
    return 0;
  }

  DeviceType device = guessDeviceType(cwd);
  if (device == Device_None) {
    DPRINTF("main: couldn't guess the device from CWD\n");
    return -ENODEV;
  }

  if (device != Device_BDM) {
    setNHDDLRoot(cwd);
    DPRINTF("main: root device %s (%s)\n", getDeviceString(device), cwd);
    return 0;
  }

  // BDM: only set root if CWD is available
  DIR *dir = opendir(cwd);
  if (!dir)
    return -ENOENT;
  closedir(dir);

  char *temp = guessCWDDevice(cwd, &device);
  if (!temp)
    return -ENOENT;
  setNHDDLRoot(temp);
  DPRINTF("main: root device %s (%s)\n", getDeviceString(device), temp);
  free(temp);
  return 0;
}

static int initRootDevice(char *argv0) {
  int res = 0;
  if (!argv0) {
    res = -EINVAL;
    goto reboot;
  }

  char cwd[PATH_MAX] = {0};
  if (parseCWD(argv0, cwd, sizeof(cwd))) {
    res = -EINVAL;
    goto reboot;
  }

  if (!strncmp(cwd, "host", 4)) {
    if (getNHDDLRawRoot()[0] == '\0')
      setNHDDLRoot(cwd);
    DPRINTF("main: using host path %s\n", getNHDDLRawRoot());
    // Force full IOP init if reset is set.
    if (getReset()) {
      DPRINTF("main: forcing IOP reset for host CWD\n");
      goto reboot;
    }
    if (initDevicesNoReset())
      return -ENXIO;
    return 0;
  }

  DeviceType device = guessDeviceType(cwd);
  if (device == Device_None) {
    DPRINTF("main: couldn't guess the device from CWD\n");
    res = -ENODEV;
    goto reboot;
  }

  if (device != Device_BDM) {
    if (getNHDDLRawRoot()[0] == '\0')
      setNHDDLRoot(cwd);
    DPRINTF("main: guessed root device from CWD: %s\n", getDeviceString(device));
    goto reboot;
  }

  //
  // BDM
  //

  // If root is already set, skip the init and reboot the IOP
  if (getNHDDLRawRoot()[0] != '\0') {
    DPRINTF("main: BDM root already set: %s\n", getNHDDLRawRoot());
    goto reboot;
  }

  DIR *dir = opendir(cwd);
  if (dir) {
    closedir(dir);
    char *temp = guessCWDDevice(cwd, &device);
    if (temp) {
      setNHDDLRoot(temp);
      free(temp);
      DPRINTF("main: guessed root device from CWD: %s\n", getDeviceString(device));
      goto reboot;
    }
  }

  DPRINTF("main: CWD is unavailable, rebooting IOP and iterating over supported devices\n");
  if (rebootIOP())
    return -ENXIO;

  DeviceType probeTargets[] = {Device_USB, Device_ATA, Device_MX4SIO};
  for (int i = 0; i < (int)(sizeof(probeTargets) / sizeof(DeviceType)); i++) {
    DPRINTF("main: probing %s\n", getDeviceString(probeTargets[i]));
    loadDeviceModules(probeTargets[i]);
    char *temp = probeCanonicalPath(argv0, probeTargets[i]);
    if (temp) {
      char *dirPath = strrchr(temp, '/');
      if (dirPath)
        *(++dirPath) = '\0';

      setNHDDLRoot(temp);
      free(temp);
      DPRINTF("main: guessed root device from CWD: %s\n", getDeviceString(probeTargets[i]));
      return 0;
    }
    free(temp);
  }

  return -1;
reboot:
  if (rebootIOP())
    return -ENXIO;

  return res;
}
