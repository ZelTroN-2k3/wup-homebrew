// JM_IO.H

#ifndef _JM_IO_H_
#define _JM_IO_H_


typedef struct
{
    const char *fname;
    FILE       *fp;
} IO_FILE;


void    IO_OpenFile (IO_FILE *io, const char *filename, const char *mode);
size_t  IO_GetFileLength (FILE *file);
size_t  IO_Read (void *dest, size_t size, size_t count, IO_FILE *io);
size_t  IO_Write (const void *source, size_t size, size_t count, IO_FILE *io);
void    IO_WriteFile (const char *filename, const void *source, int32_t length);
int32_t IO_LoadFile (const char *filename, void **dest);
void    IO_CopyFile (IO_FILE *source, IO_FILE *dest, int32_t numbytes);
void    IO_CannotOpen (const char *filename);

#endif
