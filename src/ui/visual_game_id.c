#include "ui/visual_game_id.h"
#include "ui/ui_shared.h"
#include <dmaKit.h>
#include <gsKit.h>
#include <stdint.h>
#include <string.h>

// GameID code based on https://github.com/CosmicScale/Retro-GEM-PS2-Disc-Launcher

#define VGI_FLASH_FRAMES 3

static uint8_t calculateCRC(const uint8_t *data, int len) {
  uint8_t crc = 0x00;
  for (int i = 0; i < len; i++)
    crc += data[i];
  return (uint8_t)(0x100 - crc);
}

void uiDrawVisualGameID(GSGLOBAL *gs, const char *gameID, int z) {
  if (!gs || !gameID || !gameID[0])
    return;

  uint8_t data[64] = {0};
  int gidlen = (int)strnlen(gameID, 11);
  if (gidlen <= 0)
    return;

  int dpos = 0;
  data[dpos++] = 0xA5; // detect word
  data[dpos++] = 0x00; // address offset
  dpos++;
  data[dpos++] = (uint8_t)gidlen;

  memcpy(&data[dpos], gameID, (size_t)gidlen);
  dpos += gidlen;

  data[dpos++] = 0x00;
  data[dpos++] = 0xD5; // end word
  data[dpos++] = 0x00; // padding

  int data_len = dpos;
  data[2] = calculateCRC(&data[3], data_len - 3);

  int xstart = (gs->Width / 2) - (data_len * 8);
  int ystart = gs->Height - (((gs->Height / 8) * 2) + 20);
  int height = 2;

  for (int i = 0; i < data_len; i++) {
    for (int j = 7; j >= 0; j--) {
      int x = xstart + (i * 16 + ((7 - j) * 2));
      int x1 = x + 1;
      gsKit_prim_sprite(gs, (float)x, (float)ystart, (float)x1, (float)(ystart + height), z,
                        GS_SETREG_RGBA(0xFF, 0x00, 0xFF, 0x80));

      uint64_t color = ((data[i] >> j) & 1) ? GS_SETREG_RGBA(0x00, 0xFF, 0xFF, 0x80) : GS_SETREG_RGBA(0xFF, 0xFF, 0x00, 0x80);
      gsKit_prim_sprite(gs, (float)x1, (float)ystart, (float)(x1 + 1), (float)(ystart + height), z, color);
    }
  }
}

static void renderGameID(GSGLOBAL *gs, const char *gameID, int deinitGSGlobal) {
  int z = 1;
  for (int frame = 0; frame < VGI_FLASH_FRAMES; frame++) {
    gsKit_clear(gs, GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x80));
    uiDrawVisualGameID(gs, gameID, z);

    if (gsGlobal->Mode == GS_MODE_DTV_720P) {
      gsKit_hires_sync(gs);
      gsKit_hires_flip(gs);
    } else {
      gsKit_set_finish(gs);
      gsKit_queue_exec(gs);
      gsKit_finish();
      gsKit_sync_flip(gs);
    }
    gsKit_TexManager_nextFrame(gs);
  }
  if (deinitGSGlobal)
    gsKit_deinit_global(gs);
}

void uiFlashVisualGameID(const char *gameID) {
  if (!gameID || !gameID[0])
    return;

  if (gsGlobal) {
    int hires = (gsGlobal->Mode == GS_MODE_DTV_720P);
    renderGameID(gsGlobal, gameID, 0);
    return;
  }

  // Forwarder mode
  // Initialize gsKit with defaults and render the game ID
  dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
  if (dmaKit_chan_init(DMA_CHANNEL_GIF) != 0)
    return;

  GSGLOBAL *gs = gsKit_init_global();
  if (!gs)
    return;

  gs->DoubleBuffering = GS_SETTING_ON;
  gsKit_init_screen(gs);
  gsKit_display_buffer(gs);
  gsKit_mode_switch(gs, GS_ONESHOT);

  renderGameID(gs, gameID, 1);
}
