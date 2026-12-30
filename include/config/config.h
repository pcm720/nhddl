#ifndef _CONFIG_H_
#define _CONFIG_H_

#include "devices/devices.h"
#include <gsKit.h>
#include <limits.h>
#include <ps2sdkapi.h>

// Supported video mode types
typedef enum {
  VMode_NONE = 0,
  VMode_480i = GS_MODE_NTSC,
  VMode_576i = GS_MODE_PAL,
  VMode_480p = GS_MODE_DTV_480P,
  VMode_576p = GS_MODE_DTV_576P,
  VMode_720p = GS_MODE_DTV_720P,
} VModeType;

// Launcher configuration. Use getters/setters instead of accessing fields directly.
// Network settings are stored in NetworkConfig (see config/netconfig.h).
typedef struct {
  DeviceType enabledDevices; // Bit mask of Device_* flags
  int probeDelay;
  char rootPath[PATH_MAX + 1];
  char neutrinoPath[PATH_MAX + 1];
  // Forwarder mode-exclusive flags:
  char *image; // Used along with the device argument to turn NHDDL into a simple Neutrino forwarder
  int noInit;  // If set, will skip module initializaton and rely on already loaded modules
  int reset;   // Force IOP reset even when CWD is host: (argv-only setting)
  // UI flags:
  VModeType vmode;       // Video mode
  int widescreen;        // If 1, UI will be scaled for widescreen. Not applicable in 720p.
  int folderView;        // If 1, main list starts in folder browse mode
  int autolaunchTimeout; // If >0, UI will auto-launch the last title after autolaunchTimeout seconds
  char lang[8];          // UI language code (e.g. "en"), defaults to English
} Config;

// Getters
DeviceType getEnabledDevices(void);
int getProbeDelayWithDefaults(void);
int getProbeDelay(void);
const Device *getBootDevice(void);
const char *getNHDDLRoot(void);
// Raw stored root (for internal use). When root is HDD, getNHDDLRoot() returns the I/O path (pfs?:/path) instead.
const char *getNHDDLRawRoot(void);
const char *getNeutrinoPath(void);
const char *getImage(void);
int getNoInit(void);
int getReset(void);
VModeType getVMode(void);
int getWidescreen(void);
int getFolderView(void);
int getAutolaunchTimeout(void);
const char *getLang(void);

// Setters
void setEnabledDevices(DeviceType v);
void setProbeDelay(int v);
void setBootDevice(const Device *v);
void setNHDDLRoot(const char *v);
void setNeutrinoPath(const char *v);
void setImage(const char *v);
void setNoInit(int v);
void setReset(int v);
void setVMode(VModeType v);
void setWidescreen(int v);
void setFolderView(int v);
void setAutolaunchTimeout(int v);
void setLang(const char *v);

#endif
