#ifndef WUP_VFS_H
#define WUP_VFS_H

#include <stdio.h>
#include <stdint.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize BPAK archive (/apps/bstone/bs1data.pak). Returns 0 on success. */
int wup_vfs_init(const char *pak_path);
void wup_vfs_shutdown(void);

/* Direct fast read from VSWAP.BS1 inside BPAK (no FILE allocation needed). */
size_t wup_vfs_vswap_size(void);
size_t wup_vfs_read_vswap(uint32_t offset, void *dst, size_t len);

/* Standard stdio/stat/remove wrappers transparently serving BPAK + LittleFS */
FILE   *wup_fopen(const char *path, const char *mode);
size_t  wup_fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t  wup_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int     wup_fseek(FILE *stream, long offset, int whence);
long    wup_ftell(FILE *stream);
int     wup_fclose(FILE *stream);
int     wup_fgetc(FILE *stream);
int     wup_feof(FILE *stream);
int     wup_stat(const char *path, struct stat *st);
int     wup_remove(const char *path);

/* Audio / System helpers exported by wup_bstone.c */
void wup_bstone_rumble(int ms);
int  wup_bstone_is_muted(void);
void wup_bstone_quit(int code);
void wup_bstone_show_error(const char *title, const char *line1, const char *line2);

#ifndef WUP_VFS_NO_MACROS
static inline char *wup_basename(char *p) {
    if (!p) return (char *)"";
    char *s = p;
    for (char *q = p; *q; q++) if (*q == '/' || *q == '\\') s = q + 1;
    return s;
}
#define basename(p)         wup_basename((p))
#define fopen(p, m)         wup_fopen((p), (m))
#define fread(b, s, n, f)   wup_fread((b), (s), (n), (f))
#define fwrite(b, s, n, f)  wup_fwrite((b), (s), (n), (f))
#define fseek(f, o, w)      wup_fseek((f), (o), (w))
#define ftell(f)            wup_ftell((f))
#define fclose(f)           wup_fclose((f))
#define fgetc(f)            wup_fgetc((f))
#undef feof
#define feof(f)             wup_feof((f))
#define stat(p, s)          wup_stat((p), (s))
#define remove(p)           wup_remove((p))
#endif

#ifdef __cplusplus
}
#endif

#endif
