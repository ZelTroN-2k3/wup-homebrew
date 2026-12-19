#pragma once
#include <stdlib.h>

#ifdef __WUP__
#include <stdarg.h>
#include <stdio.h>
#include "wup_vfs.h"
#ifndef PATH_MAX
#define PATH_MAX 256
#endif

static inline void EXIT_Error(const char *fmt, ...)
{
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt ? fmt : "Erreur fatale", ap);
    va_end(ap);
    wup_raptor_show_error("RAPTOR - ERREUR", buf, NULL);
    wup_raptor_quit(1);
}

static inline void EXIT_Clean(void)
{
    wup_raptor_quit(0);
}
#else
static inline void EXIT_Error(const char *a1, ...)
{
     exit(0);
}

static inline void EXIT_Clean(void)
{
    exit(0);
}
#endif

static inline void EXIT_Install(void (*a1)(int a1))
{

}
