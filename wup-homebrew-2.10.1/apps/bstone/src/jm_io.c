// JM_IO.C

#include "3d_def.h"


/*
======================
=
= IO_OpenFile
=
======================
*/

void IO_OpenFile (IO_FILE *io, const char *filename, const char *mode)
{
    io->fname = filename;

    io->fp = fopen(filename,mode);

    if (!io->fp)
        IO_CannotOpen (filename);
}


/*
======================
=
= IO_GetFileLength
=
======================
*/

size_t IO_GetFileLength (FILE *file)
{
    size_t length;

    fseek (file,0,SEEK_END);
    length = ftell(file);
    fseek (file,0,SEEK_SET);

    return length;
}


/*
===================
=
= IO_Read
=
===================
*/

size_t IO_Read (void *dest, size_t size, size_t count, IO_FILE *io)
{
    size_t read;

    read = fread(dest,size,count,io->fp);

    if (read != count)
        Quit ("Error reading file %s: %s",io->fname,strerror(errno));

    return read;
}


/*
===================
=
= IO_Write
=
===================
*/

size_t IO_Write (const void *source, size_t size, size_t count, IO_FILE *io)
{
    size_t written;

    written = fwrite(source,size,count,io->fp);

    if (written != count)
        Quit ("Error writing file %s: %s",io->fname,strerror(errno));

    return written;
}


/*
===================
=
= IO_WriteFile
=
===================
*/

void IO_WriteFile (const char *filename, const void *source, int32_t length)
{
    IO_FILE io;

    IO_OpenFile (&io,filename,"wb");

    IO_Write (source,length,1,&io);

    fclose (io.fp);
}


/*
===================
=
= IO_LoadFile
=
= Don't forget to free *dest!
=
===================
*/

int32_t IO_LoadFile (const char *filename, void **dest)
{
    IO_FILE    io;
    const char *id = "JAMP";
    char       buffer[5] = {0,0,0,0,0};
    int32_t    size;

    IO_OpenFile (&io,filename,"rb");

    fread (buffer,4,1,io.fp);

    if (!strcmp(buffer,id))
        Quit ("JAMPAK compression not supported!");
    else
    {
        size = IO_GetFileLength(io.fp);
        *dest = SafeMalloc(size);

        IO_Read (*dest,size,1,&io);
    }

    fclose (io.fp);

    return size;
}


/*
===================
=
= IO_CopyFile
=
===================
*/

void IO_CopyFile (IO_FILE *source, IO_FILE *dest, int32_t numbytes)
{
    void   *src;
    size_t fsize;

    if (numbytes == -1)
        fsize = IO_GetFileLength(source->fp);
    else
        fsize = numbytes;

    src = SafeMalloc(fsize);

    IO_Read (src,fsize,1,source);
    IO_Write (src,fsize,1,dest);

    SafeFree (src);
}


/*
======================
=
= IO_CannotOpen
=
======================
*/

void IO_CannotOpen (const char *string)
{
    Terminate (NULL,"Can't open %s: %s",string,strerror(errno));
}
