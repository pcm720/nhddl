#ifndef _UI_PNG_H_
#define _UI_PNG_H_

#include <gsKit.h>
#include <stddef.h>
#include <stdint.h>

// Loads an 8-bit indexed PNG from file into GSTEXTURE without binding the texture to GS.
// The image must match the expected width and height.
int loadPNGFromFile(GSTEXTURE *texture, const char *path, uint32_t expected_width, uint32_t expected_height);

// Loads PNG from memory into GSTEXTURE without binding the texture to GS. gs may be NULL.
// Supports 8-bit palettized (icons) and 32-bit RGBA (e.g. splash logo).
int loadPNGFromMemory(GSGLOBAL *gs, GSTEXTURE *texture, void *buf, size_t size);

#endif
