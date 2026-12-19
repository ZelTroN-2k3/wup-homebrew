/* Minimal SDL2_image shim header for SDLPoP on Wii U GamePad (loads pre-packed PIMG format). */
#pragma once
#include "SDL.h"

SDL_Surface *IMG_Load(const char *file);
SDL_Surface *IMG_Load_RW(SDL_RWops *src, int freesrc);
int          IMG_SavePNG(SDL_Surface *surface, const char *file);
const char  *IMG_GetError(void);
