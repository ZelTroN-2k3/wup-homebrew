#pragma once
#define GLOB_FLAG_NOCASE 1
#define GLOB_FLAG_SORTED 2
typedef struct glob_s glob_t;
static inline glob_t *I_StartGlob(const char *dir, const char *glob, int flags) { (void)dir; (void)glob; (void)flags; return 0; }
static inline glob_t *I_StartMultiGlob(const char *dir, int flags, const char *glob, ...) { (void)dir; (void)flags; (void)glob; return 0; }
static inline void I_EndGlob(glob_t *g) { (void)g; }
static inline const char *I_NextGlob(glob_t *g) { (void)g; return 0; }
