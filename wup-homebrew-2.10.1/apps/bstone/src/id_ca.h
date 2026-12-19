// ID_CA.H

#ifndef _ID_CA_H_
#define _ID_CA_H_

#define NUMMAPS          (NUM_EPISODES * MAPS_PER_EPISODE)
#define MAPPLANES        3

#define THREEBYTEGRSTARTS

#ifdef THREEBYTEGRSTARTS
#define FILEPOSSIZE      3
#else
#define FILEPOSSIZE      4
#endif

#define STR_BAD_VGAHEAD  "Blake4SDL was not compiled for these data files:\n"\
                         "%s contains the wrong number of offsets (%d instead of %d)\n\n"\
                         "Please check whether you are using the right files!"

typedef struct
{
    int32_t  planestart[MAPPLANES];
    word     planelength[MAPPLANES];
    word     width,height;
    char     name[16];
} maptype;


typedef struct
{
    word     bit0,bit1;    // 0-255 is a character, > is a pointer to a node
} huffnode;


typedef struct
{
    word     RLEWtag;
    int32_t  headeroffsets[NUMMAPS];
} mapfiletype;

extern  mapfiletype *tinf;

extern  word        *mapsegs[MAPPLANES];
extern  maptype     *mapheaderseg[NUMMAPS];
extern  byte        *audiosegs[NUMSNDCHUNKS];
extern  byte        *grsegs[NUMCHUNKS];

extern  const char  *gheadname;
extern  const char  *gfilename;
extern  const char  *gdictname;
extern  const char  *mheadname;
extern  const char  *mfilename;
extern  const char  *aheadname;
extern  const char  *afilename;

extern  int32_t     chunkcomplen,chunkexplen;


void    CA_RLEWexpand (word *source, word *dest, int32_t length, word rlewtag);

void    CA_Startup (void);
void    CA_Shutdown (void);

void    CA_CacheGrChunks (IO_FILE *io, int32_t *offset, huffnode *hufftable);
void    CA_CacheMap (int mapnum);

void    CA_SetupAudioFile (void);
void    CA_SetupGrFile (void);
void    CA_SetupMapFile (void);
void    CA_HuffExpand (byte *source, byte *dest, int32_t length, huffnode *hufftable);
#ifdef __WUP__
void    CA_EnsureGrPic (int chunk);
byte   *CA_LoadMusicChunk (int achunk, int *out_len);
#endif

#endif
