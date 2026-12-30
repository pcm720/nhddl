#ifndef _CONFIG_NEUTRINO_ARGS_H_
#define _CONFIG_NEUTRINO_ARGS_H_

#include "backends/backends.h"
#include "backends/target.h"
#include "config/arguments.h"
#include <ps2sdkapi.h>
#include <stdint.h>

// Loads ArgumentList from global config file on device.
// Expects result to be an initialized/empty list; overwrites its contents. On error, result may be invalid.
int loadGlobalNeutrinoArguments(ArgumentList *result, struct BackendDevice *device);

// Loads ArgumentList from title-specific config file only (not global).
// Expects result to be an initialized/empty list; overwrites its contents. On error, result may be invalid.
int loadTitleNeutrinoArguments(ArgumentList *result, Target *target);

// Saves title Neutrino arguments to the title .cnf. Returns 0 on success or a negative error.
int saveTitleNeutrinoArguments(Target *target, ArgumentList *title_list);

// Writes only arguments that differ from global.cnf. Same return value as saveTitleNeutrinoArguments.
int saveTitleNeutrinoArgumentsDelta(Target *target, ArgumentList *merged, ArgumentList *global_baseline);

// Saves global Neutrino arguments to global.cnf on device. Returns 0 on success or a negative error.
int saveGlobalNeutrinoArguments(struct BackendDevice *device, ArgumentList *options);

// Merges global and per-title Neutrino arguments for display or launch.
// Copies global first, then merges title entries so per-title wins on duplicate names.
// Caller must free the returned list with freeArgumentList.
ArgumentList *mergeNeutrinoArguments(ArgumentList *global_list, ArgumentList *title_list);

#endif
