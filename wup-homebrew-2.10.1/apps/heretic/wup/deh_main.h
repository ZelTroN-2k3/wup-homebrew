#pragma once
#include "deh_str.h"
#include "sha1.h"
#define deh_apply_cheats 0
static inline void DEH_ParseCommandLine(void) {}
static inline void DEH_Init(void) {}
static inline int  DEH_LoadFile(const char *filename) { (void)filename; return 0; }
static inline int  DEH_LoadLump(int lumpnum, int allow_long, int allow_error) { (void)lumpnum; (void)allow_long; (void)allow_error; return 0; }
static inline int  DEH_LoadLumpByName(const char *name, int allow_long, int allow_error) { (void)name; (void)allow_long; (void)allow_error; return 0; }
static inline void DEH_Checksum(sha1_digest_t digest) { (void)digest; }
static inline void DEH_AutoLoadPatches(const char *path) { (void)path; }
