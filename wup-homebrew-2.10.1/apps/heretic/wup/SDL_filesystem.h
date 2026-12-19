#pragma once
#include "SDL_stdinc.h"
static inline char *SDL_GetPrefPath(const char *org, const char *app) {
    (void)org; (void)app;
    return strdup("/save/heretic/");
}
static inline char *SDL_GetBasePath(void) {
    return strdup("/apps/heretic/");
}
