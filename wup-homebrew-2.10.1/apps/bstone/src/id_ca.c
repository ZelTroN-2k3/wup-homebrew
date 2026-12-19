// ID_CA.C
// Id Software Caching Manager
//
// This has been customized for BLAKE STONE
//

#include "3d_def.h"

mapfiletype *tinf;

word        *mapsegs[MAPPLANES];
maptype     *mapheaderseg[NUMMAPS];
byte        *audiosegs[NUMSNDCHUNKS];
byte        *grsegs[NUMCHUNKS];

const char  *gheadname = "vgahead"EXT;
const char  *gfilename = "vgagraph"EXT;
const char  *gdictname = "vgadict"EXT;
const char  *mheadname = "maphead"EXT;
#ifdef CARMACIZED
const char  *mfilename = "gamemaps"EXT;
#else
const char  *mfilename = "maptemp"EXT;
#endif
const char  *aheadname = "audiohed"EXT;
const char  *afilename = "audiot"EXT;

int32_t     chunkcomplen,chunkexplen;

#ifdef __WUP__
static int32_t  *wup_grstarts = NULL;
static huffnode *wup_grhuffman = NULL;
static int32_t  *wup_audiostarts = NULL;
static int       wup_bigpic_chunk = -1;
static byte     *wup_bigpic_buf = NULL;
static byte     *wup_music_buf = NULL;
static int       wup_music_cap = 0;

void CA_DePlaneGrChunk (int chunk);

void CA_EnsureGrPic (int chunk)
{
    if (chunk < 0 || chunk >= NUMCHUNKS || grsegs[chunk])
        return;
    if (!wup_grstarts || !wup_grhuffman)
        return;
    int32_t pos = wup_grstarts[chunk];
    if (pos < 0) return;
    int next = chunk + 1;
    while (next < NUMCHUNKS && wup_grstarts[next] == -1) next++;
    int32_t compressed = wup_grstarts[next] - pos;
    if (compressed <= 4) return;

    IO_FILE io;
    IO_OpenFile (&io, gfilename, "rb");
    fseek (io.fp, pos, SEEK_SET);
    byte *source = SafeMalloc((size_t)compressed);
    IO_Read (source, (size_t)compressed, 1, &io);
    fclose (io.fp);

    int32_t expanded = ReadLong(source);
    if (wup_bigpic_chunk >= 0 && wup_bigpic_chunk < NUMCHUNKS)
        grsegs[wup_bigpic_chunk] = NULL;
    if (!wup_bigpic_buf)
        wup_bigpic_buf = SafeMalloc(65536);
    if (expanded > 65536) expanded = 65536;
    CA_HuffExpand (source + 4, wup_bigpic_buf, expanded, wup_grhuffman);
    SafeFree (source);

    grsegs[chunk] = wup_bigpic_buf;
    wup_bigpic_chunk = chunk;
    if (chunk >= STARTPICS && chunk < STARTEXTERNS)
        CA_DePlaneGrChunk (chunk);
}

byte *CA_LoadMusicChunk (int achunk, int *out_len)
{
    if (out_len) *out_len = 0;
    if (!wup_audiostarts || achunk < STARTMUSIC || achunk >= NUMSNDCHUNKS)
        return NULL;
    int32_t pos  = wup_audiostarts[achunk];
    int32_t size = wup_audiostarts[achunk + 1] - pos;
    if (size <= 4) return NULL;

    IO_FILE io;
    IO_OpenFile (&io, afilename, "rb");
    fseek (io.fp, pos, SEEK_SET);
    uint16_t hdrlen = 0;
    IO_Read (&hdrlen, sizeof(hdrlen), 1, &io);
    int32_t data_len;
    if (hdrlen) {
        data_len = hdrlen;
        if (data_len > size - 2) data_len = size - 2;
    } else {
        fseek (io.fp, pos, SEEK_SET);
        data_len = size;
    }
    if (data_len > wup_music_cap) {
        wup_music_buf = SafeRealloc(wup_music_buf, (size_t)data_len);
        wup_music_cap = data_len;
    }
    IO_Read (wup_music_buf, (size_t)data_len, 1, &io);
    fclose (io.fp);
    if (out_len) *out_len = (int)data_len;
    return wup_music_buf;
}
#endif


/*
============================================================================

                COMPRESSION routines, see JHUFF.C for more

============================================================================
*/


/*
======================
=
= CA_HuffExpand
=
= Length is the length of the EXPANDED data
=
======================
*/

void CA_HuffExpand (byte *source, byte *dest, int32_t length, huffnode *hufftable)
{
    unsigned mask,nodevalue;
    huffnode *headptr,*nodeon;
    byte     *end;

    if (!length || !dest)
        Quit ("Length or dest is NULL!");

    headptr = &hufftable[254];    // head node is always node 254

    end = &dest[length];
    mask = 1;
    nodeon = headptr;

    while (dest < end)
    {
        if (*source & mask)
            nodevalue = nodeon->bit1;
        else
            nodevalue = nodeon->bit0;

        if (mask == 128)
        {
            mask = 1;
            source++;
        }
        else
            mask <<= 1;

        if (nodevalue < 256)
        {
            *dest++ = (byte)nodevalue;
            nodeon = headptr;
        }
        else
            nodeon = &hufftable[nodevalue - 256];
    }
}


/*
======================
=
= CA_CarmackExpand
=
= Length is the length of the EXPANDED data
=
======================
*/

#define NEARTAG 0xa7
#define FARTAG 0xa8

#ifdef CARMACIZED

void CA_CarmackExpand (word *source, word *dest, word length)
{
    unsigned ch,chhigh,count,offset;
    word    *copyptr,*inptr,*outptr;

    length /= 2;

    inptr = source;
    outptr = dest;

    while (length)
    {
        ch = *inptr++;
        chhigh = ch >> 8;

        if (chhigh == NEARTAG)
        {
            count = ch & 0xff;

            if (!count)
            {
                //
                // have to insert a word containing the tag byte
                //
                ch |= *((byte *)inptr)++;
                *outptr++ = ch;
                length--;
            }
            else
            {
                offset = *((byte *)inptr)++;
                copyptr = outptr - offset;
                length -= count;

                while (count--)
                    *outptr++ = *copyptr++;
            }
        }
        else if (chhigh == FARTAG)
        {
            count = ch & 0xff;

            if (!count)
            {
                //
                // have to insert a word containing the tag byte
                //
                ch |= *((byte *)inptr)++;
                *outptr++ = ch;
                length --;
            }
            else
            {
                offset = *inptr++;
                copyptr = dest + offset;
                length -= count;

                while (count--)
                    *outptr++ = *copyptr++;
            }
        }
        else
        {
            *outptr++ = ch;
            length--;
        }
    }
}

#endif

/*
======================
=
= CA_RLEWexpand
=
= length is EXPANDED length
=
======================
*/

void CA_RLEWexpand (word *source, word *dest, int32_t length, word rlewtag)
{
    unsigned value,count;
    word     *end;

    end = &dest[length / 2];

//
// expand it
//
    while (dest < end)
    {
        value = *source++;

        if (value != rlewtag)
            *dest++ = value;    // uncompressed
        else
        {
            //
            // compressed string
            //
            count = *source++;
            value = *source++;

            while (count--)
                *dest++ = value;
        }
    }
}


/*
=============================================================================

                    CACHE MANAGER ROUTINES

=============================================================================
*/


/*
======================
=
= CA_SetupGrFile
=
======================
*/

void CA_SetupGrFile (void)
{
    void     *compseg;
    int      i;
    int32_t  value;
    int32_t  *grstarts;         // array of offsets in vgagraph, -1 for sparse
    byte     *offsets,*ofsptr;
    size_t   length,headersize;
    IO_FILE  io;
    huffnode *grhuffman;

//
// load vgadict (huffman dictionary for graphics files)
//
    IO_OpenFile (&io,gdictname,"rb");

    length = IO_GetFileLength(io.fp);

    grhuffman = SafeMalloc(length);

    IO_Read (grhuffman,length,1,&io);

    fclose (io.fp);

//
// load the data offsets from vgahead
//
    IO_OpenFile (&io,gheadname,"rb");

    headersize = IO_GetFileLength(io.fp) / FILEPOSSIZE;

    if (headersize != NUMCHUNKS + 1)
        Terminate (NULL,STR_BAD_VGAHEAD,gheadname,headersize,NUMCHUNKS + 1);

    grstarts = SafeMalloc((NUMCHUNKS + 1) * sizeof(*grstarts));

    offsets = SafeMalloc((NUMCHUNKS + 1) * FILEPOSSIZE);
    ofsptr = offsets;

    IO_Read (ofsptr,(NUMCHUNKS + 1) * FILEPOSSIZE,1,&io);

    for (i = 0; i < NUMCHUNKS + 1; i++)
    {
        if (FILEPOSSIZE == 3)
        {
            value = ofsptr[0] | (ofsptr[1] << 8) | (ofsptr[2] << 16);

            if (value == 0xffffff)
                value = -1;

            ofsptr += FILEPOSSIZE;
        }
        else
            value = ReadLong(&ofsptr[i]);

        grstarts[i] = value;
    }

    SafeFree (offsets);

    fclose (io.fp);

//
// Open the graphics file
//
    IO_OpenFile (&io,gfilename,"rb");

//
// load the pic headers
//
    pictable = SafeMalloc(NUMPICS * sizeof(*pictable));

    fseek (io.fp,grstarts[STRUCTPIC],SEEK_SET);
    IO_Read (&chunkexplen,sizeof(chunkexplen),1,&io);
    chunkcomplen = grstarts[STRUCTPIC + 1] - grstarts[STRUCTPIC] - sizeof(chunkexplen);

    compseg = SafeMalloc(chunkcomplen);
    IO_Read (compseg,chunkcomplen,1,&io);
    CA_HuffExpand (compseg,(byte *)pictable,NUMPICS * sizeof(*pictable),grhuffman);
    SafeFree (compseg);

//
// load in all the graphics chunks
//
    CA_CacheGrChunks (&io,grstarts,grhuffman);

    fclose (io.fp);

#ifdef __WUP__
    wup_grstarts  = grstarts;
    wup_grhuffman = grhuffman;
#else
    SafeFree (grstarts);
    SafeFree (grhuffman);
#endif
}


/*
======================
=
= CA_SetupMapFile
=
======================
*/

void CA_SetupMapFile (void)
{
    int     i;
    int32_t pos;
    IO_FILE io;

//
// load maphead.ext (offsets and tileinfo for map file)
//
    IO_OpenFile (&io,mheadname,"rb");

    tinf = SafeMalloc(sizeof(*tinf));

    IO_Read (tinf,sizeof(*tinf),1,&io);

    fclose (io.fp);

//
// open the data file
//
    IO_OpenFile (&io,mfilename,"rb");

//
// load all map header
//
    for (i = 0; i < NUMMAPS; i++)
    {
        pos = tinf->headeroffsets[i];

        if (pos < 0)                // $FFFFFFFF start is a sparse map
            continue;

        mapheaderseg[i] = SafeMalloc(sizeof(*mapheaderseg[i]));

        fseek (io.fp,pos,SEEK_SET);
        IO_Read (mapheaderseg[i],sizeof(*mapheaderseg[i]),1,&io);
    }

    fclose (io.fp);

//
// allocate space for all planes
//
    for (i = 0; i < MAPPLANES; i++)
        mapsegs[i] = SafeMalloc(MAPAREA * sizeof(*mapsegs[i]));
}


/*
======================
=
= CA_SetupAudioFile
=
======================
*/

void CA_SetupAudioFile (void)
{
    int      i,chunk;
    uint16_t length;
    int32_t  pos,size;
    int32_t  *audiostarts;
    byte     *dest;
    IO_FILE  io;

//
// load audiohed.ext (offsets for audio file)
//
    IO_OpenFile (&io,aheadname,"rb");

    size = IO_GetFileLength(io.fp);

    audiostarts = SafeMalloc(size);

    IO_Read (audiostarts,size,1,&io);

    fclose (io.fp);

//
// open the data file
//
    IO_OpenFile (&io,afilename,"rb");

//
// load all chunks into the buffers
//
    for (chunk = 0; chunk < NUMSNDCHUNKS; chunk++)
    {
        if (audiosegs[chunk])
            continue;          // already in memory

#ifdef __WUP__
        /* On WUP, load only AdLib SFX (~12 KB). PC Speaker is unused and
         * IMF music songs are streamed on demand via CA_LoadMusicChunk (~245 KB saved!). */
        if (chunk < STARTADLIBSOUNDS || chunk >= STARTDIGISOUNDS)
            continue;
#endif
        pos = audiostarts[chunk];
        size = audiostarts[chunk + 1] - pos;

        fseek (io.fp,pos,SEEK_SET);

        if (chunk >= STARTMUSIC)
        {
            //
            // the original format stores a 2 byte length at
            // the start of the chunk and 88 bytes of Muse
            // data at the end
            //
            // for old format: add 2 bytes to size and remove
            // the Muse fluff
            //
            // for new format: add 4 bytes to size and reset
            // file pointer
            //
            IO_Read (&length,sizeof(length),1,&io);

            if (length)
            {
                size += sizeof(length);
                size -= 88;
            }
            else
            {
                size += sizeof(size);

                fseek (io.fp,pos,SEEK_SET);
            }

            audiosegs[chunk] = SafeMalloc(size);
            dest = audiosegs[chunk];

            //
            // write 4 byte length to start of chunk
            //
            for (i = 0; i < sizeof(size); i++)
                *dest++ = (byte)(size >> (i << 3));

            size -= sizeof(size);       // remove length from data read
        }
        else if (chunk >= STARTDIGISOUNDS)
        {
            chunk = STARTMUSIC - 1;     // skip over unused digi sound starts
            continue;
        }
        else
        {
            audiosegs[chunk] = SafeMalloc(size);
            dest = audiosegs[chunk];
        }

        IO_Read (dest,size,1,&io);
    }

#ifdef __WUP__
    wup_audiostarts = audiostarts;
#else
    SafeFree (audiostarts);
#endif

    fclose (io.fp);
}


/*
======================
=
= CA_Startup
=
= Open all files and load in headers
=
======================
*/

void CA_Startup (void)
{
    CA_SetupGrFile ();
    CA_SetupMapFile ();
    CA_SetupAudioFile ();
}


/*
======================
=
= CA_Shutdown
=
= Close all files & deallocate everything
=
======================
*/

void CA_Shutdown (void)
{
    int i;

    for (i = 0; i < NUMCHUNKS; i++)
    {
#ifdef __WUP__
        if (grsegs[i] == wup_bigpic_buf) { grsegs[i] = NULL; continue; }
#endif
        SafeFree (grsegs[i]);
    }
#ifdef __WUP__
    SafeFree (wup_bigpic_buf);
    wup_bigpic_chunk = -1;
    SafeFree (wup_grstarts);
    SafeFree (wup_grhuffman);
    SafeFree (wup_audiostarts);
    SafeFree (wup_music_buf);
    wup_music_cap = 0;
#endif

    for (i = 0; i < NUMMAPS; i++)
        SafeFree (mapheaderseg[i]);

    for (i = 0; i < MAPPLANES; i++)
        SafeFree (mapsegs[i]);

    for (i = 0; i < NUMSNDCHUNKS; i++)
        SafeFree (audiosegs[i]);

    SafeFree (pictable);
    SafeFree (tinf);
}


/*
======================
=
= CA_DePlaneGrChunk
=
======================
*/

void CA_DePlaneGrChunk (int chunk)
{
    int i;
    int width,height;

    if (chunk >= STARTTILE8 && chunk < STARTEXTERNS)
    {
        width = height = 8;

        for (i = 0; i < NUMTILE8; i++)
            VW_DePlaneVGA (grsegs[chunk] + (i * (width * height)),width,height);
    }
    else
    {
        width = pictable[chunk - STARTPICS].width;
        height = pictable[chunk - STARTPICS].height;

        VW_DePlaneVGA (grsegs[chunk],width,height);
    }
}


/*
======================
=
= CA_ExpandGrChunk
=
= Does whatever is needed with a pointer to a compressed chunk
=
======================
*/

void CA_ExpandGrChunk (int chunk, byte *source, huffnode *hufftable)
{
    int32_t expanded;

    if (chunk >= STARTTILE8 && chunk < STARTEXTERNS)
    {
        //
        // expanded sizes of tile8/16/32 are implicit
        //
        if (chunk == TILE8)        // tile 8s are all in one chunk!
            expanded = 64 * NUMTILE8;
    }
    else
    {
        //
        // everything else has an explicit size
        //
        expanded = ReadLong(source);
        source += sizeof(expanded);           // skip over length
    }

    //
    // allocate final space & decompress it
    //
    grsegs[chunk] = SafeMalloc(expanded);

    CA_HuffExpand (source,grsegs[chunk],expanded,hufftable);
}


/*
======================
=
= CA_CacheGrChunks
=
= Load all graphics chunks
=
======================
*/

void CA_CacheGrChunks (IO_FILE *io, int32_t *offset, huffnode *hufftable)
{
    int32_t pos,compressed;
    byte    *source = NULL;
    int     chunk,next;

    for (chunk = STRUCTPIC; chunk < NUMCHUNKS; chunk++)
    {
        if (grsegs[chunk])
            continue;       // already in memory

        //
        // load the chunk into a buffer
        //
        pos = offset[chunk];

        if (pos < 0)       // $FFFFFFFF start is a sparse tile
            continue;

        next = chunk + 1;

        while (offset[next] == -1)  // skip past any sparse tiles
            next++;

        compressed = offset[next] - pos;

        fseek (io->fp,pos,SEEK_SET);

#ifdef __WUP__
        /* Defer large full-screen pics (>= 20 KB) to on-demand CA_EnsureGrPic (~584 KB RAM saved!) */
        if (chunk >= STARTPICS && chunk < STARTTILE8)
        {
            int32_t pic_exp = 0;
            IO_Read (&pic_exp, sizeof(pic_exp), 1, io);
            if (pic_exp >= 20000)
                continue;
            fseek (io->fp, pos, SEEK_SET);
        }
#endif
        source = SafeRealloc(source,compressed);
        IO_Read (source,compressed,1,io);

        CA_ExpandGrChunk (chunk,source,hufftable);

        if (chunk >= STARTPICS && chunk < STARTEXTERNS)
            CA_DePlaneGrChunk (chunk);
    }

    SafeFree (source);
}


/*
======================
=
= CA_CacheMap
=
= This is specialized for a 64*64 map size
=
======================
*/

void CA_CacheMap (int mapnum)
{
    IO_FILE io;
    int     plane;
    int32_t pos,compressed;
    word    *source = NULL,*dest;
    word    *rlewtable = NULL;
    int32_t expanded;

    IO_OpenFile (&io,mfilename,"rb");

//
// load the planes into the already allocated buffers
//
    for (plane = 0; plane < MAPPLANES; plane++)
    {
        pos = mapheaderseg[mapnum]->planestart[plane];
        compressed = mapheaderseg[mapnum]->planelength[plane];

        dest = mapsegs[plane];

        if (!compressed)
        {
            //
            // empty plane
            //
            memset (dest,0,MAPAREA * sizeof(*dest));
            continue;
        }

        fseek (io.fp,pos,SEEK_SET);

        source = SafeRealloc(source,compressed);

        IO_Read (source,compressed,1,&io);

        expanded = *source;

#ifdef CARMACIZED
        //
        // decarmackize, then unRLEW
        // Both chunks have a two byte expanded length first
        //
        rlewtable = SafeRealloc(expanded);

        CA_CarmackExpand (source + 1,rlewtable,expanded);

        expanded = *rlewtable;
        CA_RLEWexpand (rlewtable + 1,dest,expanded,tinf->RLEWtag);
#else
        //
        // unRLEW
        //
        CA_RLEWexpand (source + 1,dest,expanded,tinf->RLEWtag);
#endif
    }

    SafeFree (source);
    SafeFree (rlewtable);

    fclose (io.fp);
}
