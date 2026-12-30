#ifndef _NEUTRINO_H_
#define _NEUTRINO_H_

#include "backends/target.h"
#include "config/arguments.h"
#include "devices/devices.h"
#include <limits.h>

// Finds the Neutrino ELF and writes its launch path without changing the configured override.
int findNeutrinoELF(char path[PATH_MAX]);
// Copies the Neutrino ELF directory into out. Returns 0 on success.
int getNeutrinoDirectory(char *out, size_t outSize, const char *path);
// Reads version.txt next to the resolved ELF, leaving version empty if unavailable.
void getNeutrinoVersion(const char *elfPath, char *version, size_t versionSize);
// Launches target, passing arguments to Neutrino.
// Expects arguments to be initialized
int launchTarget(Target *target, ArgumentList *arguments);

#endif
