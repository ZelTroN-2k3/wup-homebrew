#pragma once
#ifndef WUP_VFS_IMPL
#include <stdio.h>
FILE  *wup_vfs_fopen(const char *path, const char *mode);
int    wup_vfs_fclose(FILE *f);
size_t wup_vfs_fread(void *ptr, size_t size, size_t nmemb, FILE *f);
int    wup_vfs_fgetc(FILE *f);
int    wup_vfs_fseek(FILE *f, long offset, int whence);
long   wup_vfs_ftell(FILE *f);

#define fopen  wup_vfs_fopen
#define fclose wup_vfs_fclose
#define fread  wup_vfs_fread
#define fgetc  wup_vfs_fgetc
#define fseek  wup_vfs_fseek
#define ftell  wup_vfs_ftell
#endif
