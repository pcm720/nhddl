#ifndef _CONFIG_THEME_H_
#define _CONFIG_THEME_H_

#include <stdint.h>

#define THEME_FIXED_BLACK 0x000000
#define THEME_DEFAULT_BACKGROUND 0x000000
#define THEME_DEFAULT_PANEL 0x101010
#define THEME_DEFAULT_TEXT 0x808080
#define THEME_DEFAULT_HEADING 0x505050
#define THEME_DEFAULT_SELECTED 0x0072A0
#define THEME_DEFAULT_DIM 0x00000080

// RGB colors, except dim which is RGBA.
typedef struct {
  uint32_t background;
  uint32_t panel;
  uint32_t text;
  uint32_t heading;
  uint32_t selected;
  uint32_t dim;
} ThemeConfig;

const ThemeConfig *getThemeConfig(void);
void loadThemeConfig(void);

#endif
