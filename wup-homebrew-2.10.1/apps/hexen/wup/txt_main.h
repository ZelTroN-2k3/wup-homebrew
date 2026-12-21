#pragma once
#define TXT_COLOR_BLACK 0
#define TXT_COLOR_BLUE 1
#define TXT_COLOR_GREEN 2
#define TXT_COLOR_CYAN 3
#define TXT_COLOR_RED 4
#define TXT_COLOR_MAGENTA 5
#define TXT_COLOR_BROWN 6
#define TXT_COLOR_GREY 7
#define TXT_COLOR_DARK_GREY 8
#define TXT_COLOR_BRIGHT_BLUE 9
#define TXT_COLOR_BRIGHT_GREEN 10
#define TXT_COLOR_BRIGHT_CYAN 11
#define TXT_COLOR_BRIGHT_RED 12
#define TXT_COLOR_BRIGHT_MAGENTA 13
#define TXT_COLOR_YELLOW 14
#define TXT_COLOR_BRIGHT_WHITE 15
static inline int  TXT_Init(void) { return 0; }
static inline void TXT_Shutdown(void) {}
static inline unsigned char *TXT_GetScreenData(void) { return 0; }
static inline void TXT_UpdateScreen(void) {}
static inline void TXT_SetWindowTitle(const char *t) { (void)t; }
static inline void TXT_SetColor(int c, int r, int g, int b) { (void)c; (void)r; (void)g; (void)b; }
static inline void TXT_Sleep(int ms) { (void)ms; }
static inline int  TXT_GetChar(void) { return -1; }
