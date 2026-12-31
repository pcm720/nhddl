#include "config/neutrino_args.h"
#include "backends/backends.h"
#include "config/common.h"
#include "dprintf.h"
#include <errno.h>
#include <limits.h>
#include <ps2sdkapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

static void buildTitleOptionsPath(char *targetPath, const struct BackendDevice *device, const Target *target) {
  const char *name = target->name;
  const char *end = name + strlen(name);
  if (target->device->type != Device_HDD) {
    const char *slash = strrchr(target->path, '/');
    name = slash ? slash + 1 : target->path;
    end = strrchr(name, '.');
    if (!end)
      end = name + strlen(name);
    else if (target->device->type == Device_UDPFS) {
      const char *suffix = findCompressedISOSuffix(name, end, NULL);
      if (suffix)
        end = suffix;
    }
  }
  char relPath[PATH_MAX];
  snprintf(relPath, sizeof(relPath), "%s/%.*s.cnf", titleOptionsDir, (int)(end - name), name);
  buildConfigFilePath(targetPath, device->mountpoint, relPath);
}

// Loads ArgumentList from title-specific config file only (not global).
int loadTitleNeutrinoArguments(ArgumentList *result, Target *target) {
  if (!target->name)
    return -ENOENT;

  struct BackendDevice *device = target->device;
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  char targetPath[PATH_MAX + 1];
  buildTitleOptionsPath(targetPath, device, target);
  DPRINTF("config: loading title-specific config from %s\n", targetPath);
  int ret = loadArgumentList(result, device, targetPath);
  if (ret && ret != -ENOENT)
    DPRINTF("config: error: Failed to load argument list: %d\n", ret);

  return 0;
}

// CNF format: one argument per line as name=value or name. Disabled entries start with #.
static int saveNeutrinoArguments(const char *path, ArgumentList *options) {
  FILE *file = fopen(path, "w");
  if (!file) {
    int ret = -errno;
    DPRINTF("config: error: failed to open file\n");
    return ret;
  }

  int ret = 0;
  for (Argument *arg = options->first; arg != NULL; arg = arg->next) {
    if (!arg->arg || !arg->arg[0]) {
      DPRINTF("config: warning: skipping argument with missing name\n");
      continue;
    }
    const char *value = arg->value ? arg->value : "";
    if (fprintf(file, "%s%s%s%s\n", arg->isDisabled ? "#" : "", arg->arg, value[0] ? "=" : "", value) < 0) {
      ret = -EIO;
      break;
    }
  }
  if (fclose(file) != 0)
    ret = -EIO;
  if (ret)
    DPRINTF("config: error: failed to write to file\n");
  return ret;
}

// Saves title Neutrino arguments to title-specific config file.
// Accepts only the title list; writes every argument in the list to the title .cnf.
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
  char targetPath[PATH_MAX + 1];
  ensureTitleConfigDirExists(device, targetPath);
  buildTitleOptionsPath(targetPath, device, target);
  DPRINTF("config: saving title-specific config to %s\n", targetPath);

  return saveNeutrinoArguments(targetPath, options);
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

  return saveNeutrinoArguments(targetPath, options);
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
