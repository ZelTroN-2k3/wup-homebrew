#pragma once
#include "SDL.h"
typedef struct { int unused; } SDL_SysWMinfo;
#define SDL_VERSION(x) ((void)(x))
static inline int SDL_GetWMInfo(SDL_SysWMinfo *info) { (void)info; return -1; }
