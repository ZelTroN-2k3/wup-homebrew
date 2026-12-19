/* video.c (Wii U GamePad native 8-bit wup_screen8 edition for OpenTyrian). */
#include "video.h"
#include "keyboard.h"
#include "logging.h"
#include "video_scale.h"
#include "wup_tyrian.h"

#include <stdlib.h>
#include <string.h>

const char *const scaling_mode_names[ScalingMode_MAX] = {
    "Center",
    "Integer",
    "Fit 8:5",
    "Fit 4:3",
};

int fullscreen_display = 0;
ScalingMode scaling_mode = SCALE_ASPECT_4_3;

SDL_Surface *VGAScreen = NULL, *VGAScreenSeg = NULL;
SDL_Surface *VGAScreen2 = NULL;
SDL_Surface *game_screen = NULL;

SDL_Window *main_window = NULL;
SDL_PixelFormat *main_window_tex_format = NULL;

void init_video(void) {
    wup_tyrian_init_screen8();
    main_window_tex_format = SDL_AllocFormat(SDL_PIXELFORMAT_RGB888);
    VGAScreen = VGAScreenSeg = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
    VGAScreen2 = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
    game_screen = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
    JE_clr256(VGAScreen);
    JE_showVGA();
}

void deinit_video(void) {
    SDL_FreeSurface(VGAScreenSeg); VGAScreen = VGAScreenSeg = NULL;
    SDL_FreeSurface(VGAScreen2);   VGAScreen2 = NULL;
    SDL_FreeSurface(game_screen);  game_screen = NULL;
}

void reinit_fullscreen(int new_display) { (void)new_display; }
void video_on_win_resize(void) {}
void toggle_fullscreen(void) { wup_tyrian_cycle_aspect(); }
bool init_scaler(unsigned int new_scaler) { (void)new_scaler; return true; }

bool set_scaling_mode_by_name(const char *name) {
    for (int i = 0; i < ScalingMode_MAX; ++i) {
        if (strcmp(name, scaling_mode_names[i]) == 0) {
            scaling_mode = (ScalingMode)i;
            return true;
        }
    }
    return false;
}

void JE_clr256(SDL_Surface *screen) {
    if (screen && screen->pixels)
        memset(screen->pixels, 0, (size_t)screen->pitch * (size_t)screen->h);
}

void scale_and_render_screen(SDL_Surface *src_surface) {
    if (src_surface && src_surface->pixels)
        wup_tyrian_blit8((const uint8_t *)src_surface->pixels, src_surface->pitch, src_surface->w, src_surface->h);
}

void present_screen(void) {}

void JE_showVGA(void) {
    scale_and_render_screen(VGAScreen);
}

void mapScreenPointToWindow(Sint32 *const inout_x, Sint32 *const inout_y) {
    int dx, dy, dw, dh;
    wup_tyrian_get_dst_rect(&dx, &dy, &dw, &dh);
    *inout_x = (2 * *inout_x + 1) * dw / (2 * vga_width) + dx;
    *inout_y = (2 * *inout_y + 1) * dh / (2 * vga_height) + dy;
}

void mapWindowPointToScreen(Sint32 *const inout_x, Sint32 *const inout_y) {
    int dx, dy, dw, dh;
    wup_tyrian_get_dst_rect(&dx, &dy, &dw, &dh);
    Sint32 sx = (2 * (*inout_x - dx) + 1) * vga_width / (2 * dw);
    Sint32 sy = (2 * (*inout_y - dy) + 1) * vga_height / (2 * dh);
    if (sx < 0) sx = 0; else if (sx >= vga_width) sx = vga_width - 1;
    if (sy < 0) sy = 0; else if (sy >= vga_height) sy = vga_height - 1;
    *inout_x = sx;
    *inout_y = sy;
}

void scaleWindowDistanceToScreen(Sint32 *const inout_x, Sint32 *const inout_y) {
    int dx, dy, dw, dh;
    wup_tyrian_get_dst_rect(&dx, &dy, &dw, &dh);
    *inout_x = (*inout_x * vga_width) / dw;
    *inout_y = (*inout_y * vga_height) / dh;
}
