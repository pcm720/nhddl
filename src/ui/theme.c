#include "ui/ui_shared.h"
#include "config/common.h"
#include "config/config.h"
#include "dprintf.h"
#include "ui/font.h"
#include "ui/png.h"
#include "ui/scale.h"
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

UIColors uiColors;
static void *s_font;
static size_t s_fontSize;
static GSTEXTURE s_background;
static int s_backgroundFits;

#define THEME_BG_WIDTH 640
#define THEME_BG_HEIGHT 480
#define GS_VRAM_BYTES (4 * 1024 * 1024)

void uiInitThemeColors(void) {
  const ThemeConfig *theme = getThemeConfig();
  unsigned int dimAlpha = ((theme->dim & 0xFF) * 128 + 127) / 255;
  uiColors.background = UI_THEME_COLOR(theme->background, 0x80);
  uiColors.panel = UI_THEME_COLOR(theme->panel, 0x80);
  uiColors.text = UI_THEME_COLOR(theme->text, 0x80);
  uiColors.heading = UI_THEME_COLOR(theme->heading, 0x80);
  uiColors.selected = UI_THEME_COLOR(theme->selected, 0x80);
  uiColors.dim = UI_THEME_COLOR(theme->dim >> 8, dimAlpha);
}

static void loadThemeFont(const char *path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return;

  long size = lseek(fd, 0, SEEK_END);
  lseek(fd, 0, SEEK_SET);
  void *data = size > 0 ? malloc(size) : NULL;
  if (data && read(fd, data, size) == size) {
    s_font = data;
    s_fontSize = size;
  } else
    free(data);
  close(fd);
}

static void loadThemeBackground(const char *path) {
  GSTEXTURE image = {0};
  if (loadPNGFromFile(&image, path, THEME_BG_WIDTH, THEME_BG_HEIGHT) != 0) {
    free(image.Mem);
    free(image.Clut);
    return;
  }

  image.Filter = GS_FILTER_LINEAR;
  s_background = image;
}

void uiLoadThemeAssets(void) {
  const char *root = getNHDDLRoot();
  if (!root || !root[0])
    return;

  char path[PATH_MAX];
  if (!s_font) {
    joinDevicePath(path, sizeof(path), root, "theme/font.ttf");
    loadThemeFont(path);
  }
  if (!s_background.Mem) {
    joinDevicePath(path, sizeof(path), root, "theme/bg.png");
    loadThemeBackground(path);
  }
}

void uiFreeThemeAssets(void) {
  free(s_font);
  free(s_background.Mem);
  free(s_background.Clut);
  s_font = NULL;
  s_fontSize = 0;
  s_background = (GSTEXTURE){0};
  s_backgroundFits = 0;
}

int uiLoadThemeFont(void) { return fontLoadMemory(s_font, s_fontSize, 0); }

void uiLoadThemeBackground(GSGLOBAL *gs) {
  s_backgroundFits = 0;
  if (!s_background.Mem)
    return;

  unsigned int size = gsKit_texture_size(s_background.Width, s_background.Height, s_background.PSM) + gsKit_texture_size(16, 16, s_background.ClutPSM);
  unsigned int pool = GS_VRAM_BYTES - gs->TexturePointer;
  if (size > pool) {
    DPRINTF("ui/theme: background needs %u bytes but the texture pool is %u bytes\n", size, pool);
    return;
  }
  s_backgroundFits = 1;
  DPRINTF("ui/theme: using %ux%u background (PSM 0x%x, %u of %u texture bytes)\n", s_background.Width, s_background.Height, s_background.PSM, size, pool);
}

void uiFreeThemeBackground(GSGLOBAL *gs) {
  if (s_backgroundFits)
    gsKit_TexManager_free(gs, &s_background);
  s_backgroundFits = 0;
}

void uiDrawThemeBackground(GSGLOBAL *gs, int z) {
  if (!s_backgroundFits)
    return;

  // Keep the 4:3 image as-is in widescreen and let the GS clip it.
  float height = gs->Height;
  if (scaleGetDisplayAspect() == ASPECT_16_9)
    height *= 4.0f / 3.0f;
  float y = (gs->Height - height) / 2;
  gsKit_TexManager_bind(gs, &s_background);
  // Darken the wallpaper under the title list and prompts.
  gsKit_prim_sprite_texture(gs, &s_background, 0, y, 0, 0, gs->Width, y + height,
                            s_background.Width, s_background.Height, z, GS_SETREG_RGBA(0x40, 0x40, 0x40, 0x80));
}
