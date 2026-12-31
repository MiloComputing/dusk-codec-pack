// Dusk Player's Save Image: a picture to BMP, PNG or JPEG.
#pragma once
#include <windows.h>

enum { IMG_BMP, IMG_PNG, IMG_JPG };

// rgb: top-down rows of w*3 bytes, R G B. quality 1..100 (JPEG only).
BOOL save_image(const char *path, const BYTE *rgb, int w, int h, int type, int quality);
