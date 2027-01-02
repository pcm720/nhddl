// Shared colors and globals used by scene modules.
#ifndef _UI_UI_SHARED_H_
#define _UI_UI_SHARED_H_

#include "config/theme.h"
#include "ui/ui_context.h"
#include <gsKit.h>

typedef struct {
  uint64_t background;
  uint64_t panel;
  uint64_t text;
  uint64_t heading;
  uint64_t selected;
  uint64_t dim;
} UIColors;

#define UI_THEME_COLOR(rgb, alpha) GS_SETREG_RGBA(((rgb) >> 16) & 0xFF, ((rgb) >> 8) & 0xFF, (rgb) & 0xFF, (alpha))

static const uint64_t DefaultBlack = UI_THEME_COLOR(THEME_FIXED_BLACK, 0x80);
static const uint64_t DefaultText = UI_THEME_COLOR(THEME_DEFAULT_TEXT, 0x80);
static const uint64_t DefaultHeading = UI_THEME_COLOR(THEME_DEFAULT_HEADING, 0x80);

extern UIColors uiColors;
void uiInitThemeColors(void);
void uiLoadThemeAssets(void);
void uiFreeThemeAssets(void);
int uiLoadThemeFont(void);
void uiLoadThemeBackground(GSGLOBAL *gs);
void uiFreeThemeBackground(GSGLOBAL *gs);
void uiDrawThemeBackground(GSGLOBAL *gs, int z);

struct ViewStack;

extern GSGLOBAL *gsGlobal;
extern struct ViewStack *viewStack;
extern UiContext uiContext;

void showOSD(const char *msg, int frames);

const char *getOSDMessage(void);

void uiCleanup(void);

// Reapply getVMode()/getWidescreen()
void uiApplyDisplaySettings(void);

#endif
