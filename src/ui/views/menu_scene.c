#include "ui/views/menu_scene.h"
#include "backends/backends.h"
#include "backends/cache.h"
#include "config/config.h"
#include "devices/devices.h"
#include "devices/pad.h"
#include "devices/utils.h"
#include "neutrino/neutrino.h"
#include "ui/draw.h"
#include "ui/folder_view.h"
#include "ui/font.h"
#include "ui/icons.h"
#include "ui/layout.h"
#include "ui/popup_list.h"
#include "ui/scale.h"
#include "ui/strings.h"
#include "ui/ui_context.h"
#include "ui/ui_shared.h"
#include "ui/view.h"
#include "ui/views/exit_modal.h"
#include "ui/views/file_selector_scene.h"
#include "ui/views/main_scene.h"
#include "ui/worker/worker.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
  MenuPage_Main,
  MenuPage_Devices,
  MenuPage_Options,
  MenuPage_NeutrinoInfo,
  MenuPage_VideoMode,
  MenuPage_ProbeDelay,
  MenuPage_Autolaunch,
  MenuPage_Language,
} MenuPage;

typedef struct {
  DeviceType enabledDevices;
  VModeType vmode;
  int widescreen;
  int folderView;
  int probeDelay;
  int autolaunch;
  char neutrinoPath[PATH_MAX + 1];
  char lang[8];
} MenuSettings;

static View s_view;
static MenuPage s_page;
static int s_menuSelection;
static MenuSettings s_settings;
static DeviceType deviceTypes[MAX_DEVICES];
static uint8_t deviceCount;

static void menuDraw(View *v, int zOrder);
static ViewResult menuOnInput(View *v, int padInput);

static const int s_probeDelayChoices[] = {0, 3, 5, 10, 15, 20};
static const int s_autolaunchChoices[] = {0, 3, 5, 10, 15, 30};
#define PROBE_DELAY_COUNT ((int)(sizeof(s_probeDelayChoices) / sizeof(s_probeDelayChoices[0])))
#define AUTOLAUNCH_COUNT ((int)(sizeof(s_autolaunchChoices) / sizeof(s_autolaunchChoices[0])))

static int findChoiceIndex(const int *choices, int count, int value) {
  for (int i = 0; i < count; i++) {
    if (choices[i] == value)
      return i;
  }
  return 0;
}

static const char *videoModeToLabel(VModeType v) {
  switch (v) {
  case VMode_480i:
    return uiStr(UI_STR_NTSC_480I);
  case VMode_576i:
    return uiStr(UI_STR_PAL_576I);
  case VMode_480p:
    return uiStr(UI_STR_MODE_480P);
  case VMode_576p:
    return uiStr(UI_STR_MODE_576P);
  case VMode_720p:
    return uiStr(UI_STR_MODE_720P);
  default:
    return uiStr(UI_STR_SYSTEM_DEFAULT);
  }
}

static void onNeutrinoPathSelected(const char *path, void *userdata) {
  if (!path || !path[0])
    return;
  snprintf(s_settings.neutrinoPath, sizeof(s_settings.neutrinoPath), "%s", path);
  showOSD(uiStr(UI_STR_NEUTRINO_PATH_UPDATED), 120);
}

static int requestRescan(MainSceneData *d, DeviceType devices, WorkerJobType job, int saveAfterRescan) {
  if (workerGetState() != WorkerState_Idle)
    return -1;

  setEnabledDevices(devices);
  mainSceneBeginBackendResync(d);
  uiGetContext()->pendingSaveAfterRescan = saveAfterRescan;
  return workerRequest(job);
}

static void applyAndSaveSettings(MainSceneData *d) {
  int rescan = s_settings.enabledDevices != getEnabledDevices();
  if (workerGetState() != WorkerState_Idle) {
    showOSD(uiStr(rescan ? UI_STR_RESCAN_BUSY : UI_STR_SAVE_BUSY), 120);
    return;
  }

  if (s_settings.vmode == VMode_720p)
    s_settings.widescreen = 1;
  int displayChanged = s_settings.vmode != getVMode() || s_settings.widescreen != getWidescreen();
  setVMode(s_settings.vmode);
  setWidescreen(s_settings.widescreen);
  setFolderView(s_settings.folderView);
  setProbeDelay(s_settings.probeDelay);
  setAutolaunchTimeout(s_settings.autolaunch);
  setNeutrinoPath(s_settings.neutrinoPath);
  setLang(s_settings.lang);
  setUiLanguageByCode(s_settings.lang);
  if (displayChanged)
    uiApplyDisplaySettings();

  if (d->folderMode != s_settings.folderView) {
    d->folderMode = s_settings.folderView;
    if (d->folderMode)
      folderViewResetRoot(&d->folderView);
    d->listDirty = 1;
  }

  if (rescan) {
    if (requestRescan(d, s_settings.enabledDevices, WorkerJob_Rescan, 1) == 0)
      showOSD(uiStr(UI_STR_UPDATING_DEVICES), 120);
  } else {
    workerRequest(WorkerJob_SaveConfig);
  }
}

static void menuOnEnter(View *v) {
  // Restore the language preview when returning from a child view.
  setUiLanguageByCode(s_settings.lang);
}

#define POPUP_W 240
#define POPUP_X (SCENE_VW - POPUP_W) / 2
#define ENTRY_COUNT 7
#define MAIN_MENU_NHDDL_OPTIONS 1
#define MAIN_MENU_NEUTRINO_INFO 5
#define NEUTRINO_PATH_ROW 3

static void openNeutrinoInfo(void);

static int isNeutrinoPathSelected(void) { return s_page == MenuPage_Options && s_menuSelection == NEUTRINO_PATH_ROW; }

static const char *mainMenuEntry(int i) {
  switch (i) {
  case 0:
    return uiStr(UI_STR_ENABLED_DEVICES);
  case 1:
    return uiStr(UI_STR_NHDDL_OPTIONS);
  case 2:
    return uiStr(UI_STR_SAVE_AND_APPLY);
  case 3:
    return uiStr(UI_STR_RELOAD_LIST);
  case 4:
    return uiStr(UI_STR_REBUILD_CACHE);
  case MAIN_MENU_NEUTRINO_INFO:
    return uiStr(UI_STR_NEUTRINO_VERSION_MENU);
  default:
    return uiStr(UI_STR_EXIT);
  }
}

static void mainMenuDraw(int zOrder) {
  const int POPUP_H = SCENE_KEEPOUT + (SCENE_ROW_SIZE * (ENTRY_COUNT + 2));
  const int vx1 = POPUP_X, vy1 = (SCENE_VH - POPUP_H) / 2;
  const int vx2 = POPUP_X + POPUP_W, vy2 = vy1 + POPUP_H;
  const int centerX = (vx1 + vx2) / 2;

  uiDrawRectRounded(gsGlobal, vx1, vy1, vx2, vy2, POPUP_ROUNDRECT_RADIUS, zOrder, uiColors.panel);
  fontRenderString(FONT_DEFAULT, centerX, vy1 + SCENE_KEEPOUT, FONT_ALIGN_HCENTER, 0, 0, zOrder, uiStr(UI_STR_MAIN_MENU), uiColors.heading);
  int optionY = vy1 + SCENE_KEEPOUT + SCENE_ROW_SIZE * 1.5;
  for (int i = 0; i < ENTRY_COUNT; i++) {
    uint64_t col = (i == s_menuSelection) ? uiColors.selected : uiColors.text;
    fontRenderString(FONT_DEFAULT, centerX, optionY, FONT_ALIGN_HCENTER, 0, 0, zOrder, mainMenuEntry(i), col);
    optionY += SCENE_ROW_SIZE;
  }
}

static ViewResult mainMenuOnInput(View *v, int padInput) {
  MainSceneData *d = (MainSceneData *)v->userdata;

  if (padInput & PAD_TRIANGLE)
    return ViewResult_Pop;
  if (padInput & PAD_UP) {
    s_menuSelection--;
    if (s_menuSelection < 0)
      s_menuSelection = ENTRY_COUNT - 1;
    return ViewResult_Continue;
  }
  if (padInput & PAD_DOWN) {
    s_menuSelection++;
    if (s_menuSelection >= ENTRY_COUNT)
      s_menuSelection = 0;
    return ViewResult_Continue;
  }
  if (padInput & PAD_SELECT_ACTION) {
    switch (s_menuSelection) {
    case 0:
      s_menuSelection = 0;
      s_page = MenuPage_Devices;
      break;
    case MAIN_MENU_NHDDL_OPTIONS:
      s_menuSelection = 0;
      s_page = MenuPage_Options;
      break;
    case 2:
      applyAndSaveSettings(d);
      break;
    case 3:
      if (requestRescan(d, getEnabledDevices(), WorkerJob_Rescan, 0) != 0)
        showOSD(uiStr(UI_STR_RELOAD_BUSY), 120);
      else
        showOSD(uiStr(UI_STR_RELOADING), 120);
      break;
    case 4:
      if (requestRescan(d, getEnabledDevices(), WorkerJob_RebuildCache, 0) != 0)
        showOSD(uiStr(UI_STR_REBUILD_CACHE_BUSY), 120);
      else
        showOSD(uiStr(UI_STR_REBUILDING_CACHE), 120);
      break;
    case MAIN_MENU_NEUTRINO_INFO:
      if (workerGetState() == WorkerState_Idle)
        openNeutrinoInfo();
      else
        showOSD(uiStr(UI_STR_UPDATE_BUSY), 120);
      break;
    case 6:
      viewStackPush(viewStack, exitModalGetView());
      break;
    }
  }
  return ViewResult_Continue;
}

static void menuOnLeave(View *v) {
  // Restore the saved language when leaving or covering the menu.
  setUiLanguageByCode(getLang());
}

struct View *menuGetView(void) {
  s_page = MenuPage_Main;
  s_menuSelection = 0;
  deviceCount = getSupportedDeviceTypesArray(deviceTypes, MAX_DEVICES);
  s_settings.enabledDevices = getEnabledDevices();
  s_settings.vmode = getVMode();
  s_settings.widescreen = getWidescreen();
  s_settings.folderView = getFolderView();
  s_settings.probeDelay = getProbeDelay();
  s_settings.autolaunch = getAutolaunchTimeout();
  snprintf(s_settings.neutrinoPath, sizeof(s_settings.neutrinoPath), "%s", getNeutrinoPath());
  snprintf(s_settings.lang, sizeof(s_settings.lang), "%s", getLang());

  s_view = (View){
      .type = ViewType_Modal,
      .userdata = NULL,
      .onEnter = menuOnEnter,
      .onLeave = menuOnLeave,
      .hasFooterPrompts = isNeutrinoPathSelected,
      .draw = menuDraw,
      .onInput = menuOnInput,
  };
  return &s_view;
}

//
// Device selection subview
//

static PopupListItem s_deviceItems[MAX_DEVICES];

static int deviceSelectorIsOn(int index, void *userdata) {
  if (index < 0 || index >= deviceCount)
    return 0;
  return (s_settings.enabledDevices & deviceTypes[index]) != 0;
}

static void deviceSelectorActivate(int index, View *v, void *userdata) {
  if (index < 0 || index >= deviceCount)
    return;
  DeviceType t = deviceTypes[index];
  // Clear mutually exclusive backends before toggle
  s_settings.enabledDevices &= ~getConflictingDeviceTypes(t);
  s_settings.enabledDevices ^= t;
}

static ViewResult deviceSelectorOnBack(View *v, void *userdata) {
  MainSceneData *d = (MainSceneData *)userdata;
  if (s_settings.enabledDevices != getEnabledDevices()) {
    if (requestRescan(d, s_settings.enabledDevices, WorkerJob_Rescan, 0) != 0) {
      showOSD(uiStr(UI_STR_UPDATE_BUSY), 120);
      return ViewResult_Continue;
    }
    showOSD(uiStr(UI_STR_UPDATING_DEVICES), 120);
  }
  s_menuSelection = 0;
  s_page = MenuPage_Main;
  return ViewResult_Continue;
}

static PopupListDesc makeDeviceSelectorDesc(View *v) {
  for (int i = 0; i < deviceCount; i++) {
    s_deviceItems[i].label = getDeviceString(deviceTypes[i]);
    s_deviceItems[i].getValue = NULL;
    s_deviceItems[i].onActivate = deviceSelectorActivate;
    s_deviceItems[i].onAdjust = NULL;
  }
  PopupListDesc desc = {
      .title = uiStr(UI_STR_DEVICES),
      .style = PopupList_Choices,
      .items = s_deviceItems,
      .count = deviceCount,
      .selection = &s_menuSelection,
      .userdata = v->userdata,
      .isOn = deviceSelectorIsOn,
      .onBack = deviceSelectorOnBack,
  };
  return desc;
}

//
// NHDDL options + sub-popups via PopupList
//

static ViewResult optionsBackToMain(View *v, void *userdata) {
  s_menuSelection = MAIN_MENU_NHDDL_OPTIONS;
  s_page = MenuPage_Main;
  return ViewResult_Continue;
}

static ViewResult choiceBackToOptions(View *v, void *userdata) {
  int restoreSel = (int)(intptr_t)userdata;
  s_menuSelection = restoreSel;
  s_page = MenuPage_Options;
  return ViewResult_Continue;
}

static void optionsGetValue(int index, char *buf, size_t bufSize, void *userdata) {
  switch (index) {
  case 0:
    snprintf(buf, bufSize, "%s, %s", videoModeToLabel(s_settings.vmode), s_settings.widescreen ? "16:9" : "4:3");
    break;
  case 1:
    if (s_settings.probeDelay > 0)
      snprintf(buf, bufSize, "%d s", s_settings.probeDelay);
    else
      snprintf(buf, bufSize, "%s", uiStr(UI_STR_PROBE_DELAY_DEFAULT));
    break;
  case 2:
    if (s_settings.autolaunch > 0)
      snprintf(buf, bufSize, "%d s", s_settings.autolaunch);
    else
      snprintf(buf, bufSize, "%s", uiStr(UI_STR_OFF));
    break;
  case NEUTRINO_PATH_ROW:
    uiTrimPathMiddle(s_settings.neutrinoPath, buf, bufSize, uiStr(UI_STR_NOT_SET));
    break;
  case 4: {
    int idx = 0;
    for (int i = 0; i < uiLanguageCount(); i++) {
      if (!strcmp(uiLanguageCode(i), s_settings.lang)) {
        idx = i;
        break;
      }
    }
    snprintf(buf, bufSize, "%s", uiLanguageName(idx));
    break;
  }
  case 5:
    snprintf(buf, bufSize, "%s", s_settings.folderView ? uiStr(UI_STR_YES) : uiStr(UI_STR_NO));
    break;
  default:
    buf[0] = '\0';
    break;
  }
}

static void optionsActivate(int index, View *v, void *userdata) {
  if (index == 0) {
    s_menuSelection = 0;
    s_page = MenuPage_VideoMode;
  } else if (index == 1) {
    s_menuSelection = findChoiceIndex(s_probeDelayChoices, PROBE_DELAY_COUNT, s_settings.probeDelay);
    s_page = MenuPage_ProbeDelay;
  } else if (index == 2) {
    s_menuSelection = findChoiceIndex(s_autolaunchChoices, AUTOLAUNCH_COUNT, s_settings.autolaunch);
    s_page = MenuPage_Autolaunch;
  } else if (index == NEUTRINO_PATH_ROW) {
    fileSelectorConfigure(s_settings.neutrinoPath, onNeutrinoPathSelected, NULL, NULL);
    fileSelectorSetNeutrinoMode();
    viewStackPush(viewStack, fileSelectorGetView());
  } else if (index == 4) {
    s_menuSelection = 0;
    for (int i = 0; i < uiLanguageCount(); i++) {
      if (!strcmp(uiLanguageCode(i), s_settings.lang)) {
        s_menuSelection = i;
        break;
      }
    }
    s_page = MenuPage_Language;
  }
}

static void optionsAdjust(int index, int dir, void *userdata) {
  if (index == 5)
    s_settings.folderView = !s_settings.folderView;
}

static PopupListItem s_optionsItems[6];

static PopupListDesc makeOptionsDesc(void) {
  s_optionsItems[0] = (PopupListItem){uiStr(UI_STR_VIDEO_MODE), optionsGetValue, optionsActivate, NULL};
  s_optionsItems[1] = (PopupListItem){uiStr(UI_STR_PROBE_DELAY), optionsGetValue, optionsActivate, NULL};
  s_optionsItems[2] = (PopupListItem){uiStr(UI_STR_AUTOLAUNCH), optionsGetValue, optionsActivate, NULL};
  s_optionsItems[NEUTRINO_PATH_ROW] = (PopupListItem){uiStr(UI_STR_NEUTRINO_PATH), optionsGetValue, optionsActivate, NULL};
  s_optionsItems[4] = (PopupListItem){uiStr(UI_STR_LANGUAGE), optionsGetValue, optionsActivate, NULL};
  s_optionsItems[5] = (PopupListItem){uiStr(UI_STR_FOLDER_VIEW), optionsGetValue, NULL, optionsAdjust};
  PopupListDesc desc = {
      .title = uiStr(UI_STR_NHDDL_OPTIONS),
      .style = PopupList_ValueRows,
      .items = s_optionsItems,
      .count = 6,
      .selection = &s_menuSelection,
      .userdata = NULL,
      .isOn = NULL,
      .onBack = optionsBackToMain,
  };
  return desc;
}

#define NEUTRINO_INFO_PATH_ROWS 5

static char s_neutrinoInfoPath[PATH_MAX];
static char s_neutrinoVersion[POPUP_LIST_VALUE_SIZE];
static size_t s_neutrinoPathLineEnds[PATH_MAX];
static int s_neutrinoPathLineCount;
static int s_neutrinoPathFirstLine;
static PopupListItem s_neutrinoInfoItems[1 + NEUTRINO_INFO_PATH_ROWS];

static void openNeutrinoInfo(void) {
  s_page = MenuPage_NeutrinoInfo;
  s_neutrinoVersion[0] = '\0';
  s_neutrinoPathLineCount = 0;
  s_neutrinoPathFirstLine = 0;
  if (findNeutrinoELF(s_neutrinoInfoPath))
    return;

  getNeutrinoVersion(s_neutrinoInfoPath, s_neutrinoVersion, sizeof(s_neutrinoVersion));
  int versionLabelWidth = fontCalcDimensionsFirstLine(FONT_DEFAULT, uiStr(UI_STR_NEUTRINO_VERSION));
  int pathLabelWidth = fontCalcDimensionsFirstLine(FONT_DEFAULT, uiStr(UI_STR_PATH));
  int labelWidth = versionLabelWidth > pathLabelWidth ? versionLabelWidth : pathLabelWidth;
  // Match the popup's outer margins, inner padding, and gap between columns.
  int width = scaleScaleX(SCENE_VW - 5 * SCENE_KEEPOUT - 2) - labelWidth;

  size_t start = 0;
  while (s_neutrinoInfoPath[start]) {
    size_t end = start;
    do {
      size_t next = end + 1;
      while (((unsigned char)s_neutrinoInfoPath[next] & 0xC0) == 0x80)
        next++;
      char saved = s_neutrinoInfoPath[next];
      s_neutrinoInfoPath[next] = '\0';
      int fits = next - start < POPUP_LIST_VALUE_SIZE && fontCalcDimensionsFirstLine(FONT_DEFAULT, s_neutrinoInfoPath + start) <= width;
      s_neutrinoInfoPath[next] = saved;
      if (!fits && end > start)
        break;
      end = next;
    } while (s_neutrinoInfoPath[end]);
    s_neutrinoPathLineEnds[s_neutrinoPathLineCount++] = end;
    start = end;
  }
}

static void neutrinoInfoGetValue(int index, char *buf, size_t bufSize, void *userdata) {
  if (index == 0) {
    snprintf(buf, bufSize, "%s", s_neutrinoVersion[0] ? s_neutrinoVersion : uiStr(UI_STR_VERSION_UNKNOWN));
  } else if (s_neutrinoPathLineCount == 0) {
    snprintf(buf, bufSize, "%s", uiStr(UI_STR_NEUTRINO_NOT_FOUND));
  } else {
    int line = s_neutrinoPathFirstLine + index - 1;
    size_t start = line > 0 ? s_neutrinoPathLineEnds[line - 1] : 0;
    size_t end = s_neutrinoPathLineEnds[line];
    snprintf(buf, bufSize, "%.*s", (int)(end - start), s_neutrinoInfoPath + start);
  }
}

static ViewResult neutrinoInfoBack(View *v, void *userdata) {
  s_page = MenuPage_Main;
  return ViewResult_Continue;
}

static PopupListDesc makeNeutrinoInfoDesc(void) {
  int rows = s_neutrinoPathLineCount < NEUTRINO_INFO_PATH_ROWS ? s_neutrinoPathLineCount : NEUTRINO_INFO_PATH_ROWS;
  if (rows == 0)
    rows = 1;
  s_neutrinoInfoItems[0] = (PopupListItem){uiStr(UI_STR_NEUTRINO_VERSION), neutrinoInfoGetValue, NULL, NULL};
  for (int i = 0; i < rows; i++) {
    const char *label = i == 0 ? uiStr(UI_STR_PATH) : "";
    s_neutrinoInfoItems[i + 1] = (PopupListItem){label, neutrinoInfoGetValue, NULL, NULL};
  }
  return (PopupListDesc){
      .title = uiStr(UI_STR_NEUTRINO_INFO),
      .style = PopupList_ValueRows,
      .items = s_neutrinoInfoItems,
      .count = 1 + rows,
      .onBack = neutrinoInfoBack,
  };
}

static const VModeType s_vmodeChoices[] = {VMode_NONE, VMode_480i, VMode_576i, VMode_480p, VMode_576p, VMode_720p};
#define VMODE_RES_COUNT 6
#define VMODE_CHOICE_COUNT 7

static int videoModeIsOn(int index, void *userdata) {
  if (index < VMODE_RES_COUNT)
    return s_settings.vmode == s_vmodeChoices[index];
  return s_settings.widescreen;
}

static void videoModeActivate(int index, View *v, void *userdata) {
  if (index < VMODE_RES_COUNT) {
    s_settings.vmode = s_vmodeChoices[index];
    if (s_settings.vmode == VMode_720p)
      s_settings.widescreen = 1;
  } else if (s_settings.vmode != VMode_720p) {
    s_settings.widescreen = !s_settings.widescreen;
  }
}

static PopupListItem s_videoModeItems[VMODE_CHOICE_COUNT];

static PopupListDesc makeVideoModeDesc(void) {
  s_videoModeItems[0] = (PopupListItem){uiStr(UI_STR_SYSTEM_DEFAULT), NULL, videoModeActivate, NULL};
  s_videoModeItems[1] = (PopupListItem){uiStr(UI_STR_NTSC_480I), NULL, videoModeActivate, NULL};
  s_videoModeItems[2] = (PopupListItem){uiStr(UI_STR_PAL_576I), NULL, videoModeActivate, NULL};
  s_videoModeItems[3] = (PopupListItem){uiStr(UI_STR_MODE_480P), NULL, videoModeActivate, NULL};
  s_videoModeItems[4] = (PopupListItem){uiStr(UI_STR_MODE_576P), NULL, videoModeActivate, NULL};
  s_videoModeItems[5] = (PopupListItem){uiStr(UI_STR_MODE_720P), NULL, videoModeActivate, NULL};
  s_videoModeItems[6] = (PopupListItem){uiStr(UI_STR_WIDESCREEN), NULL, videoModeActivate, NULL};
  PopupListDesc desc = {
      .title = uiStr(UI_STR_VIDEO_MODE),
      .style = PopupList_Choices,
      .items = s_videoModeItems,
      .count = VMODE_CHOICE_COUNT,
      .selection = &s_menuSelection,
      .userdata = (void *)(intptr_t)0,
      .isOn = videoModeIsOn,
      .onBack = choiceBackToOptions,
  };
  return desc;
}

static void probeDelayActivate(int index, View *v, void *userdata) {
  if (index >= 0 && index < PROBE_DELAY_COUNT)
    s_settings.probeDelay = s_probeDelayChoices[index];
}

static void autolaunchActivate(int index, View *v, void *userdata) {
  if (index >= 0 && index < AUTOLAUNCH_COUNT)
    s_settings.autolaunch = s_autolaunchChoices[index];
}

static PopupListItem s_probeDelayItems[PROBE_DELAY_COUNT];
static PopupListItem s_autolaunchItems[AUTOLAUNCH_COUNT];

static const char *probeDelayLabel(int i) {
  switch (i) {
  case 0:
    return uiStr(UI_STR_PROBE_DELAY_DEFAULT);
  case 1:
    return uiStr(UI_STR_SEC_3);
  case 2:
    return uiStr(UI_STR_SEC_5);
  case 3:
    return uiStr(UI_STR_SEC_10);
  case 4:
    return uiStr(UI_STR_SEC_15);
  default:
    return uiStr(UI_STR_SEC_20);
  }
}

static const char *autolaunchLabel(int i) {
  switch (i) {
  case 0:
    return uiStr(UI_STR_OFF);
  case 1:
    return uiStr(UI_STR_SEC_3);
  case 2:
    return uiStr(UI_STR_SEC_5);
  case 3:
    return uiStr(UI_STR_SEC_10);
  case 4:
    return uiStr(UI_STR_SEC_15);
  default:
    return uiStr(UI_STR_SEC_30);
  }
}

static PopupListDesc makeProbeDelayDesc(void) {
  for (int i = 0; i < PROBE_DELAY_COUNT; i++) {
    s_probeDelayItems[i].label = probeDelayLabel(i);
    s_probeDelayItems[i].getValue = NULL;
    s_probeDelayItems[i].onActivate = probeDelayActivate;
    s_probeDelayItems[i].onAdjust = NULL;
  }
  PopupListDesc desc = {
      .title = uiStr(UI_STR_PROBE_DELAY),
      .style = PopupList_Choices,
      .items = s_probeDelayItems,
      .count = PROBE_DELAY_COUNT,
      .selection = &s_menuSelection,
      .userdata = (void *)(intptr_t)1,
      .isOn = NULL,
      .onBack = choiceBackToOptions,
  };
  return desc;
}

static PopupListDesc makeAutolaunchDesc(void) {
  for (int i = 0; i < AUTOLAUNCH_COUNT; i++) {
    s_autolaunchItems[i].label = autolaunchLabel(i);
    s_autolaunchItems[i].getValue = NULL;
    s_autolaunchItems[i].onActivate = autolaunchActivate;
    s_autolaunchItems[i].onAdjust = NULL;
  }
  PopupListDesc desc = {
      .title = uiStr(UI_STR_AUTOLAUNCH),
      .style = PopupList_Choices,
      .items = s_autolaunchItems,
      .count = AUTOLAUNCH_COUNT,
      .selection = &s_menuSelection,
      .userdata = (void *)(intptr_t)2,
      .isOn = NULL,
      .onBack = choiceBackToOptions,
  };
  return desc;
}

#define LANG_ITEM_MAX 16
static PopupListItem s_languageItems[LANG_ITEM_MAX];

static int languageIsOn(int index, void *userdata) {
  if (index < 0 || index >= uiLanguageCount())
    return 0;
  return !strcmp(uiLanguageCode(index), s_settings.lang);
}

static void languageActivate(int index, View *v, void *userdata) {
  if (index < 0 || index >= uiLanguageCount())
    return;
  snprintf(s_settings.lang, sizeof(s_settings.lang), "%s", uiLanguageCode(index));
  setUiLanguageByCode(s_settings.lang);
}

static PopupListDesc makeLanguageDesc(void) {
  int n = uiLanguageCount();
  if (n > LANG_ITEM_MAX)
    n = LANG_ITEM_MAX;
  for (int i = 0; i < n; i++) {
    s_languageItems[i].label = uiLanguageName(i);
    s_languageItems[i].getValue = NULL;
    s_languageItems[i].onActivate = languageActivate;
    s_languageItems[i].onAdjust = NULL;
  }
  PopupListDesc desc = {
      .title = uiStr(UI_STR_LANGUAGE),
      .style = PopupList_Choices,
      .items = s_languageItems,
      .count = n,
      .selection = &s_menuSelection,
      .userdata = (void *)(intptr_t)4,
      .isOn = languageIsOn,
      .onBack = choiceBackToOptions,
  };
  return desc;
}

static PopupListDesc menuPopupDesc(View *v) {
  switch (s_page) {
  case MenuPage_Devices:
    return makeDeviceSelectorDesc(v);
  case MenuPage_Options:
    return makeOptionsDesc();
  case MenuPage_NeutrinoInfo:
    return makeNeutrinoInfoDesc();
  case MenuPage_VideoMode:
    return makeVideoModeDesc();
  case MenuPage_ProbeDelay:
    return makeProbeDelayDesc();
  case MenuPage_Autolaunch:
    return makeAutolaunchDesc();
  case MenuPage_Language:
    return makeLanguageDesc();
  default:
    return (PopupListDesc){0};
  }
}

static void menuDraw(View *v, int zOrder) {
  if (s_page == MenuPage_Main) {
    mainMenuDraw(zOrder);
    return;
  }
  PopupListDesc desc = menuPopupDesc(v);
  popupListDraw(&desc, zOrder);
  if (isNeutrinoPathSelected() && viewStackTop(viewStack) == v)
    uiDrawScenePrompt(gsGlobal, 3, zOrder + 2, uiColors.heading, ICON_SQUARE, uiStr(UI_STR_CLEAR));
}

static ViewResult menuOnInput(View *v, int padInput) {
  if (uiGetContext()->exitRequested)
    return ViewResult_Pop;
  if (s_page == MenuPage_Main)
    return mainMenuOnInput(v, padInput);
  if (s_page == MenuPage_NeutrinoInfo && !(padInput & PAD_TRIANGLE)) {
    if ((padInput & PAD_UP) && s_neutrinoPathFirstLine > 0)
      s_neutrinoPathFirstLine--;
    if ((padInput & PAD_DOWN) && s_neutrinoPathFirstLine + NEUTRINO_INFO_PATH_ROWS < s_neutrinoPathLineCount)
      s_neutrinoPathFirstLine++;
    return ViewResult_Continue;
  }
  if (isNeutrinoPathSelected() && (padInput & PAD_SQUARE)) {
    s_settings.neutrinoPath[0] = '\0';
    return ViewResult_Continue;
  }
  PopupListDesc desc = menuPopupDesc(v);
  return popupListOnInput(&desc, v, padInput);
}
