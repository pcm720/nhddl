#include "config/theme.h"
#include "config/arguments.h"
#include "config/common.h"
#include "config/config.h"
#include <stdlib.h>
#include <string.h>

static ThemeConfig s_theme = {
    .background = THEME_DEFAULT_BACKGROUND,
    .panel = THEME_DEFAULT_PANEL,
    .text = THEME_DEFAULT_TEXT,
    .heading = THEME_DEFAULT_HEADING,
    .selected = THEME_DEFAULT_SELECTED,
    .dim = THEME_DEFAULT_DIM,
};
static int s_themeLoaded;

const ThemeConfig *getThemeConfig(void) { return &s_theme; }

static void readThemeColor(ArgumentList *options, const char *key, uint32_t *color, size_t digits) {
  Argument *arg = getArgument(options, key);
  if (!arg || arg->isDisabled || !arg->value)
    return;

  if (strlen(arg->value) == digits && strspn(arg->value, "0123456789abcdefABCDEF") == digits)
    *color = strtoul(arg->value, NULL, 16);
}

void loadThemeConfig(void) {
  if (s_themeLoaded)
    return;
  const char *root = getNHDDLRoot();
  if (!root || !root[0])
    return;

  char path[PATH_MAX];
  joinDevicePath(path, sizeof(path), root, "theme/theme.cnf");
  ArgumentList options = {0};
  if (loadArgumentList(&options, NULL, path) != 0)
    return;

  readThemeColor(&options, "bg_screen", &s_theme.background, 6);
  readThemeColor(&options, "bg_popup", &s_theme.panel, 6);
  readThemeColor(&options, "text_primary", &s_theme.text, 6);
  readThemeColor(&options, "text_secondary", &s_theme.heading, 6);
  readThemeColor(&options, "text_selected", &s_theme.selected, 6);
  readThemeColor(&options, "bg_overlay", &s_theme.dim, 8);
  freeArgumentListNodes(&options);
  s_themeLoaded = 1;
}
