#ifndef _NEUTRINO_H_
#define _NEUTRINO_H_

#include "backends/target.h"
#include "config/arguments.h"
#include "devices/devices.h"
#include <limits.h>

// Finds the Neutrino ELF and writes its launch path without changing the configured override.
int findNeutrinoELF(char path[PATH_MAX]);
// Reads version.txt for located Neutrino
// Returns empty string if the file could not be read
char *getNeutrinoVersion();
// Launches target, passing arguments to Neutrino.
// Expects arguments to be initialized
int launchTarget(Target *target, ArgumentList *arguments);

#endif
