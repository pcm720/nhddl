#include "ui/views/file_selector_scene.h"
#include "backends/backends.h"
#include "config/common.h"
#include "devices/pad.h"
#include "ui/draw.h"
#include "ui/font.h"
#include "ui/icons.h"
#include "ui/layout.h"
#include "ui/scale.h"
#include "ui/strings.h"
#include "ui/ui_shared.h"
#include "ui/view.h"
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_SELECTOR_ITEMS 256

typedef struct {
  char name[sizeof(((struct dirent *)0)->d_name)];
  int isDir;
} SelectorItem;

typedef enum {
  SelectorMode_Devices = 0,
  SelectorMode_Browse = 1,
} SelectorMode;

typedef struct {
  SelectorMode mode;
  SelectorItem items[MAX_SELECTOR_ITEMS];
  int itemCount;
  int selected;
  int scroll;
  char currentPath[PATH_MAX + 1];
  char rootMount[64];
  char heading[64];
  int boundedMount;
  int neutrinoPick;
  FileSelectorDoneFn onDone;
  void *doneUserdata;
  FileSelectorDismissFn onDismiss;
  void *dismissUserdata;
} FileSelectorData;

static View s_view;
static FileSelectorData s_data;

static FileSelectorDismissFn s_dismissNotifierPending;
static void *s_dismissUserdataPending;

void fileSelectorSetDismissNotifier(FileSelectorDismissFn fn, void *userdata) {
  s_dismissNotifierPending = fn;
  s_dismissUserdataPending = userdata;
}

static void fileSelectorOnLeave(View *v) {
  if (s_data.onDismiss)
    s_data.onDismiss(s_data.dismissUserdata);
  s_data.onDismiss = NULL;
  s_data.dismissUserdata = NULL;
}

static int cmpItem(const SelectorItem *a, const SelectorItem *b) {
  if (a->isDir != b->isDir)
    return b->isDir - a->isDir;
  return strcmp(a->name, b->name);
}

static void sortItems(SelectorItem *items, int count) {
  for (int i = 0; i < count - 1; i++) {
    for (int j = i + 1; j < count; j++) {
      if (cmpItem(&items[i], &items[j]) > 0) {
        SelectorItem tmp = items[i];
        items[i] = items[j];
        items[j] = tmp;
      }
    }
  }
}

static int isMountRoot(const char *path, const char *rootMount) {
  if (!path || !rootMount)
    return 0;
  if (strcmp(path, rootMount) == 0)
    return 1;
  char withSlash[80];
  snprintf(withSlash, sizeof(withSlash), "%s/", rootMount);
  return strcmp(path, withSlash) == 0;
}

static void enterDeviceList(FileSelectorData *d) {
  d->mode = SelectorMode_Devices;
  d->itemCount = 0;
  d->selected = 0;
  d->scroll = 0;
  d->rootMount[0] = '\0';
  d->currentPath[0] = '\0';

  int n = getBackendDeviceCount();
  for (int i = 0; i < n && d->itemCount < MAX_SELECTOR_ITEMS; i++) {
    struct BackendDevice *dev = getBackendDeviceAt(i);
    if (!dev || !dev->mountpoint || !dev->mountpoint[0])
      continue;
    snprintf(d->items[d->itemCount].name, sizeof(d->items[d->itemCount].name), "%s", dev->mountpoint);
    d->items[d->itemCount].isDir = 1;
    d->itemCount++;
  }
}

static void loadDirectory(FileSelectorData *d) {
  d->mode = SelectorMode_Browse;
  d->itemCount = 0;
  d->selected = 0;
  d->scroll = 0;

  if (!isMountRoot(d->currentPath, d->rootMount)) {
    snprintf(d->items[d->itemCount].name, sizeof(d->items[d->itemCount].name), "..");
    d->items[d->itemCount].isDir = 1;
    d->itemCount++;
  }

  DIR *dir = opendir(d->currentPath);
  if (!dir) {
    showOSD(uiStr(UI_STR_PATH_OPEN_FAILED), 120);
    return;
  }

  struct dirent *entry = NULL;
  while ((entry = readdir(dir)) != NULL) {
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
      continue;

    char fullPath[PATH_MAX + 1];
    joinDevicePath(fullPath, sizeof(fullPath), d->currentPath, entry->d_name);

    struct stat st = {0};
    int isDir = stat(fullPath, &st) == 0 && S_ISDIR(st.st_mode);
    if (d->neutrinoPick && !isDir) {
      const char *ext = strrchr(entry->d_name, '.');
      if (!ext || strcasecmp(ext, ".elf"))
        continue;
    }
    if (d->itemCount == MAX_SELECTOR_ITEMS) {
      char message[UI_OSD_MESSAGE_SIZE];
      snprintf(message, sizeof(message), uiStr(UI_STR_DIRECTORY_LIMIT_FMT), MAX_SELECTOR_ITEMS);
      showOSD(message, 120);
      break;
    }

    SelectorItem *it = &d->items[d->itemCount++];
    snprintf(it->name, sizeof(it->name), "%s", entry->d_name);
    it->isDir = isDir;
  }
  closedir(dir);

  int start = 0;
  if (d->itemCount > 0 && !strcmp(d->items[0].name, ".."))
    start = 1;
  sortItems(&d->items[start], d->itemCount - start);
}

static void loadInitialDirectory(FileSelectorData *d) {
  char filename[sizeof(d->items[0].name)] = "";
  struct stat st;
  if (!isMountRoot(d->currentPath, d->rootMount) && (stat(d->currentPath, &st) != 0 || !S_ISDIR(st.st_mode))) {
    // A saved file path opens its containing directory.
    char *sep = strrchr(d->currentPath, '/');
    if (!sep)
      sep = strchr(d->currentPath, ':');
    if (sep) {
      snprintf(filename, sizeof(filename), "%s", sep + 1);
      if (*sep == ':')
        sep++;
      *sep = '\0';
    }
  }

  loadDirectory(d);
  for (int i = 0; i < d->itemCount; i++) {
    if (!d->items[i].isDir && !strcmp(d->items[i].name, filename)) {
      d->selected = i;
      break;
    }
  }
}

static void fileSelectorOnEnter(View *v) {
  if (s_data.currentPath[0] == '\0') {
    enterDeviceList(&s_data);
    return;
  }
  if (!s_data.boundedMount)
    getMountpointFromPath(s_data.currentPath, s_data.rootMount, sizeof(s_data.rootMount));
  loadInitialDirectory(&s_data);
}

static int fileSelectorVisibleRows(int listTop, int listBottom, int lineH) {
  int rows = (listBottom - listTop) / lineH;
  if (rows < 1)
    rows = 1;
  return rows;
}

static void fileSelectorLayout(int lineH, int headerRows, int *vx1, int *vy1, int *vx2, int *vy2, int *listTop, int *listBottom) {
  const int G = SCENE_KEEPOUT;
  int panelW = uiContentPanelWidth();
  *vx1 = uiContentPanelLeft();
  *vx2 = *vx1 + panelW;
  *vy1 = SCENE_KEEPOUT + lineH + G;
  *vy2 = SCENE_CONTENT_BOTTOM - G;
  if (*vy2 < *vy1 + lineH * 3)
    *vy2 = *vy1 + lineH * 3;
  *listTop = *vy1 + SCENE_KEEPOUT + headerRows * lineH;
  *listBottom = *vy2 - SCENE_KEEPOUT;
  if (*listBottom < *listTop + lineH)
    *listBottom = *listTop + lineH;
}

static const char *fileSelectorHeading(const FileSelectorData *d) {
  if (d->neutrinoPick)
    return (d->mode == SelectorMode_Devices) ? uiStr(UI_STR_SELECT_NEUTRINO_DEVICE) : uiStr(UI_STR_SELECT_NEUTRINO_ELF);
  if (d->heading[0])
    return d->heading;
  return (d->mode == SelectorMode_Devices) ? uiStr(UI_STR_SELECT_DEVICE) : uiStr(UI_STR_SELECT_FILE);
}

static void fileSelectorDraw(View *v, int zOrder) {
  FileSelectorData *d = &s_data;

  int lineH = uiFontLineHeight();
  int browsing = d->mode == SelectorMode_Browse;

  int vx1, vy1, vx2, vy2, listTop, listBottom;
  fileSelectorLayout(lineH, browsing ? 2 : 1, &vx1, &vy1, &vx2, &vy2, &listTop, &listBottom);
  int rows = fileSelectorVisibleRows(listTop, listBottom, lineH);
  int centerX = (vx1 + vx2) / 2;
  int leftX = vx1 + SCENE_KEEPOUT;
  int rightX = vx2 - SCENE_KEEPOUT;

  uiDrawRectRounded(gsGlobal, vx1, vy1, vx2, vy2, POPUP_ROUNDRECT_RADIUS, zOrder, ModalBGColor);
  fontRenderString(FONT_DEFAULT, centerX, vy1 + SCENE_KEEPOUT, FONT_ALIGN_HCENTER, 0, 0, zOrder, fileSelectorHeading(d), HeaderTextColor);

  if (browsing) {
    char path[120];
    uiTrimPathMiddle(d->currentPath, path, sizeof(path), NULL);
    int width = scaleScaleX(rightX - leftX);
    for (size_t size = strlen(path); fontCalcDimensionsFirstLine(FONT_DEFAULT, path) > width; size--)
      uiTrimPathMiddle(d->currentPath, path, size, NULL);
    fontRenderInRect(FONT_DEFAULT, leftX, listTop - lineH, rightX, listTop, FONT_ALIGN_HCENTER | FONT_ALIGN_VCENTER, zOrder, path, HeaderTextColor);
  }

  if (d->selected < d->scroll)
    d->scroll = d->selected;
  if (d->selected >= d->scroll + rows)
    d->scroll = d->selected - rows + 1;
  if (d->scroll < 0)
    d->scroll = 0;

  int first = d->scroll;
  int last = first + rows;
  if (last > d->itemCount)
    last = d->itemCount;

  int entryY = listTop;
  for (int i = first; i < last; i++) {
    uint64_t col = (i == d->selected) ? ColorSelected : FontMainColor;
    char line[sizeof(d->items[i].name) + 1];
    if (d->items[i].isDir)
      snprintf(line, sizeof(line), "%s/", d->items[i].name);
    else
      snprintf(line, sizeof(line), "%s", d->items[i].name);
    fontRenderInRect(FONT_DEFAULT, leftX, entryY, rightX, entryY + lineH, FONT_ALIGN_LEFT | FONT_ALIGN_VCENTER, zOrder + 1, line, col);
    entryY += lineH;
  }

  // Cover the prompts from the scene below the picker.
  uiDrawRect(gsGlobal, 0, SCENE_CONTENT_BOTTOM, SCENE_VW, SCENE_VH, zOrder + 1, BGColor);
  uiDrawScenePrompt(gsGlobal, 0, zOrder + 2, HeaderTextColor, ICON_TRIANGLE, uiStr(UI_STR_BACK));
  uiDrawScenePrompt2(gsGlobal, 3, zOrder + 2, HeaderTextColor, ICON_CROSS, ICON_CIRCLE, uiStr(UI_STR_SELECT));
}

static void navigateParent(FileSelectorData *d) {
  if (isMountRoot(d->currentPath, d->rootMount)) {
    enterDeviceList(d);
    return;
  }

  char *slash = strrchr(d->currentPath, '/');
  if (slash && slash > d->currentPath) {
    *slash = '\0';
    loadDirectory(d);
  } else {
    enterDeviceList(d);
  }
}

static ViewResult fileSelectorOnInput(View *v, int padInput) {
  FileSelectorData *d = &s_data;

  if (padInput & PAD_TRIANGLE) {
    if (d->boundedMount && d->mode == SelectorMode_Browse && isMountRoot(d->currentPath, d->rootMount))
      return ViewResult_Pop;
    if (d->mode == SelectorMode_Devices)
      return ViewResult_Pop;
    navigateParent(d);
    return ViewResult_Continue;
  }

  if (d->itemCount <= 0)
    return ViewResult_Continue;

  if (padInput & PAD_UP) {
    d->selected--;
    if (d->selected < 0)
      d->selected = d->itemCount - 1;
    return ViewResult_Continue;
  }
  if (padInput & PAD_DOWN) {
    d->selected++;
    if (d->selected >= d->itemCount)
      d->selected = 0;
    return ViewResult_Continue;
  }

  if (padInput & PAD_SELECT_ACTION) {
    const SelectorItem *it = &d->items[d->selected];
    if (d->mode == SelectorMode_Devices) {
      snprintf(d->rootMount, sizeof(d->rootMount), "%s", it->name);
      snprintf(d->currentPath, sizeof(d->currentPath), "%s", it->name);
      loadDirectory(d);
      return ViewResult_Continue;
    }

    if (it->isDir) {
      if (!strcmp(it->name, "..")) {
        navigateParent(d);
      } else {
        char nextPath[PATH_MAX + 1];
        joinDevicePath(nextPath, sizeof(nextPath), d->currentPath, it->name);
        snprintf(d->currentPath, sizeof(d->currentPath), "%s", nextPath);
        loadDirectory(d);
      }
      return ViewResult_Continue;
    }

    char selectedPath[PATH_MAX + 1];
    joinDevicePath(selectedPath, sizeof(selectedPath), d->currentPath, it->name);
    if (d->onDone)
      d->onDone(selectedPath, d->doneUserdata);
    return ViewResult_Pop;
  }
  return ViewResult_Continue;
}

static void configureSelector(FileSelectorDoneFn onDone, void *userdata, const char *heading) {
  memset(&s_data, 0, sizeof(s_data));
  s_data.onDismiss = s_dismissNotifierPending;
  s_data.dismissUserdata = s_dismissUserdataPending;
  s_dismissNotifierPending = NULL;
  s_dismissUserdataPending = NULL;
  s_data.onDone = onDone;
  s_data.doneUserdata = userdata;
  if (heading && heading[0])
    snprintf(s_data.heading, sizeof(s_data.heading), "%s", heading);
}

void fileSelectorConfigure(const char *initialPath, FileSelectorDoneFn onDone, void *userdata, const char *heading) {
  configureSelector(onDone, userdata, heading);
  if (initialPath && initialPath[0])
    snprintf(s_data.currentPath, sizeof(s_data.currentPath), "%s", initialPath);
}

void fileSelectorConfigureForMount(const char *mountRoot, const char *initialPath, FileSelectorDoneFn onDone, void *userdata, const char *heading) {
  configureSelector(onDone, userdata, heading);
  s_data.boundedMount = 1;
  if (!mountRoot || !mountRoot[0])
    return;
  snprintf(s_data.rootMount, sizeof(s_data.rootMount), "%s", mountRoot);
  snprintf(s_data.currentPath, sizeof(s_data.currentPath), "%s", s_data.rootMount);

  if (!initialPath || !initialPath[0])
    return;
  if (!strchr(initialPath, ':')) {
    joinDevicePath(s_data.currentPath, sizeof(s_data.currentPath), s_data.rootMount, initialPath);
    return;
  }

  size_t rootLen = strlen(s_data.rootMount);
  if (!strncmp(initialPath, s_data.rootMount, rootLen) &&
      (s_data.rootMount[rootLen - 1] == ':' || s_data.rootMount[rootLen - 1] == '/' ||
       initialPath[rootLen] == '\0' || initialPath[rootLen] == '/'))
    snprintf(s_data.currentPath, sizeof(s_data.currentPath), "%s", initialPath);
}

void fileSelectorSetNeutrinoMode(void) { s_data.neutrinoPick = 1; }

struct View *fileSelectorGetView(void) {
  s_view = (View){
      .type = ViewType_Modal,
      .userdata = &s_data,
      .onEnter = fileSelectorOnEnter,
      .onLeave = fileSelectorOnLeave,
      .draw = fileSelectorDraw,
      .onInput = fileSelectorOnInput,
  };
  return &s_view;
}
