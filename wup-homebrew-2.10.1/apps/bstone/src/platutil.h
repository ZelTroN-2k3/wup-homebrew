// PLATUTIL.H

#ifndef _PLATUTIL_H_
#define _PLATUTIL_H_


int  GetMaxPathLen (void);
void InitConfigPath (void);

#ifdef _WIN32

#define DIR_SEPARATOR    '\\'

#define Truncate(f,s)  _chsize_s((f),(s))

#else

#define DIR_SEPARATOR    '/'

#define Truncate(f,s)  ftruncate((f),(s))

#define itoa(v,s,r)    ltoa ((int)(v),(s),(r))

char *ltoa (intmax_t value, char *string, int radix);

#endif

#endif
