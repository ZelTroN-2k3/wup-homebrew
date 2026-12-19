#ifndef WUP_VFS_H
#define WUP_VFS_H

#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

int     wup_vfs_init(const char *pak_path);
void    wup_vfs_shutdown(void);

FILE   *wup_fopen(const char *path, const char *mode);
size_t  wup_fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t  wup_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int     wup_fseek(FILE *stream, long offset, int whence);
long    wup_ftell(FILE *stream);
int     wup_fclose(FILE *stream);
int     wup_fgetc(FILE *stream);
char   *wup_fgets(char *s, int size, FILE *stream);
int     wup_feof(FILE *stream);
int     wup_access(const char *path, int mode);
int     wup_stat(const char *path, struct stat *st);
int     wup_remove(const char *path);

void    wup_raptor_rumble(int ms);
int     wup_raptor_is_muted(void);
void    wup_raptor_quit(int code);
void    wup_raptor_show_error(const char *title, const char *line1, const char *line2);

#ifndef WUP_VFS_NO_MACROS
#define fopen(p, m)         wup_fopen((p), (m))
#define fread(b, s, n, f)   wup_fread((b), (s), (n), (f))
#define fwrite(b, s, n, f)  wup_fwrite((b), (s), (n), (f))
#define fseek(f, o, w)      wup_fseek((f), (o), (w))
#define ftell(f)            wup_ftell((f))
#define fclose(f)           wup_fclose((f))
#define fgetc(f)            wup_fgetc((f))
#define fgets(s, n, f)      wup_fgets((s), (n), (f))
#undef feof
#define feof(f)             wup_feof((f))
#define access(p, m)        wup_access((p), (m))
#define stat(p, s)          wup_stat((p), (s))
#define remove(p)           wup_remove((p))
#endif

#ifdef __cplusplus
}
#endif

#endif
