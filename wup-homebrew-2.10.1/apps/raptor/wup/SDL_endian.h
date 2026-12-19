#ifndef WUP_RAPTOR_SDL_ENDIAN_H
#define WUP_RAPTOR_SDL_ENDIAN_H

#include "SDL.h"

#define SDL_Swap16(x)   ((Uint16)(((Uint16)(x) << 8) | ((Uint16)(x) >> 8)))
#define SDL_Swap32(x)   ((Uint32)((((Uint32)(x) & 0x000000FFu) << 24) | \
                                  (((Uint32)(x) & 0x0000FF00u) << 8)  | \
                                  (((Uint32)(x) & 0x00FF0000u) >> 8)  | \
                                  (((Uint32)(x) & 0xFF000000u) >> 24)))

#define SDL_SwapLE16(x) ((Uint16)(x))
#define SDL_SwapLE32(x) ((Uint32)(x))
#define SDL_SwapBE16(x) SDL_Swap16(x)
#define SDL_SwapBE32(x) SDL_Swap32(x)

#endif
