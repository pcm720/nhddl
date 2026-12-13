#include "config/neutrino_args.h"
#include "backends/backends.h"
#include "config/common.h"
#include "devices/utils.h"
#include "dprintf.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ps2sdkapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char globalOptionsPath[] = "/global.cnf";
static const char titleOptionsDir[] = "title";

static void ensureTitleConfigDirExists(struct BackendDevice *device, char *pathBuf) {
  struct stat st;
  buildConfigFilePath(pathBuf, device->mountpoint, NULL);
  if (stat(pathBuf, &st) == -1) {
    DPRINTF("config: creating config directory: %s\n", pathBuf);
    mkdir(pathBuf, 0777);
  }
  buildConfigFilePath(pathBuf, device->mountpoint, titleOptionsDir);
  if (stat(pathBuf, &st) == -1) {
    DPRINTF("config: creating title config directory: %s\n", pathBuf);
    mkdir(pathBuf, 0777);
  }
}

int loadGlobalNeutrinoArguments(ArgumentList *result, struct BackendDevice *device) {
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  char targetPath[PATH_MAX];
  buildConfigFilePath(targetPath, device->mountpoint, globalOptionsPath);
  int ret = loadArgumentList(result, device, targetPath);
  return ret;
}

// Loads ArgumentList from title-specific config file only (not global).
int loadTitleNeutrinoArguments(ArgumentList *result, Target *target) {
  if (!target->name)
    return -ENOENT;

  struct BackendDevice *device = target->device;
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  DPRINTF("config: looking for title-specific config for %s (%s)\n", target->name, target->id);
  char targetPath[PATH_MAX + 1];
  char relPath[PATH_MAX];
  buildConfigFilePath(targetPath, device->mountpoint, titleOptionsDir);
  // Determine actual title options file from title config directory contents
  DIR *directory = opendir(targetPath);
  if (directory == NULL) {
    DPRINTF("config: title config directory not found: %s\n", targetPath);
    return 0;
  }
  targetPath[0] = '\0';

  // Find title config in nhddl/title/
  struct dirent *entry;
  size_t nameLen = strlen(target->name);
  while ((entry = readdir(directory)) != NULL) {
    if (entry->d_type != DT_DIR) {
      // Find file that starts with ISO name (without the extension) and ends with .cnf
      size_t dlen = strlen(entry->d_name);
      const char *cnfExt = ".cnf";
      size_t cnfLen = strlen(cnfExt);
      if (nameLen <= dlen && !strncmp(entry->d_name, target->name, nameLen) && dlen >= cnfLen && !strcmp(entry->d_name + dlen - cnfLen, cnfExt)) {
        snprintf(relPath, sizeof(relPath), "%s/%s", titleOptionsDir, entry->d_name);
        buildConfigFilePath(targetPath, device->mountpoint, relPath);
        break;
      }
    }
  }
  closedir(directory);

  if (targetPath[0] == '\0') {
    DPRINTF("config: title-specific config not found\n");
    return 0;
  }

  // Load arguments
  DPRINTF("config: loading title-specific config from %s\n", targetPath);
  int ret = loadArgumentList(result, device, targetPath);
  if (ret) {
    DPRINTF("config: error: Failed to load argument list: %d\n", ret);
  }

  return 0;
}

// Saves title Neutrino arguments to title-specific config file.
// Accepts only the title list; writes every argument in the list to the title .cnf.
// CNF format: one argument per line as name=value or name. Disabled entries as #name=value or #name.
int saveTitleNeutrinoArguments(Target *target, ArgumentList *options) {
  if (!target || !options)
    return -EINVAL;
  if (!target->name)
    return -ENOENT;

  struct BackendDevice *device = target->device;
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  // Build file path under nhddl/title/
  char lineBuffer[PATH_MAX + 1];
  char relPath[PATH_MAX];
  ensureTitleConfigDirExists(device, lineBuffer);
  snprintf(relPath, sizeof(relPath), "%s/%s.cnf", titleOptionsDir, target->name);
  buildConfigFilePath(lineBuffer, device->mountpoint, relPath);
  DPRINTF("config: saving title-specific config to %s\n", lineBuffer);

  // Open file, truncating it
  int fd = open(lineBuffer, O_WRONLY | O_CREAT | O_TRUNC);
  if (fd < 0) {
    DPRINTF("config: error: failed to open file\n");
    return fd;
  }

  // Write each argument into the file in CNF format
  lineBuffer[0] = '\0'; // reuse buffer
  int len = 0;
  int ret = 0;
  Argument *tArg = options->first;
  while (tArg != NULL) {
    if (!tArg->arg || !tArg->arg[0]) {
      DPRINTF("config: warning: skipping argument with missing name\n");
      tArg = tArg->next;
      continue;
    }
    len = 0;
    int relIdx = tArg->value ? getRelativePathIdx(tArg->value) : -1;
    const char *valStr = (tArg->value && relIdx > 0) ? &tArg->value[relIdx] : (tArg->value ? tArg->value : "");
    len = sprintf(lineBuffer, "%s%s%s%s\n", (tArg->isDisabled) ? "#" : "", tArg->arg, (valStr[0]) ? "=" : "", valStr);
    if (len > 0) {
      if ((ret = write(fd, lineBuffer, len)) != len) {
        DPRINTF("config: error: failed to write to file\n");
        goto out;
      }
    }
    tArg = tArg->next;
  }
out:
  close(fd);
  return ret;
}

int saveTitleNeutrinoArgumentsDelta(Target *target, ArgumentList *merged, ArgumentList *global_baseline) {
  if (!target || !merged || !global_baseline)
    return -EINVAL;
  ArgumentList delta = {0};
  for (Argument *m = merged->first; m != NULL; m = m->next) {
    if (!m->arg || !m->arg[0])
      continue;
    Argument *g = getArgument(global_baseline, m->arg);
    const char *mv = m->value ? m->value : "";
    const char *gv = (g && g->value) ? g->value : "";
    if (!g || m->isDisabled != g->isDisabled || strcmp(mv, gv) != 0)
      appendArgumentCopy(&delta, m);
  }
  int ret = saveTitleNeutrinoArguments(target, &delta);
  freeArgumentListNodes(&delta);
  return ret;
}

// Saves global Neutrino arguments to global.cnf on device.
// Same CNF format as title save. Writes every argument in options.
int saveGlobalNeutrinoArguments(struct BackendDevice *device, ArgumentList *options) {
  if (!device || !options)
    return -EINVAL;
  if (device->metadev)
    device = device->metadev;

  char targetPath[PATH_MAX + 1];
  buildConfigFilePath(targetPath, device->mountpoint, NULL);

  struct stat st;
  if (stat(targetPath, &st) == -1) {
    DPRINTF("config: creating config directory: %s\n", targetPath);
    mkdir(targetPath, 0777);
  }

  buildConfigFilePath(targetPath, device->mountpoint, globalOptionsPath);
  DPRINTF("config: saving global config to %s\n", targetPath);

  int fd = open(targetPath, O_WRONLY | O_CREAT | O_TRUNC);
  if (fd < 0) {
    DPRINTF("config: error: failed to open file\n");
    return fd;
  }

  char lineBuffer[PATH_MAX + 1];
  lineBuffer[0] = '\0';
  int len = 0;
  int ret = 0;
  Argument *tArg = options->first;
  while (tArg != NULL) {
    if (!tArg->arg || !tArg->arg[0]) {
      DPRINTF("config: warning: skipping argument with missing name\n");
      tArg = tArg->next;
      continue;
    }
    len = 0;
    int relIdx = tArg->value ? getRelativePathIdx(tArg->value) : -1;
    const char *valStr = (tArg->value && relIdx > 0) ? &tArg->value[relIdx] : (tArg->value ? tArg->value : "");
    len = sprintf(lineBuffer, "%s%s%s%s\n", (tArg->isDisabled) ? "#" : "", tArg->arg, (valStr[0]) ? "=" : "", valStr);
    if (len > 0) {
      if ((ret = write(fd, lineBuffer, len)) != len) {
        DPRINTF("config: error: failed to write to file\n");
        goto out_global;
      }
    }
    tArg = tArg->next;
  }
out_global:
  close(fd);
  return ret;
}

// Global base; per-title entries replace same-named global entries.
ArgumentList *mergeNeutrinoArguments(ArgumentList *global_list, ArgumentList *title_list) {
  ArgumentList *merged = calloc(sizeof(ArgumentList), 1);
  if (!merged) {
    displayFatalError("Failed to allocate memory for merged argument list\n");
    __builtin_trap();
  }
  for (Argument *cur = global_list->first; cur != NULL; cur = cur->next)
    appendArgumentCopy(merged, cur);
  mergeArgumentLists(merged, title_list);
  return merged;
}
