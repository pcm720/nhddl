#include "ui/png.h"
#include "dprintf.h"
#include <gsKit.h>
#include <gsToolkit.h>
#include <malloc.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int readIndexedPNG(png_structp png, png_infop info, GSTEXTURE *texture) {
  png_colorp palette;
  int colors;
  if (!png_get_PLTE(png, info, &palette, &colors))
    return -1;
  png_bytep alpha = NULL;
  int alphaCount = 0;
  png_get_tRNS(png, info, &alpha, &alphaCount, NULL);

  texture->PSM = GS_PSM_T8;
  texture->ClutPSM = GS_PSM_CT32;
  texture->ClutStorageMode = GS_CLUT_STORAGE_CSM1;
  unsigned int clutSize = gsKit_texture_size(16, 16, GS_PSM_CT32);
  texture->Clut = memalign(128, clutSize);
  if (!texture->Clut)
    return -1;
  memset(texture->Clut, 0, clutSize);
  for (int i = 0; i < colors; i++) {
    // GS swaps index bits 3 and 4 when reading a CSM1 256-color palette.
    unsigned int slot = (i & ~0x18u) | ((i & 8) << 1) | ((i & 16) >> 1);
    unsigned int opacity = i < alphaCount ? alpha[i] * 128 / 255 : 0x80;
    texture->Clut[slot] = GS_SETREG_RGBA(palette[i].red, palette[i].green, palette[i].blue, opacity);
  }

  png_set_interlace_handling(png);
  png_read_update_info(png, info);
  size_t size = gsKit_texture_size(texture->Width, texture->Height, texture->PSM);
  texture->Mem = memalign(128, size);
  if (!texture->Mem)
    return -1;
  memset(texture->Mem, 0, size);

  size_t stride = png_get_rowbytes(png, info);
  png_bytep rows[texture->Height];
  for (unsigned int y = 0; y < texture->Height; y++)
    rows[y] = (png_bytep)texture->Mem + y * stride;
  png_read_image(png, rows);
  return 0;
}

// Loads PNG pixels into EE memory.
static int loadPNG(GSTEXTURE *texture, FILE *file, uint32_t expected_width, uint32_t expected_height, int indexedOnly) {
  if (!file || !texture)
    return -1;

  png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  if (!png_ptr)
    return -1;

  png_infop info_ptr = png_create_info_struct(png_ptr);
  if (!info_ptr) {
    png_destroy_read_struct(&png_ptr, NULL, NULL);
    return -1;
  }
  if (setjmp(png_jmpbuf(png_ptr))) {
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return -1;
  }

  png_init_io(png_ptr, file);
  png_set_sig_bytes(png_ptr, 0);
  png_read_info(png_ptr, info_ptr);

  png_uint_32 width, height;
  int bit_depth, color_type, interlace_type;
  png_get_IHDR(png_ptr, info_ptr, &width, &height, &bit_depth, &color_type, &interlace_type, NULL, NULL);

  if (indexedOnly && (color_type != PNG_COLOR_TYPE_PALETTE || bit_depth != 8)) {
    DPRINTF("ui/png: expected an 8-bit indexed PNG\n");
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return -1;
  }

  if (indexedOnly && (width != expected_width || height != expected_height)) {
    DPRINTF("ui/png: expected %ux%u, got %ux%u\n", (unsigned int)expected_width, (unsigned int)expected_height,
            (unsigned int)width, (unsigned int)height);
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return -1;
  }

  texture->Width = width;
  texture->Height = height;
  texture->VramClut = 0;
  texture->Clut = NULL;
  texture->PSM = GS_PSM_CT32;
  if (indexedOnly) {
    int result = readIndexedPNG(png_ptr, info_ptr, texture);
    if (result == 0)
      png_read_end(png_ptr, NULL);
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return result;
  }
  struct pixel {
    uint8_t r, g, b, a;
  };
  struct pixel *pixels = NULL;
  png_bytep *row_pointers = NULL;
  int row_bytes = 0;

  switch (color_type) {
  case PNG_COLOR_TYPE_RGB:
  case PNG_COLOR_TYPE_RGB_ALPHA:
    // 32-bit RGBA path
    if (bit_depth == 16)
      png_set_strip_16(png_ptr);
    if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS))
      png_set_tRNS_to_alpha(png_ptr);
    else if (color_type == PNG_COLOR_TYPE_RGB)
      png_set_filler(png_ptr, 0xff, PNG_FILLER_AFTER);
    png_read_update_info(png_ptr, info_ptr);

    texture->Mem = memalign(128, gsKit_texture_size(width, height, texture->PSM));
    if (!texture->Mem) {
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }

    row_bytes = png_get_rowbytes(png_ptr, info_ptr);
    png_bytep *row_pointers = calloc(height, sizeof(png_bytep));
    if (!row_pointers) {
      free(texture->Mem);
      texture->Mem = NULL;
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }
    for (png_uint_32 row = 0; row < height; row++)
      row_pointers[row] = malloc(row_bytes);
    png_read_image(png_ptr, row_pointers);

    pixels = (struct pixel *)texture->Mem;
    int k = 0;
    for (png_uint_32 i = 0; i < height; i++) {
      for (png_uint_32 j = 0; j < width; j++) {
        pixels[k].r = row_pointers[i][4 * j];
        pixels[k].g = row_pointers[i][4 * j + 1];
        pixels[k].b = row_pointers[i][4 * j + 2];
        pixels[k].a = (uint8_t)((int)row_pointers[i][4 * j + 3] * 128 / 255);
        k++;
      }
    }

    for (png_uint_32 row = 0; row < height; row++)
      free(row_pointers[row]);
    free(row_pointers);
    break;
  case PNG_COLOR_TYPE_PALETTE:
    // 8-bit palettized path
    if (bit_depth != 8) {
      DPRINTF("ui/png: only 8-bit palettized are supported\n");
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }

    png_colorp palette = NULL;
    int num_palette = 0;
    png_bytep trans = NULL;
    int num_trans = 0;
    if (!png_get_PLTE(png_ptr, info_ptr, &palette, &num_palette) || num_palette <= 0) {
      DPRINTF("ui/png: missing or empty PLTE\n");
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }
    png_get_tRNS(png_ptr, info_ptr, &trans, &num_trans, NULL);

    texture->Mem = memalign(128, gsKit_texture_size(width, height, texture->PSM));
    if (!texture->Mem) {
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }

    row_bytes = png_get_rowbytes(png_ptr, info_ptr);
    row_pointers = calloc(height, sizeof(png_bytep));
    if (!row_pointers) {
      free(texture->Mem);
      texture->Mem = NULL;
      png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
      return -1;
    }
    for (png_uint_32 row = 0; row < height; row++)
      row_pointers[row] = malloc(row_bytes);
    png_read_image(png_ptr, row_pointers);

    pixels = (struct pixel *)texture->Mem;
    for (png_uint_32 i = 0; i < height; i++) {
      png_bytep row = row_pointers[i];
      for (png_uint_32 j = 0; j < width; j++) {
        int idx = row[j];
        pixels->r = idx < num_palette ? palette[idx].red : 0;
        pixels->g = idx < num_palette ? palette[idx].green : 0;
        pixels->b = idx < num_palette ? palette[idx].blue : 0;
        if (idx < num_trans)
          pixels->a = (uint8_t)((int)trans[idx] * 128 / 255);
        else
          pixels->a = 0x80;
        pixels++;
      }
    }

    for (png_uint_32 row = 0; row < height; row++)
      free(row_pointers[row]);
    free(row_pointers);
    break;
  default:
    DPRINTF("ui/png: only 8-bit palettized, RGB, or RGBA PNGs are supported\n");
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    return -1;
  }

  png_read_end(png_ptr, NULL);
  png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
  return 0;
}

int loadPNGFromFile(GSTEXTURE *texture, const char *path, uint32_t expected_width, uint32_t expected_height) {
  FILE *file = fopen(path, "rb");
  if (!file) {
    DPRINTF("ui/png: failed to open %s\n", path);
    return -1;
  }
  int res = loadPNG(texture, file, expected_width, expected_height, 1);
  fclose(file);
  if (res)
    DPRINTF("ui/png: failed to load %s: %d\n", path, res);
  return res;
}

// Loads PNG from memory into GSTEXTURE (no GS bind).
// Supports 8-bit palettized (icons) and 32-bit RGBA (e.g. splash logo)
int loadPNGFromMemory(GSGLOBAL *gs, GSTEXTURE *texture, void *buf, size_t size) {
  FILE *file = fmemopen(buf, size, "rb");
  if (!file) {
    DPRINTF("ui/png: failed to fmemopen file at %p (size %d)\n", buf, size);
    return -1;
  }
  int res = loadPNG(texture, file, 0, 0, 0);
  fclose(file);
  if (res)
    DPRINTF("ui/png: failed to load file at %p (size %d): %d\n", buf, size, res);
  return res;
}
