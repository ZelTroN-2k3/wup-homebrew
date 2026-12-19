#pragma once
#include "txt_main.h"
static inline void TXT_BGColor(int c, int b) { (void)c; (void)b; }
static inline void TXT_FGColor(int c) { (void)c; }
static inline void TXT_GotoXY(int x, int y) { (void)x; (void)y; }
static inline void TXT_Puts(const char *s) { (void)s; }
static inline void TXT_PutChar(int c) { (void)c; }
static inline void TXT_ClearScreen(void) {}
