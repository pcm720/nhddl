// Scaling from virtual resolution (640x480) to native display
// Based on implementation from Open PS2 Loader.
// Original code copyright:
// Copyright 2010, Volca

#include "ui/scale.h"
#include "dprintf.h"
#include "gsInit.h"
#include <fcntl.h>
#include <gsKit.h>
#include <kernel.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <syscallnr.h>
#include <unistd.h>

static int displayWidth;
static int displayHeight;
static int offsetX = 0;
static int offsetY = 0;
static float scaleX = 1.0f;
static float scaleY = 1.0f;
static float par = 1.0f;
static int interlacedFrame = 0;
static int displayAspect = ASPECT_4_3;
static int modeAspect = ASPECT_4_3; // Native aspect ratio
static int refreshRate = 60;

// Defines video mode parameters
struct ScaleVMode {
  int mode;
  int width;
  int height;
  int interlace;
  int field;
  int par1;
  int par2;
  int ratio;
  int refreshRate;
};

static const struct ScaleVMode scaleVModeTable[] = {
    {GS_MODE_NTSC, 640, 448, GS_INTERLACED, GS_FIELD, 14, 15, ASPECT_4_3, 60},
    {GS_MODE_PAL, 640, 512, GS_INTERLACED, GS_FIELD, 16, 15, ASPECT_4_3, 50},
    {GS_MODE_DTV_480P, 640, 448, GS_NONINTERLACED, GS_FRAME, 14, 15, ASPECT_4_3, 60},
    {GS_MODE_DTV_576P, 640, 512, GS_NONINTERLACED, GS_FRAME, 16, 15, ASPECT_4_3, 50},
    {GS_MODE_DTV_720P, 1280, 720, GS_NONINTERLACED, GS_FRAME, 1, 1, ASPECT_16_9, 60},
    {-1, 640, 448, 0, 0, 1, 1, ASPECT_4_3},
};

// Points to the original SetGsCrt syscall handler on consoles that do not support 576p natively
static void (*origSetGsCrt)(int16_t interlace, int16_t pal_ntsc, int16_t field) = NULL;

static void getPARForMode(int mode, int *outPar1, int *outPar2, int *outRatio) {
  int i;
  for (i = 0; scaleVModeTable[i].mode >= 0; i++) {
    if (scaleVModeTable[i].mode == mode) {
      *outPar1 = scaleVModeTable[i].par1;
      *outPar2 = scaleVModeTable[i].par2;
      *outRatio = scaleVModeTable[i].ratio;
      return;
    }
  }
  *outPar1 = 1;
  *outPar2 = 1;
  *outRatio = ASPECT_4_3;
}

void scaleSetDisplayAspect(int ratio) { displayAspect = ratio ? ASPECT_16_9 : ASPECT_4_3; }
int scaleGetDisplayAspect(void) { return displayAspect; }

void scaleApplyVMode(GSGLOBAL *gs, VModeType v) {
  if (!gs)
    return;
  if (v != VMode_NONE) {
    int i;
    for (i = 0; scaleVModeTable[i].mode >= 0; i++) {
      if (scaleVModeTable[i].mode == (int)v) {
        gs->Mode = scaleVModeTable[i].mode;
        gs->Width = scaleVModeTable[i].width;
        gs->Height = scaleVModeTable[i].height;
        gs->Interlace = scaleVModeTable[i].interlace;
        gs->Field = scaleVModeTable[i].field;
        refreshRate = scaleVModeTable[i].refreshRate;
        scaleUpdate(gs);
        return;
      }
    }
  }

  // VMode_NONE or unknown: ROM/system default.
  gs->Mode = gsKit_check_rom();
  gs->Width = 640;
  gs->Height = (gs->Mode == GS_MODE_PAL) ? 512 : 448;
  gs->Interlace = GS_INTERLACED;
  gs->Field = GS_FIELD;
  refreshRate = (gs->Mode == GS_MODE_PAL) ? 50 : 60;
  scaleUpdate(gs);
}

// ROMs < 2.10 lack SetGsCrt mode 0x53 (576p).
static int checkROMVER(void) {
  static int cached = -1;
  if (cached >= 0)
    return cached;

  cached = 0;
  char romver[16];
  int fd = open("rom0:ROMVER", O_RDONLY);
  if (fd < 0)
    return cached;
  int n = read(fd, romver, sizeof(romver) - 1);
  close(fd);
  if (n < 4)
    return cached;
  romver[4] = '\0';
  if (strtoul(romver, NULL, 10) < 210)
    cached = 1;
  return cached;
}

// Workaround for earlier consoles that do not support 576p natively
// Based on Neutrino GSM
void fixedSetGsCrt(int16_t interlace, int16_t pal_ntsc, int16_t field) {
  // Configure DVE/CRTC for 480p, then override SYNCH for 576p timings.
  origSetGsCrt(GS_NONINTERLACED, GS_MODE_DTV_480P, GS_FRAME);
  *GS_SYNCH1 = 0x000402E02003C827ULL;
  *GS_SYNCH2 = 0x000000000019CA67ULL;
  *GS_SYNCV = 0x00A9000002700005ULL;
}

void scaleFix576pMode(GSGLOBAL *gs) {
  if (origSetGsCrt || !gs || gs->Mode != GS_MODE_DTV_576P)
    return;
  if (!checkROMVER())
    return;

  DPRINTF("ui/scale: replacing SetGsCrt\n");
  origSetGsCrt = GetSyscallHandler(__NR_SetGsCrt);
  SetSyscall(__NR_SetGsCrt, (void *)fixedSetGsCrt);
}

void scaleRestore576pMode() {
  if (!origSetGsCrt)
    return;

  DPRINTF("ui/scale: restoring SetGsCrt\n");
  SetSyscall(__NR_SetGsCrt, origSetGsCrt);
  origSetGsCrt = NULL;
}

void scaleUpdate(GSGLOBAL *gs) {
  if (!gs) {
    displayWidth = SCALE_VIRTUAL_W;
    displayHeight = SCALE_VIRTUAL_H;
    scaleX = 1.0f;
    scaleY = 1.0f;
    par = 1.0f;
    return;
  }

  displayWidth = gs->Width;
  displayHeight = gs->Height;

  interlacedFrame = 0;
  if ((gs->Interlace == GS_INTERLACED) && (gs->Field == GS_FRAME)) {
    displayHeight /= 2;
    interlacedFrame = 1;
  }

  int par1, par2, modeRatio;
  getPARForMode(gs->Mode, &par1, &par2, &modeRatio);
  modeAspect = modeRatio;
  par = (float)par2 / (float)par1;

  // Anamorphic 16:9 on 4:3 mode
  if ((displayAspect == ASPECT_16_9) && (modeRatio == ASPECT_4_3))
    par *= 0.75f;

  if ((gs->Interlace == GS_INTERLACED) && (gs->Field == GS_FRAME))
    par *= 2.0f;

  // Scale from virtual 640x480 to display size only (no PAR in coords; PAR used for font glyph aspect).
  scaleX = (float)displayWidth / (float)SCALE_VIRTUAL_W;
  scaleY = (float)displayHeight / (float)SCALE_VIRTUAL_H;

  offsetX = 0;
  offsetY = 0;
}

int scaleGetInterlacedFrame(void) { return interlacedFrame; }

float scaleGetScaleX(void) { return scaleX; }
float scaleGetScaleY(void) { return scaleY; }
// Like OPL rmSetupQuad with SCALING_RATIO: in 16:9 apply 3/4 to width so aspect is preserved.
// Use 16:9 ratio when either config says widescreen or the mode is natively 16:9 (e.g. 720p).
float scaleGetScaleXForRatio(void) {
  int useWide = (displayAspect == ASPECT_16_9) || (modeAspect == ASPECT_16_9);
  return useWide ? (scaleX * 0.75f) : scaleX;
}
float scaleGetPAR(void) { return par; }

int scaleScaleX(int x) { return (x * displayWidth) / SCALE_VIRTUAL_W; }

int scaleScaleY(int y) { return (y * displayHeight) / SCALE_VIRTUAL_H; }

int scaleUnscaleX(int x) { return (x * SCALE_VIRTUAL_W) / displayWidth; }

int scaleUnscaleY(int y) { return (y * SCALE_VIRTUAL_H) / displayHeight; }

int scaleGetOffsetX(void) { return offsetX; }
int scaleGetOffsetY(void) { return offsetY; }

int scaleGetRefreshRateHz(void) { return refreshRate; }
