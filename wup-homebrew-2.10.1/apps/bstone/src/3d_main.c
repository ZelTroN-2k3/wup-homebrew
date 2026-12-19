// 3D_MAIN.C

#include "3d_def.h"


/*
=============================================================================

                        BLAKE STONE
            (C)opyright 1993, JAM Productions, Inc.

            3D engine licensed by ID Software, Inc.
        Shareware distribution by Apogee Software, Inc.

=============================================================================
*/

#define LZH_WORK_BUFFER_SIZE    8192


void    *lzh_work_buffer;
int32_t checksum;

int     starting_episode,starting_level,starting_difficulty;

char    str[256],error[256];

const char *playtemp = "playtemp";
const char *configname = "config"EXT;

char    configpath[PATH_MAX];
size_t  configpathlen;

int     savedsoundmode = -1,savedmusicmode = -1,saveddigimode = -1;
int     mouseadjustment;

bool    ForceLoadDefault;
bool    ShowQuickMsg;

#ifdef IN_DEVELOPMENT
int     democount,jim;
#endif
bool    param_demorecord;
bool    param_windowed;
int     param_samplerate;
int     param_audiobuffer;
int     param_joystickindex;
int     param_joystickhat = -1;

const char *SavegameInfoText =  "\n\r"
                                "\n\r"
                                "-------------------------------------\n\r"
                                "    Blake Stone: Aliens Of Gold\n\r"
                                "Copyright 1993, JAM Productions, Inc.\n\r"
                                "\n\r"
                                "SAVEGAME file is from version: " _VERSION_"\n\r"
                                " Compile Date :" __DATE__" : " __TIME__"\n\r"
                                "-------------------------------------\n\r"
                                "\x1a";

void    DrawCreditsPage (void);
void    ShowPromo (void);

bool    LevelInPlaytemp (int levelnum);


/*
===================
=
= SetupDisplayDefaults
=
= Setup best display options according to the drivers
=
===================
*/

void SetupDisplayDefaults (void)
{
    int              i,n;
    uint32_t         flags;
    SDL_DisplayMode  dm;
    SDL_RendererInfo ri;

    if (!screen.width)
    {
        if (SDL_GetDesktopDisplayMode(0,&dm))
            Quit ("Unable to get desktop display mode: %s\n",SDL_GetError());

        screen.width = dm.w;

        if (screen.width % 320)
        {
            screen.width += 320;
            screen.width -= screen.width % 320;
        }

        screen.height = (200 * screen.width) / 320;
    }

    n = SDL_GetNumRenderDrivers();

    if (n < 0)
        Quit ("Unable to get render drivers: %s\n",SDL_GetError());
    else if (!n)
        Quit ("No render drivers available!");

    //
    // look for a renderer with hardware acceleration
    // a software fallback will be used only as a last resort
    //
    for (i = 0; i < n; i++)
    {
        flags = 0;

        if (SDL_GetRenderDriverInfo(i,&ri))
            Quit ("Unable to get render driver info: %s\n",SDL_GetError());

        if (ri.flags & SDL_RENDERER_ACCELERATED)
        {
            flags |= SC_HWACCEL;

            if (ri.flags & SDL_RENDERER_PRESENTVSYNC)
                flags |= SC_VSYNC;

            break;
        }
    }

    if (!param_windowed)
        flags |= SC_FULLSCREEN | SC_INPUTGRABBED;

    screen.flags |= flags;
}


/*
====================
=
= WriteConfig
=
====================
*/

void WriteConfig (void)
{
    IO_FILE io;

    MakeConfigPath (configname);

    io.fp = fopen(configpath,"wb");
    io.fname = configpath;

    if (io.fp)
    {
        IO_Write (Scores,sizeof(Scores),1,&io);

        IO_Write (&SoundMode,sizeof(SoundMode),1,&io);
        IO_Write (&MusicMode,sizeof(MusicMode),1,&io);
        IO_Write (&DigiMode,sizeof(DigiMode),1,&io);

        IO_Write (&mouseenabled,sizeof(mouseenabled),1,&io);
        IO_Write (&joystickenabled,sizeof(joystickenabled),1,&io);
        IO_Write (&freelookenabled,sizeof(freelookenabled),1,&io);

        IO_Write (&buttonscan,sizeof(buttonscan),1,&io);
        IO_Write (&buttonmouse,sizeof(buttonmouse),1,&io);
        IO_Write (&buttonjoy,sizeof(buttonjoy),1,&io);

        IO_Write (&viewsize,sizeof(viewsize),1,&io);
        IO_Write (&mouseadjustment,sizeof(mouseadjustment),1,&io);

        IO_Write (&gamestate.flags,sizeof(gamestate.flags),1,&io);

        IO_Write (&screen.width,sizeof(screen.width),1,&io);
        IO_Write (&screen.height,sizeof(screen.height),1,&io);
        IO_Write (&screen.flags,sizeof(screen.flags),1,&io);

        fclose (io.fp);
    }
    else
    {
        snprintf (error,sizeof(error),"Unable to open config file: %s",strerror(errno));
        Error (error);
    }
}


/*
====================
=
= ReadConfig
=
====================
*/

void ReadConfig (void)
{
    IO_FILE  io;
    bool     configfound = false;
    uint32_t flags = gamestate.flags;

    MakeConfigPath (configname);

    io.fp = fopen(configpath,"rb");
    io.fname = configpath;

    if (io.fp)
    {
        //
        // valid config file
        //
        IO_Read (Scores,sizeof(Scores),1,&io);

        IO_Read (&savedsoundmode,sizeof(savedsoundmode),1,&io);
        IO_Read (&savedmusicmode,sizeof(savedmusicmode),1,&io);
        IO_Read (&saveddigimode,sizeof(saveddigimode),1,&io);

        IO_Read (&mouseenabled,sizeof(mouseenabled),1,&io);
        IO_Read (&joystickenabled,sizeof(joystickenabled),1,&io);
        IO_Read (&freelookenabled,sizeof(freelookenabled),1,&io);

        IO_Read (&buttonscan,sizeof(buttonscan),1,&io);
        IO_Read (&buttonmouse,sizeof(buttonmouse),1,&io);
        IO_Read (&buttonjoy,sizeof(buttonjoy),1,&io);

        IO_Read (&viewsize,sizeof(viewsize),1,&io);
        IO_Read (&mouseadjustment,sizeof(mouseadjustment),1,&io);

        IO_Read (&flags,sizeof(flags),1,&io);    // use temp so we don't destroy pre-sets

        flags &= GS_HEARTB_SOUND | GS_ATTACK_INFOAREA | GS_LIGHTING | GS_DRAW_CEILING | GS_DRAW_FLOOR | GS_ROTATED_OVERHEAD;

        gamestate.flags |= flags;               // must "OR", some flags are already set

        //
        // skip over the screen resolution variables if we already have a width set
        //
        if (screen.width)
            fseek (io.fp,sizeof(screen.width) + sizeof(screen.height),SEEK_CUR);
        else
        {
            IO_Read (&screen.width,sizeof(screen.width),1,&io);
            IO_Read (&screen.height,sizeof(screen.height),1,&io);
        }

        IO_Read (&screen.flags,sizeof(screen.flags),1,&io);

        fclose (io.fp);

        if (param_windowed)
            screen.flags &= ~(SC_FULLSCREEN | SC_INPUTGRABBED);

        screen.flags &= ~(SC_FADED | SC_FIZZLEIN);

        MainMenu[6].active = AT_ENABLED;
        MainItems.curpos = 0;

        configfound = true;
    }

    if (!configfound || !viewsize)
    {
        //
        // no config file, so select by hardware
        //
        mouseenabled = true;
        joystickenabled = true;
        freelookenabled = true;

        viewsize = 17;
        mouseadjustment = 5;
        gamestate.flags |= GS_HEARTB_SOUND | GS_ATTACK_INFOAREA | GS_ROTATED_OVERHEAD;

#ifdef CEILING_FLOOR_COLORS
        gamestate.flags |= GS_DRAW_CEILING | GS_DRAW_FLOOR | GS_LIGHTING;
#else
        gamestate.flags |= GS_LIGHTING;
#endif
        SetupDisplayDefaults ();
    }
}


/*
============================================================================

               'LOAD/SAVE game' and 'LOAD/SAVE level' code

============================================================================
*/


/*
====================
=
= InitPlaytemp
=
====================
*/

void InitPlaytemp (void)
{
    IO_FILE io;

    MakeConfigPath (playtemp);

    IO_OpenFile (&io,configpath,"wb");

    fclose (io.fp);
}


/*
====================
=
= DoChecksum
=
====================
*/

int32_t DoChecksum (void *source, uint32_t size, int32_t checksum)
{
    uint32_t i;
    byte     *src;

    src = source;

    for (i = 0; i < size - 1; i++)
        checksum += src[i] ^ src[i + 1];

    return checksum;
}


/*
====================
=
= FindChunk
=
====================
*/

int32_t FindChunk (IO_FILE *io, const char *chunk)
{
    int32_t chunklen;
    char    fchunk[5] = {0,0,0,0,0};

    while (1)
    {
        //
        // read chunk id
        //
        if (fread(fchunk,1,sizeof(fchunk) - 1,io->fp) != sizeof(fchunk) - 1)
            break;

        IO_Read (&chunklen,sizeof(chunklen),1,io);

        //
        // look for chunk (sub-check!)
        //
        if (strstr(fchunk,chunk))
            return chunklen;      // chunk found!

        fseek (io->fp,chunklen,SEEK_CUR);
    }

    fseek (io->fp,0,SEEK_END);    // make sure we're at the end

    return 0;
}


/*
====================
=
= NextChunk
=
====================
*/

int32_t NextChunk (IO_FILE *io)
{
    int32_t chunklen;
    char    fchunk[5] = {0,0,0,0,0};

    //
    // read chunk id
    //
    if (fread(fchunk,1,sizeof(fchunk) - 1,io->fp) != sizeof(fchunk) - 1)
    {
        fseek (io->fp,0,SEEK_END);    // make sure we're at the end

        return 0;
    }

    IO_Read (&chunklen,sizeof(chunklen),1,io);

    return chunklen;
}


/*
====================
=
= DeleteChunk
=
====================
*/

int32_t DeleteChunk (IO_FILE *source, const char *chunk)
{
    int32_t filesize,cksize,offset,bmove;
    IO_FILE dest;

    filesize = IO_GetFileLength(source->fp);

    cksize = FindChunk(source,chunk);

    if (cksize)
    {
        //
        // skip over the header
        //
        offset = ftell(source->fp) - 8;
        bmove = filesize - (offset + 8 + cksize);       // figure bytes to move

        if (bmove)
        {
            //
            // move data: FROM --> the start of NEXT chunk through the end of file
            //              TO --> the start of THIS chunk
            //
            // (ie: erase THIS chunk and re-write it at the end of the file!)
            //
            fseek (source->fp,cksize,SEEK_CUR);         // seek source to NEXT chunk

            MakeConfigPath (playtemp);

            IO_OpenFile (&dest,configpath,"rb+");

            fseek (dest.fp,offset,SEEK_SET);            // seek dest to THIS chunk

            IO_CopyFile (source,&dest,bmove);

            fclose (dest.fp);

            fseek (source->fp,offset + bmove,SEEK_SET); // go to end of data moved
        }
        else
            fseek (source->fp,offset,SEEK_SET);
    }

    return cksize;
}


/*
====================
=
= ReadInfo
=
====================
*/

void ReadInfo (bool decompress, void *dest, uint32_t size, IO_FILE *io)
{
    uint32_t dsize,csize;

    LoadLevelUpdate (LS_current++,LS_total);

    if (decompress)
    {
        IO_Read (&csize,sizeof(csize),1,io);
        IO_Read (lzh_work_buffer,csize,1,io);

        checksum = DoChecksum(lzh_work_buffer,csize,checksum);
        dsize = LZH_Decompress(lzh_work_buffer,dest,size,csize);

        if (dsize != size)
            Quit ("Bad decompression during game load: chunk size is %d, expected size is %d",dsize,size);
    }
    else
    {
        IO_Read (dest,size,1,io);

        checksum = DoChecksum(dest,size,checksum);
    }
}


/*
====================
=
= WriteInfo
=
====================
*/

uint32_t WriteInfo (bool compress, void *src, uint32_t size, IO_FILE *io)
{
    uint32_t csize;

    LoadLevelUpdate (LS_current++,LS_total);

    if (compress)
    {
        csize = LZH_Compress(src,lzh_work_buffer,size);

        if (csize > LZH_WORK_BUFFER_SIZE)
            Quit ("Save game compression buffer too small!");

        IO_Write (&csize,sizeof(csize),1,io);
        IO_Write (lzh_work_buffer,csize,1,io);

        checksum = DoChecksum(lzh_work_buffer,csize,checksum);
        csize += sizeof(csize);
    }
    else
    {
        IO_Write (src,size,1,io);

        checksum = DoChecksum(src,size,checksum);
        csize = size;
    }

    return csize;
}


/*
====================
=
= LoadLevel
=
====================
*/

void LoadLevel (int levelnum)
{
    bool      oldloaded = loadedgame;
    int32_t   oldchecksum,size;
    objtype   nullobj,*newobj,*next,*prev;
    IO_FILE   io;
    int       x,y,dir;
    WindowRec win;
    word      actornum,laststatobjnum;
    word      *maptable;
    unsigned  count;
    byte      *temp,*ptr;
    char      chunk[5];

    WindowY = screen.baseheight - 19;
    gamestuff.level[gamestate.episode][gamestate.mapon].locked = false;

    //
    // open PLAYTEMP file
    //
    MakeConfigPath (playtemp);

    io.fp = fopen(configpath,"rb");
    io.fname = configpath;

    //
    // if level exists in PLAYTEMP file, use it; otherwise, load it from scratch!
    //
    snprintf (chunk,sizeof(chunk),"LV%02x",levelnum);

    if (!io.fp || !FindChunk(&io,chunk) || ForceLoadDefault)
    {
        fclose (io.fp);

        LoadLevelUpdate (LS_current + ((LS_total - LS_current) >> 1),LS_total);

        SetupGameLevel ();

        gamestate.flags |= GS_VIRGIN_LEVEL;
        gamestate.turn_around = 0;

        LoadLevelUpdate (1,1);

        ForceLoadDefault = false;

        return;
    }

    gamestate.flags &= ~GS_VIRGIN_LEVEL;

    //
    // setup for LZH decompression
    //
    LZH_Startup ();
    lzh_work_buffer = SafeMalloc(LZH_WORK_BUFFER_SIZE);

    //
    // read all sorts of stuff
    //
    checksum = 0;

    loadedgame = true;
    SetupGameLevel ();
    loadedgame = oldloaded;

    ReadInfo (true,tilemap,sizeof(tilemap),&io);

    //
    // restore marks for static block tiles
    //
    size = (mapwidth * mapheight) * sizeof(*maptable);
    maptable = SafeMalloc(size);

    ReadInfo (true,maptable,size,&io);

    for (y = 0; y < mapheight; y++)
    {
        for (x = 0; x < mapwidth; x++)
        {
            actornum = maptable[(y << MAPSHIFT) + x];

            //
            // wipe actor spots if high bit is set (objlist pointer)
            //
            if (actornum & 0x8000)
                actorat[x][y] = NULL;
            else
                actorat[x][y] = (objtype *)(uintptr_t)actornum;
        }
    }

    SafeFree (maptable);

    ReadInfo (true,areaconnect,sizeof(areaconnect),&io);
    ReadInfo (true,areabyplayer,sizeof(areabyplayer),&io);

    //
    // restore save game actors
    //
    // save the player's tile and dir in case
    // we need to spawn at the start position
    //
    x = player->tilex;
    y = player->tiley;
    dir = (((ANG90 - player->angle) + ANG360) % ANG360) / ANG90;

    ReadInfo (false,&count,sizeof(count),&io);

    temp = SafeMalloc(count * sizeof(*newobj));
    ptr = temp;

    ReadInfo (true,ptr,count * sizeof(*newobj),&io);

    InitObjList ();

    while (count--)
    {
        memcpy (&nullobj,ptr,sizeof(nullobj));
        ptr += sizeof(nullobj);

        if (nullobj.obclass == playerobj)
        {
            newobj = player;
            nullobj.state = (statetype *)((uintptr_t)nullobj.state + (uintptr_t)&s_player);
        }
        else
        {
            newobj = GetNewObj();
            nullobj.state = (statetype *)((uintptr_t)nullobj.state + (uintptr_t)&s_ofs_stand);
        }

        nullobj.tempobj = (objtype *)((uintptr_t)nullobj.tempobj + (uintptr_t)objlist);
        nullobj.attacker = (objtype *)((uintptr_t)nullobj.attacker + (uintptr_t)objlist);

        //
        // restore actorat marks where needed
        //
        if ((nullobj.flags & (FL_NONMARK | FL_NEVERMARK)) == (FL_NONMARK | FL_NEVERMARK))
            nullobj.flags &= ~FL_NEVERMARK;

        if (!(nullobj.flags & FL_NEVERMARK))
        {
            if (!(nullobj.flags & FL_NONMARK) || !actorat[nullobj.tilex][nullobj.tiley])
                actorat[nullobj.tilex][nullobj.tiley] = newobj;
        }

#ifdef LOOK_FOR_DEAD_GUYS
        if (nullobj.flags & FL_DEADGUY)
            deadguys[numdeadguys++] = newobj;
#endif
        next = newobj->next;
        prev = newobj->prev;

        memcpy (newobj,&nullobj,sizeof(nullobj));

        newobj->next = next;
        newobj->prev = prev;
    }

    SafeFree (temp);

    //
    // read all sorts of stuff
    //
    ReadInfo (false,&laststatobjnum,sizeof(laststatobjnum),&io);
    laststatobj = &statobjlist[laststatobjnum];

    ReadInfo (true,statobjlist,sizeof(statobjlist),&io);
    ReadInfo (true,doorobjlist,sizeof(doorobjlist),&io);
    ReadInfo (false,&pwallstate,sizeof(pwallstate),&io);
    ReadInfo (false,&pwallx,sizeof(pwallx),&io);
    ReadInfo (false,&pwally,sizeof(pwally),&io);
    ReadInfo (false,&pwalldir,sizeof(pwalldir),&io);
    ReadInfo (false,&pwallpos,sizeof(pwallpos),&io);
    ReadInfo (false,&pwalldist,sizeof(pwalldist),&io);
    ReadInfo (true,TravelTable,sizeof(TravelTable),&io);
    ReadInfo (true,&ConHintList,sizeof(ConHintList),&io);
    ReadInfo (true,eaList,sizeof(eaList),&io);
    ReadInfo (true,&GoldsternInfo,sizeof(GoldsternInfo),&io);
    ReadInfo (true,&GoldieList,sizeof(GoldieList),&io);

    //
    // read and evaluate checksum
    //
    LoadLevelUpdate (LS_current++,LS_total);

    IO_Read (&oldchecksum,sizeof(oldchecksum),1,&io);

    if (oldchecksum != checksum)
    {
        US_SaveWindow (&win);

        WindowX = 0;
        WindowY = 16;
        WindowW = screen.basewidth;
        WindowH = (screen.baseheight - STATUSLINES) + WindowY;

        CacheMessage (BADINFO_TEXT);

        US_RestoreWindow (&win);

        IN_ClearKeysDown ();
        IN_Ack ();

        gamestate.score = 0;
        gamestate.nextextra = EXTRAPOINTS;
        gamestate.lives = 1;

        gamestate.weapon = gamestate.chosenweapon = wp_autocharge;
        gamestate.weapons = 1 << wp_autocharge;

        gamestate.ammo = 8;
    }

    fclose (io.fp);

    //
    // clean-up LZH compression
    //
    SafeFree (lzh_work_buffer);
    LZH_Shutdown ();

    SetViewSize (viewsize);

    //
    // fix up some stuff that got broken/reset after level load
    //
    AlignPlayerStart (x,y,dir);
    CleanUpDoors_N_Actors ();
    FixBarrierLinks ();
    FixPushwalls ();
}


/*
====================
=
= SaveLevel
=
====================
*/

void SaveLevel (int levelnum)
{
    objtype   nullobj,*obj;
    IO_FILE   io;
    int       x,y;
    int       oldmapon;
    int32_t   size,cksize;
    char      chunk[5];
    word      actornum,laststatobjnum;
    word      *maptable;
    unsigned  count;
    unsigned  gflags = gamestate.flags;
    byte      *temp,*ptr;

    WindowY = screen.baseheight - 19;

    //
    // make sure floor stats are saved
    //
    oldmapon = gamestate.mapon;
    gamestate.mapon = gamestate.lastmapon;

    ShowStats (0,0,ss_justcalc,&gamestuff.level[gamestate.episode][gamestate.mapon].stats);

    gamestate.mapon = oldmapon;
    gamestate.flags &= ~GS_VIRGIN_LEVEL;

    //
    // open PLAYTEMP file
    //
    MakeConfigPath (playtemp);

    IO_OpenFile (&io,configpath,"rb+");

    //
    // remove level chunk from file
    //
    snprintf (chunk,sizeof(chunk),"LV%02x",levelnum);
    DeleteChunk (&io,chunk);

    //
    // setup LZH compression
    //
    LZH_Startup ();
    lzh_work_buffer = SafeMalloc(LZH_WORK_BUFFER_SIZE);

    //
    // write level chunk id
    //
    IO_Write (chunk,sizeof(chunk - 1),1,&io);

    fseek (io.fp,sizeof(chunk) - 1,SEEK_CUR);    // leave space for chunk size

    //
    // write all sorts of info
    //
    checksum = cksize = 0;

    cksize += WriteInfo(true,tilemap,sizeof(tilemap),&io);

    //
    // save marks for static block tiles (walls, solid static objects, etc.)
    //
    size = (mapwidth * mapheight) * sizeof(*maptable);
    maptable = SafeMalloc(size);

    for (y = 0; y < mapheight; y++)
    {
        for (x = 0; x < mapwidth; x++)
        {
            obj = actorat[x][y];

            //
            // if obj points to objlist, the high word should be non-zero,
            // so just mark the high bit of the low word so we can wipe it
            // when loading, otherwise save the 16 bit value stored in obj
            //
            if (ISPOINTER(obj))
                actornum = 0x8000;
            else
                actornum = (uintptr_t)obj;

            maptable[(y << MAPSHIFT) + x] = actornum;
        }
    }

    cksize += WriteInfo(true,maptable,size,&io);

    SafeFree (maptable);

    cksize += WriteInfo(true,areaconnect,sizeof(areaconnect),&io);
    cksize += WriteInfo(true,areabyplayer,sizeof(areabyplayer),&io);

    //
    // write actor list
    //
    temp = SafeMalloc(sizeof(objlist));
    ptr = temp;

    count = 0;

    for (obj = player; obj; obj = obj->next)
    {
        memcpy (&nullobj,obj,sizeof(nullobj));

        if (nullobj.obclass == playerobj)
            nullobj.state = (statetype *)((uintptr_t)nullobj.state - (uintptr_t)&s_player);
        else
            nullobj.state = (statetype *)((uintptr_t)nullobj.state - (uintptr_t)&s_ofs_stand);

        nullobj.tempobj = (objtype *)((uintptr_t)nullobj.tempobj - (uintptr_t)objlist);
        nullobj.attacker = (objtype *)((uintptr_t)nullobj.attacker - (uintptr_t)objlist);

        memcpy (ptr,&nullobj,sizeof(nullobj));

        ptr += sizeof(nullobj);
        count++;
    }

    cksize += WriteInfo(false,&count,sizeof(count),&io);
    cksize += WriteInfo(true,temp,count * sizeof(nullobj),&io);

    SafeFree (temp);

    //
    // write all sorts of info
    //
    laststatobjnum = STATICNUM(laststatobj);

    cksize += WriteInfo(false,&laststatobjnum,sizeof(laststatobjnum),&io);
    cksize += WriteInfo(true,statobjlist,sizeof(statobjlist),&io);
    cksize += WriteInfo(true,doorobjlist,sizeof(doorobjlist),&io);
    cksize += WriteInfo(false,&pwallstate,sizeof(pwallstate),&io);
    cksize += WriteInfo(false,&pwallx,sizeof(pwallx),&io);
    cksize += WriteInfo(false,&pwally,sizeof(pwally),&io);
    cksize += WriteInfo(false,&pwalldir,sizeof(pwalldir),&io);
    cksize += WriteInfo(false,&pwallpos,sizeof(pwallpos),&io);
    cksize += WriteInfo(false,&pwalldist,sizeof(pwalldist),&io);
    cksize += WriteInfo(true,TravelTable,sizeof(TravelTable),&io);
    cksize += WriteInfo(true,&ConHintList,sizeof(ConHintList),&io);
    cksize += WriteInfo(true,eaList,sizeof(eaList),&io);
    cksize += WriteInfo(true,&GoldsternInfo,sizeof(GoldsternInfo),&io);
    cksize += WriteInfo(true,&GoldieList,sizeof(GoldieList),&io);

    //
    // write checksum
    //
    cksize += WriteInfo(false,&checksum,sizeof(checksum),&io);

    //
    // write chunk size & set file size
    //
    size = ftell(io.fp);

    fseek (io.fp,-(cksize + sizeof(cksize)),SEEK_CUR);

    IO_Write (&cksize,sizeof(cksize),1,&io);

    if (Truncate(fileno(io.fp),size))
        Quit ("Error truncating file %s: %s",configpath,strerror(errno));

    fclose (io.fp);

    //
    // clean-up LZH compression
    //
    SafeFree (lzh_work_buffer);
    LZH_Shutdown ();

    SetViewSize (viewsize);

    gamestate.flags = gflags;
}


/*
====================
=
= LoadTheGame
=
====================
*/

bool LoadTheGame (IO_FILE *io)
{
    IO_FILE    temp;
#ifdef NOTYET
    bool       oldversion;
    WindowRec  win;
    size_t     len;
    char       *infospace;
#endif
    int32_t    cksize,headersize;
    uint32_t   oldflags = gamestate.flags & GS_DRAW_FLOOR;
    const char *vers = "VERS",*head = "HEAD";

    //
    // read in VERSion chunk
    //
    if (!FindChunk(io,vers))
        return false;

    //
    // TODO: don't bother with the version check for now
    //
#ifndef NOTYET
    fseek (io->fp,strlen(SavegameInfoText) + 1,SEEK_CUR);
#else
    len = strlen(SavegameInfoText) + 1;
    infospace = SafeMalloc(len);

    IO_Read (infospace,len,1,io);

    infospace[len - 1] = '\0';

    oldversion = memcmp(infospace,SavegameInfoText,len);

    SafeFree (infospace);

    if (oldversion)
    {
        //
        // old version of game
        //
        US_SaveWindow (&win);

        WindowX = 0;
        WindowY = 16;
        WindowW = screen.basewidth;
        WindowH = (screen.baseheight - STATUSLINES) + WindowY;

        CacheMessage (BADSAVEGAME_TEXT);
        SD_PlaySound (NOWAYSND);

        US_RestoreWindow (&win);

        IN_ClearKeysDown ();
        IN_Ack ();

        VW_FadeOut ();

        return false;
    }
#endif
    //
    // read in HEAD chunk
    //
    if (FindChunk(io,head))
    {
        //
        // setup LZH decompression
        //
        LZH_Startup ();
        lzh_work_buffer = SafeMalloc(LZH_WORK_BUFFER_SIZE);

        ReadInfo (true,&gamestate,sizeof(gamestate),io);
        ReadInfo (true,&gamestuff,sizeof(gamestuff),io);

        //
        // clean-up LZH decompression
        //
        SafeFree (lzh_work_buffer);
        LZH_Shutdown ();
    }
    else
        return false;

    //
    // reinitialize page manager if needed
    //
#ifdef DUAL_SWAP_FILES
    if (oldflags != (gamestate.flags & GS_DRAW_FLOOR))
        ChangeSwapFiles (false);
#endif
    //
    // stop currently playing menu song
    //
    SD_MusicOff ();

    //
    // copy all remaining chunks to PLAYTEMP file
    //
    MakeConfigPath (playtemp);

    temp.fp = fopen(configpath,"wb");
    temp.fname = configpath;

    if (!temp.fp)
        return false;

    headersize = strlen(head) + sizeof(int32_t);    // chunk ID and LENGTH

    for (cksize = NextChunk(io); cksize; cksize = NextChunk(io))
    {
        cksize += headersize;                   // include header

        fseek (io->fp,-headersize,SEEK_CUR);    // seek to start of chunk

        //
        // read chunk from SAVEGAME file and write
        // it to PLAYTEMP file
        //
        IO_CopyFile (io,&temp,cksize);
    }

    fclose (temp.fp);

    SetViewSize (viewsize);

    //
    // load current level
    //
    LoadLevel (0xff);
    ShowQuickMsg = false;

    return true;
}


/*
====================
=
= SaveTheGame
=
====================
*/

bool SaveTheGame (IO_FILE *io, const char *description)
{
    struct stat statbuf;
    uint32_t    cksize;
    IO_FILE     temp;
    const char  *vers = "VERS",*desc = "DESC",*head = "HEAD";

    //
    // save current level into PLAYTEMP
    //
    SaveLevel (0xff);

    //
    // write VERSion chunk
    //
    cksize = strlen(SavegameInfoText) + 1;

    IO_Write (vers,strlen(vers),1,io);
    IO_Write (&cksize,sizeof(cksize),1,io);
    IO_Write (SavegameInfoText,cksize,1,io);

    //
    // write DESC chunk
    //
    cksize = strlen(description) + 1;

    IO_Write (desc,strlen(desc),1,io);
    IO_Write (&cksize,sizeof(cksize),1,io);
    IO_Write (description,cksize,1,io);

    //
    // write HEAD chunk
    //
    cksize = 0;

    IO_Write (head,strlen(head),1,io);

    fseek (io->fp,sizeof(cksize),SEEK_CUR);   // leave space for chunk size

    //
    // setup LZH compression
    //
    LZH_Startup ();
    lzh_work_buffer = SafeMalloc(LZH_WORK_BUFFER_SIZE);

    cksize += WriteInfo(true,&gamestate,sizeof(gamestate),io);
    cksize += WriteInfo(true,&gamestuff,sizeof(gamestuff),io);

    //
    // clean-up LZH compression
    //
    SafeFree (lzh_work_buffer);
    LZH_Shutdown ();

    //
    // write chunk size
    //
    fseek (io->fp,-(cksize + sizeof(cksize)),SEEK_CUR);

    IO_Write (&cksize,sizeof(cksize),1,io);

    //
    // append PLAYTEMP file to savegame file
    //
    fseek (io->fp,cksize,SEEK_CUR);

    MakeConfigPath (playtemp);

    if (stat(configpath,&statbuf))
        return false;

    temp.fp = fopen(configpath,"rb");
    temp.fname = configpath;

    if (!temp.fp)
        return false;

    IO_CopyFile (&temp,io,-1);

    fclose (temp.fp);

    SetViewSize (viewsize);

    return true;
}


/*
====================
=
= LevelInPlaytemp
=
====================
*/

bool LevelInPlaytemp (int levelnum)
{
    IO_FILE io;
    char    chunk[5];
    bool    retval;

    MakeConfigPath (playtemp);

    io.fp = fopen(configpath,"rb");
    io.fname = configpath;

    //
    // see if level exists in PLAYTEMP file
    //
    snprintf (chunk,sizeof(chunk),"LV%02x",levelnum);

    retval = FindChunk(&io,chunk) != 0;

    fclose (io.fp);

    return retval;
}


/*
====================
=
= FixBarrierLinks
=
= Re-establish links to barrier switches
=
====================
*/

void FixBarrierLinks (void)
{
    objtype *obj;

    for (obj = player->next; obj; obj = obj->next)
    {
        switch (obj->obclass)
        {
            case arc_barrierobj:
            case post_barrierobj:
            case vspike_barrierobj:
            case vpost_barrierobj:
                obj->temp2 = ScanBarrierTable(obj->tilex,obj->tiley);
                break;
        }
    }

    ConnectBarriers ();
}


/*
====================
=
= FixPushwalls
=
= Mark used pushwall icons on the travel table to be ignored
=
====================
*/

void FixPushwalls (void)
{
    int x,y;

    for (y = 0; y < mapheight; y++)
    {
        for (x = 0; x < mapwidth; x++)
        {
            if (!tilemap[x][y] && MAPSPOT(x,y,1) == PUSHABLETILE)
                TravelTable[x][y] |= TT_PWALLMOVED;
        }
    }
}


/*
====================
=
= AlignPlayerStart
=
= Align the player on the start position in an elevator,
= or the saved position when using a teleporter
=
====================
*/

void AlignPlayerStart (int tilex, int tiley, int dir)
{
    levelinfo *level = &gamestuff.level[gamestate.episode][gamestate.mapon];

    switch (playstate)
    {
        case ex_completed:
            SpawnPlayer (tilex,tiley,dir);
            break;

        case ex_transported:
            if (level->ptilex && level->ptiley)
            {
                player->tilex = level->ptilex;
                player->tiley = level->ptiley;
                player->x = ((fixed)player->tilex << TILESHIFT) + TILECENTER;
                player->y = ((fixed)player->tiley << TILESHIFT) + TILECENTER;
                player->angle = level->pangle - ANG180;

                if (player->angle < 0)
                    player->angle += ANG360;
            }
            break;
    }
}


/*
====================
=
= CleanUpDoors_N_Actors
=
====================
*/

void CleanUpDoors_N_Actors (void)
{
    int      x,y;
    objtype  *check;
    unsigned tile,doornum;
    bool     blocking;

    for (y = 0; y < mapheight; y++)
    {
        for (x = 0; x < mapwidth; x++)
        {
            tile = tilemap[x][y];

            if ((tile & 0xc0) == 0x80)
            {
                blocking = false;

                doornum = tile & ~0x80;

                //
                // found a door
                //
                if (doorobjlist[doornum].vertical)
                {
                    check = player;

                    if (check->tiley == y)
                    {
                        if (((check->x + MINDIST) >> TILESHIFT) == x
                         || ((check->x - MINDIST) >> TILESHIFT) == x)
                            blocking = true;
                    }
                    else
                    {
                        check = actorat[x - 1][y];

                        if (ISPOINTER(check) && ((check->x + MINDIST) >> TILESHIFT) == x)
                            blocking = true;
                        else
                        {
                            check = actorat[x + 1][y];

                            if (ISPOINTER(check) && ((check->x - MINDIST) >> TILESHIFT) == x)
                                blocking = true;
                        }
                    }
                }
                else
                {
                    check = player;

                    if (check->tilex == x)
                    {
                        if (((check->y + MINDIST) >> TILESHIFT) == y
                         || ((check->y - MINDIST) >> TILESHIFT) == y)
                            blocking = true;
                    }
                    else
                    {
                        check = actorat[x][y - 1];

                        if (ISPOINTER(check) && ((check->y + MINDIST) >> TILESHIFT) == y)
                            blocking = true;
                        else
                        {
                            check = actorat[x][y + 1];

                            if (ISPOINTER(check) && ((check->y - MINDIST) >> TILESHIFT) == y)
                                blocking = true;
                        }
                    }
                }

                if (blocking)
                {
                    //
                    // found an actor
                    //
                    if ((check->flags & (FL_SOLID | FL_DEADGUY)) == (FL_SOLID | FL_DEADGUY))
                        check->flags &= ~(FL_SHOOTABLE | FL_SOLID | FL_FAKE_STATIC);

                    //
                    // make sure door is open
                    //
                    doorobjlist[doornum].ticcount = 0;
                    doorobjlist[doornum].action = dr_open;
                    doorobjlist[doornum].position = TILEGLOBAL - 1;

                    if ((uintptr_t)actorat[x][y] == tile)
                        actorat[x][y] = NULL;
                }
            }
        }
    }
}


/*
====================
=
= ClearNClose
=
= Called when changing levels via standard elevator
=
= This code doesn't CLEAR the elevator door as originally
= planned because actors were coded to stay out of the
= elevator doorway
=
====================
*/

void ClearNClose (void)
{
    int x,y,tx,ty,px,py;
    int doornum;

    tx = ty = 0;
    px = player->x >> TILESHIFT;
    py = player->y >> TILESHIFT;

    //
    // locate the door
    //
    for (x = -1; x < 2 && !tx; x += 2)
    {
        for (y = -1; y < 2; y += 2)
        {
            if ((tilemap[px + x][py + y] & 0xc0) == 0x80)
            {
                tx = px + x;
                ty = py + y;
                break;
            }
        }
    }

    if (tx)
    {
        //
        // close the door & make it solid
        //
        doornum = tilemap[tx][ty] & ~0x80;

        doorobjlist[doornum].action = dr_closed;
        doorobjlist[doornum].position = 0;

        actorat[tx][ty] = (objtype *)(doornum | 0x80);
    }
}


/*
====================
=
= CycleColors
=
====================
*/

void CycleColors (void)
{
    #define NUM_RANGES     5

    static CycleInfo crange[NUM_RANGES] =
    {
        {7,0,0xf0,0xf1},
        {15,0,0xf2,0xf3},
        {30,0,0xf4,0xf5},
        {10,0,0xf6,0xf9},
        {12,0,0xfa,0xfe},
    };

    int       i;
    CycleInfo *c;
    SDL_Color cpalette[256],temp;
    int       first,last,numregs;
    bool      changes = false;

    for (i = 0; i < NUM_RANGES; i++)
    {
        c = &crange[i];

        if (tics >= c->delay_count)
        {
            if (!changes)
            {
                VW_GetPalette (cpalette);

                changes = true;
            }

            first = c->firstreg;
            numregs = c->lastreg - c->firstreg;    // is one less than in range
            last = first + numregs;

            temp = cpalette[last];
            memmove (&cpalette[first + 1],&cpalette[first],numregs * sizeof(*cpalette));
            cpalette[first] = temp;

            c->delay_count = c->init_delay;
        }
        else
            c->delay_count -= tics;
    }

    if (changes)
        VW_SetPalette (cpalette);
    else
        VW_WaitVBL (1);
}


/*
=====================
=
= InitDigiMap
=
= Using Wolf4SDL's mapping
=
=====================
*/

//
// channel mapping:
//  -1: any non reserved channel
//   0: player weapons
//   1: boss weapons
//
struct digimapstruct
{
    int soundname;
    int chunk;
    int channel;
} digimap[] =
{
    {ATKIONCANNONSND,       0,  0},
    {ATKCHARGEDSND,         1,  0},
    {ATKBURSTRIFLESND,      2,  0},
    {ATKGRENADESND,        46,  0},

    {OPENDOORSND,           3, -1},
    {CLOSEDOORSND,          4, -1},
    {HTECHDOOROPENSND,      5, -1},
    {HTECHDOORCLOSESND,     6, -1},

    {INFORMANTDEATHSND,     7, -1},
    {SCIENTISTHALTSND,     19, -1},
    {SCIENTISTDEATHSND,    20, -1},

    {GOLDSTERNHALTSND,      8, -1},
    {GOLDSTERNLAUGHSND,    24, -1},

    {HALTSND,               9, -1},     // Rent-A-Cop 1st sighting
    {RENTDEATH1SND,        10, -1},     // Rent-A-Cop Death

    {EXPLODE1SND,          11, -1},

    {GGUARDHALTSND,        12, -1},
    {GGUARDDEATHSND,       17, -1},

    {PROHALTSND,           16, -1},
    {PROGUARDDEATHSND,     13, -1},

    {BLUEBOYDEATHSND,      18, -1},
    {BLUEBOYHALTSND,       51, -1},

    {SWATHALTSND,          22, -1},
    {SWATDIESND,           47, -1},

    {SCANHALTSND,          15, -1},
    {SCANDEATHSND,         23, -1},

    {PODHATCHSND,          26, -1},
    {PODHALTSND,           50, -1},
    {PODDEATHSND,          49, -1},

    {ELECTSHOTSND,         27, -1},

    {DOGBOYHALTSND,        14, -1},
    {DOGBOYDEATHSND,       21, -1},
    {ELECARCDAMAGESND,     25, -1},
    {ELECAPPEARSND,        28, -1},
    {ELECDIESND,           29, -1},

    {INFORMDEATH2SND,      39, -1},     // Informant Death #2
    {RENTDEATH2SND,        34, -1},     // Rent-A-Cop Death #2
    {PRODEATH2SND,         42, -1},     // PRO Death #2
    {SWATDEATH2SND,        48, -1},     // SWAT Death #2
    {SCIDEATH2SND,         53, -1},     // Gen. Sci Death #2

    {LIQUIDDIESND,         30, -1},

    {GURNEYSND,            31, -1},
    {GURNEYDEATHSND,       41, -1},

    {WARPINSND,            32, -1},
    {WARPOUTSND,           33, -1},

    {EXPLODE2SND,          35, -1},

    {LCANHALTSND,          36, -1},
    {LCANDEATHSND,         37, -1},

    {RENTDEATH3SND,        38, -1},     // Rent-A-Cop Death #3
    {INFORMDEATH3SND,      40, -1},     // Informant Death #3
    {PRODEATH3SND,         43, -1},     // PRO Death #3
    {SWATDEATH3SND,        52, -1},     // Swat Guard #3
    {SCIDEATH3SND,         54, -1},     // Gen. Sci Death #3

    {LCANBREAKSND,         44, -1},
    {SCANBREAKSND,         45, -1},
    {CLAWATTACKSND,        56, -1},
    {SPITATTACKSND,        55, -1},
    {PUNCHATTACKSND,       57, -1},

    {LASTSOUND}
};


void InitDigiMap (void)
{
    struct digimapstruct *map;

    for (map = &digimap[0]; map->soundname != LASTSOUND; map++)
    {
        if (map->soundname > LASTSOUND)
            continue;    // skip over dummy sounds

        DigiMap[map->soundname] = map->chunk;
        DigiChannel[map->chunk] = map->channel;

        SD_PrepareSound (map->chunk);
    }
}


/*
==========================
=
= ShutdownId
=
= Shuts down all ID_?? managers
=
==========================
*/

void ShutdownId (void)
{
    SD_Shutdown ();
    PM_Shutdown ();
    IN_Shutdown ();
    VW_Shutdown ();
    CA_Shutdown ();
}


/*
==========================
=
= InitGame
=
= Load a few things right away
=
==========================
*/

void InitGame (void)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK) < 0)
        Quit ("Unable to init SDL: %s\n",SDL_GetError());

    ReadConfig ();

    VW_Startup ();
    CA_Startup ();
    IN_Startup ();
    PM_Startup ();
    SD_Startup ();

#ifdef IN_DEVELOPMENT
    //
    // clear monochrome
    //
    VW_ClearScreen (0);
#endif
    InitDigiMap ();

    Init3DRenderer ();
}


/*
==========================
=
= DoMovie
=
==========================
*/

void DoMovie (int movie, SDL_Color *palette)
{
    //StopMusic ();
    SD_StopSound ();

    Movies[movie].palette = palette;

    MOVIE_Play (&Movies[movie]);

    SD_StopSound ();
}


/*
===================
=
= Terminates the program with the appropriate error message
=
===================
*/

void Terminate (const char *func, const char *string, ...)
{
    int     ret;
    va_list vlist;

    if (string)
    {
        va_start (vlist,string);

        if (func)
        {
            snprintf (str,sizeof(str),"%s: %s",func,string);
            vsnprintf (error,sizeof(error),str,vlist);
        }
        else
            vsnprintf (error,sizeof(error),string,vlist);

        va_end (vlist);
    }
    else
        error[0] = '\0';

    ret = *error != '\0';

    //
    // cleanup
    //
    MakeConfigPath (playtemp);
    remove (configpath);

    SD_StopDigitized ();

    if (!ret)
        WriteConfig ();

    ShutdownId ();
    Shutdown3DRenderer ();

    //
    // abnormal exit?
    //
    if (ret)
        Error (error);

    SDL_Quit ();
#ifdef __WUP__
    wup_bstone_quit (ret);
#endif
    exit (ret);
}


/*
=====================
=
= PreDemo
=
=====================
*/

void PreDemo (void)
{
    int       i;
    SDL_Color palette[256];

#ifdef TECH_SUPPORT_VERSION
    fontnumber = 4;
    SetFontColor (0,15 * 3);
    CenterWindow (26,7);
    US_Print (EnterBetaCode);
    VW_UpdateScreen (screen.buffer);
    SD_PlaySound (INFORMDEATH2SND);  // Nooooo!
    IN_UserInput (TickBase * 20);
    SD_StopDigitized ();
#endif
    if (!(gamestate.flags & GS_NOWAIT))
    {
#if !defined(SHAREWARE) && !defined(PLANET_STRIKE)
        //
        // Anti-piracy screen
        //
        VW_ConvertPalette (grsegs[PIRACYPALETTE],palette,lengthof(palette));

        VW_FadePaletteOut (0,255,0,0,25,0);
        VW_DrawPic (0,0,PIRACYPIC);
        VW_FadePaletteIn (0,255,palette,30);

        IN_UserInput (TickBase * 20);

        VW_FadeOut ();
#endif
        //
        // Apogee presents
        //
        SD_StartMusic (APOGFNFM_MUS);

        VW_ConvertPalette (grsegs[APOGEEPALETTE],palette,lengthof(palette));
        VW_FadePaletteOut (0,255,25,29,53,20);
        VW_DrawPic (0,0,APOGEEPIC);
        VW_FadePaletteIn (0,255,palette,30);

        IN_UserInput (TickBase * 6);

        SD_MusicOff ();

        //
        // do a blue flash!
        //
#ifndef ALIENS_OF_GOLD
        VW_FadePaletteOut (0,255,25,29,53,20);
        screen.flags &= ~SC_FADED;
#endif
        VW_FadeOut ();

        //
        // JAM logo intro
        //
        SD_StartMusic (TITLE_LOOP_MUSIC);

        DoMovie (mv_intro,gamepal);

        if (PowerBall)
        {
            for (i = 0; i < 60 && !DebugOk; i++)
            {
                IN_ProcessEvents ();
                VW_WaitVBL (1);

                if (Keyboard[sc_LShift] && Keyboard[sc_RShift])
                {
                    SD_MusicOff ();

                    SD_PlaySound (SHOOTDOORSND);
                    SD_WaitSoundDone ();

                    SD_StopDigitized ();
                    DebugOk = true;

                    SD_StartMusic (TITLE_LOOP_MUSIC);
                }
            }
        }

        //
        // PC-13
        //
        VW_Bar (0,0,screen.basewidth,screen.baseheight - (screen.heightoffset * 2),0x14);
        VW_DrawPic (0,64,PC13PIC);
        VW_FadeIn ();

        IN_UserInput (TickBase * 2);

        //
        // do a red flash!
        //
#ifndef ALIENS_OF_GOLD
        VW_FadePaletteOut (0,255,39,0,0,20);
        screen.flags &= ~SC_FADED;
#endif
        VW_FadeOut ();
    }
}


/*
=====================
=
= DemoLoop
=
=====================
*/

void DemoLoop (void)
{
#ifdef DEMOS_ENABLED
    int       LastDemo = 0;
#endif
    bool      breakit;
    SDL_Color titlepal[256];

    while (1)
    {
        playstate = ex_title;

        VW_FadeOut ();

        while (!(gamestate.flags & GS_NOWAIT))
        {
            //
            // start music when coming from menu
            //
            if (!SD_MusicPlaying())
                SD_StartMusic (TITLE_LOOP_MUSIC);

            //
            // title page
            //
#ifndef SKIP_TITLE_AND_CREDITS
            breakit = false;
#ifdef ALIENS_OF_GOLD
            memcpy (titlepal,gamepal,sizeof(gamepal));
            VW_DrawPic (0,0,TITLEPIC);

            PrintX = WindowX = 290;
            PrintY = WindowY = 5;
            WindowW = 29;
            WindowH = 10;
#else
            VW_ConvertPalette (grsegs[TITLEPALETTE],titlepal,lengthof(titlepal));
            VW_DrawPic (0,0,TITLE1PIC);

            PrintX = WindowX = 270;
            PrintY = WindowY = 179;
            WindowW = 29;
            WindowH = 8;
#endif
            VW_Bar (WindowX,WindowY - 1,WindowW,WindowH,VERSION_TEXT_BKCOLOR);

            fontnumber = 2;

            SetFontColor (VERSION_TEXT_COLOR,VERSION_TEXT_BKCOLOR);
            US_Print (_VERSION_);

            VW_FadePaletteIn (0,255,titlepal,30);

            if (IN_UserInput(TickBase * 6))
                breakit = true;
#ifdef PLANET_STRIKE
            //
            // draw title screen 2 with warnings and copyrights
            //
            // KS: Congrats! You made this screen almost as annoying as the ones in modern games! ^^+
            //
            VW_DrawPic (0,0,TITLE2PIC);
            fontnumber = 2;
            PrintX = WindowX = 270;
            PrintY = WindowY = 179;
            WindowW = 29;
            WindowH = 8;
            VW_Bar (WindowX,WindowY - 1,WindowW,WindowH,VERSION_TEXT_BKCOLOR);
            SetFontColor (VERSION_TEXT_COLOR,VERSION_TEXT_BKCOLOR);
            US_Print (_VERSION_);

            //
            // fizzle whole screen incase of any last minute changes needed
            // on title intro
            //
            // KS: change it to be abortable? heh heh
            //
            VW_FizzleFade (0,0,screen.basewidth,screen.baseheight,70,false);

            IN_UserInput (TickBase * 2);

            if (breakit || IN_UserInput(TickBase * 6))
                break;
#else
            if (breakit)
                break;
#endif
            VW_FadeOut ();

            //
            // credits page
            //
            DrawCreditsPage ();

            VW_FadeIn ();

            if (IN_UserInput(TickBase * 6))
                break;

            VW_FadeOut ();
#endif

            //
            // demo
            //
#ifdef DEMOS_ENABLED
            if (!param_demorecord)
                PlayDemo (LastDemo++ % NUMDEMOS);

            if (playstate == ex_abort)
                break;
            else
            {
                //
                // start music when coming from menu
                //
                if (!SD_MusicPlaying())
                    SD_StartMusic (TITLE_LOOP_MUSIC);
            }
#endif
            //
            // high scores
            //
#ifndef SKIP_TITLE_AND_CREDITS
            VW_DrawPic (0,0,BACKGROUND_SCREENPIC);
            DrawHighScores ();

            VW_FadeIn ();

            if (IN_UserInput(TickBase * 9))
                break;

            VW_FadeOut ();
#endif
        }

        VW_FadeOut ();
#ifdef DEMOS_EXTERN
        if (param_demorecord)
            RecordDemo ();
        else
#endif
        {
#if defined(IN_DEVELOPMENT) || defined(TECH_SUPPORT_VERSION)
            if (gamestate.flags & GS_QUICKRUN)
            {
                ReadGameNames ();
                NewGame (gd_medium,gamestate.episode);
            }
            else
#endif
                ControlPanel (sc_None);
        }

        if (startgame || loadedgame)
            GameLoop ();
    }
}


/*
=====================
=
= DrawCreditsPage
=
=====================
*/

void DrawCreditsPage (void)
{
    PresenterInfo pi;

    VW_DrawPic (0,0,BACKGROUND_SCREENPIC);

    memset (&pi,0,sizeof(pi));

    pi.flags = TPF_CACHE_NO_GFX;
    pi.xl = 38;
    pi.yl = 28;
    pi.xh = 281;
    pi.yh = 170;
    pi.bgcolor = 2;
    pi.ltcolor = BORDER_HI_COLOR;
    fontcolor = BORDER_TEXT_COLOR;
    pi.shcolor = pi.dkcolor = 0;
    pi.fontnumber = fontnumber;

#ifdef ID_CACHE_CREDITS
    TP_LoadScript (NULL,&pi,CREDITSTEXT);
#else
    TP_LoadScript ("CREDITS.TXT",&pi,0);
#endif
    TP_Presenter (&pi);
}


/*
=====================
=
= CheckParameters
=
=====================
*/

void CheckParameters (int argc, char *argv[])
{
    const char *header = "Blake4SDL v1.2\n"
                         "Original Blake Stone by JAM Productions\n"
                         "Usage: Blake4SDL [options]\n"
                         "See Options.txt for help\n\n";
    const char *cinfo =
#ifdef ALIENS_OF_GOLD
                        "BLAKE STONE: Aliens of Gold\n"
#else
                        "Planet Strike\n"
#endif
                        "Copyright (c) 1993 - JAM Productions, Inc.\n"
                        "All rights reserved.\n";

    int    i;
    size_t len;
    char   *arg,*helpstr;

    param_samplerate = 44100;
    param_audiobuffer = 2048;

    error[0] = '\0';
    str[0] = '\0';

    for (i = 1; i < argc; i++)
    {
        if (*error || *str)
            break;

        arg = argv[i];

        if (!strcmp(arg,"--q"))
            gamestate.flags |= GS_QUICKRUN;
        else if (!strcmp(arg,"--nowait"))
            gamestate.flags |= GS_NOWAIT;
#if defined(IN_DEVELOPMENT) || defined(TECH_SUPPORT_VERSION)
        else if (!strcmp(arg,"--l"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The l option is missing the level argument!");
            else
            {
                gamestate.flags |= GS_STARTLEVEL;
                starting_level = atoi(argv[i]);
            }
        }
        else if (!strcmp(arg,"--e"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The e option is missing the level argument!");
            else
            {
                gamestate.flags |= GS_STARTLEVEL;
                starting_episode = atoi(argv[i]) - 1;
            }
        }
        else if (!strcmp(arg,"--d"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The d option is missing the difficulty argument!");
            else
            {
                gamestate.flags |= GS_STARTLEVEL;
                starting_difficulty = atoi(argv[i]) - 1;
            }
        }
#endif
        else if (!strcmp(arg,"--version"))
            snprintf (str,sizeof(str),"%s\nVersion: %s\nCompile date: %s\n\n",cinfo,_VERSION_,__DATE__);
#ifdef DEMOS_EXTERN
        else if (!strcmp(arg,"--recdemo"))
            param_demorecord = true;
#endif
        else if (!strcmp(arg,"--tics"))
            gamestate.flags |= GS_TICS_FOR_SCORE;
        else if (!strcmp(arg,"--powerball"))
#ifdef IN_DEVELOPMENT
            DebugOk = true;
#else
            PowerBall = true;
#endif
        else if (!strcmp(arg,"--music"))
            gamestate.flags |= GS_MUSIC_TEST;
#ifdef ALIENS_OF_GOLD
        else if (!strcmp(arg,"--radar"))
            gamestate.flags |= GS_SHOW_OVERHEAD;
#endif
        else if (!strcmp(arg,"--windowed"))
            param_windowed = true;
        else if (!strcmp(arg,"--res"))
        {
            if (i + 2 >= argc || !isdigit(*argv[i + 1]) || !isdigit(*argv[i + 2]))
                snprintf (error,sizeof(error),"The res option needs the width and/or the height argument!");
            else
            {
                screen.width = atoi(argv[++i]);
                screen.height = atoi(argv[++i]);
                screen.scale = screen.width / 320;

                if ((screen.width % 320) || (screen.height != 200 * screen.scale && screen.height != 240 * screen.scale))
                    snprintf (error,sizeof(error),"Screen size must be a multiple of 320x200 or 320x240!");
            }
        }
        else if (!strcmp(arg,"--extravbls"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The extravbls option is missing the vbls argument!");
            else
            {
                extravbls = atoi(argv[i]);

                if (extravbls < 0)
                    extravbls = -extravbls;
                else if (extravbls > 8)
                    snprintf (error,sizeof(error),"Maximum extravbls value is 8!");
            }
        }
        else if (!strcmp(arg,"--joystick"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The joystick option is missing the index argument!");
            else
                param_joystickindex = atoi(argv[i]);
        }
        else if (!strcmp(arg,"--joystickhat"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The joystickhat option is missing the index argument!");
            else
                param_joystickhat = atoi(argv[i]);
        }
        else if (!strcmp(arg,"--samplerate"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The samplerate option is missing the rate argument!");
            else
            {
                param_samplerate = atoi(argv[i]);

                if (param_samplerate < 7042 || param_samplerate > 44100)
                    snprintf (error,sizeof(error),"The samplerate must be between 7042 and 44100!");
            }
        }
        else if (!strcmp(arg,"--audiobuffer"))
        {
            i++;

            if (i >= argc || !isdigit(*argv[i]))
                snprintf (error,sizeof(error),"The audiobuffer option is missing the size argument!");
            else
                param_audiobuffer = atoi(argv[i]);
        }
        else if (!strcmp(arg,"--configpath"))
        {
            if (++i >= argc)
                snprintf (error,sizeof(error),"The configpath option is missing the path argument!");
            else
            {
                len = strlen(argv[i]);

                if (len + 1 > GetMaxPathLen())
                    snprintf (error,sizeof(error),"The config directory path is too long!");

                if (argv[i][len - 1] != DIR_SEPARATOR)
                    len = snprintf(configpath,sizeof(configpath),"%s%c",argv[i],DIR_SEPARATOR);
                else
                    len = snprintf(configpath,sizeof(configpath),"%s",argv[i]);

                configpathlen = len;
            }
        }
        else
            snprintf (error,sizeof(error),"Invalid parameter(s)!");
    }

    if (*error || *str)
    {
        if (*error)
        {
            len = strlen(header) + strlen(error) + 1;
            helpstr = SafeMalloc(len);

            snprintf (helpstr,len,"%s%s",header,error);

            Error (helpstr);
        }
        else
        {
            len = strlen(header) + strlen(str) + 1;
            helpstr = SafeMalloc(len);

            snprintf (helpstr,len,"%s%s",header,str);

            Help (helpstr);
        }

        SafeFree (helpstr);

        exit (*error != '\0');
    }
}


/*
==========================
=
= MakeConfigPath
=
==========================
*/

void MakeConfigPath (const char *filename)
{
    size_t len;

    len = strlen(filename) + 1;

    if (len + configpathlen > sizeof(configpath))
        Quit ("The file name \"%s\" is too long!",filename);

    snprintf (&configpath[configpathlen],len,"%s",filename);
}


/*
==========================
=
= main
=
==========================
*/

#ifdef __WUP__
int bstone_main (int argc, char *argv[])
#else
int main (int argc, char *argv[])
#endif
{
    CheckParameters (argc,argv);

    InitConfigPath ();

    MakeConfigPath (playtemp);
    remove (configpath);

    CheckForEpisodes ();

    InitGame ();

    PreDemo ();

    DemoLoop ();

    Quit (NULL);

    return 0;
}
