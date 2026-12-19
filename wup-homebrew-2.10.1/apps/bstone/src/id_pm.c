/* id_pm.c: Streaming LRU page cache for Blake Stone VSWAP.BS1 on Wii U GamePad.
 * Avoids allocating 2 MB for the entire VSWAP file; caches 80 x 4 KB pages (320 KB)
 * in RAM and reads pages on demand directly from bs1data.pak via wup_vfs_read_vswap(). */
#include "3d_def.h"

#define PM_CACHE_SLOTS 64

word ChunksInFile = 0;
word PMSpriteStart = 0;
word PMSoundStart = 0;

bool PMSoundInfoPagePadded = false;

word *pageLengths = NULL;
byte *PMPageData = NULL;
byte **PMPages = NULL;

const char *pagefilename = "vswap"EXT;
int FileUsed = 1;

static uint32_t *pageOffsets = NULL;
static uint32_t  vswap_filesize = 0;

static byte     *pm_pool = NULL;
static int       pm_slot_page[PM_CACHE_SLOTS];
static uint32_t  pm_slot_lru[PM_CACHE_SLOTS];
static uint32_t  pm_lru_clock = 1;

void PM_Startup(void)
{
    uint32_t hdr_size;
    vswap_filesize = (uint32_t)wup_vfs_vswap_size();
    if (vswap_filesize < 16)
        Quit("VSWAP.BS1 introuvable dans bs1data.pak !");

    word hdr[3];
    if (wup_vfs_read_vswap(0, hdr, 6) != 6)
        Quit("Erreur lecture entete VSWAP.BS1 !");

    ChunksInFile  = hdr[0];
    PMSpriteStart = hdr[1];
    PMSoundStart  = hdr[2];

    pageOffsets = SafeMalloc((ChunksInFile + 1) * sizeof(*pageOffsets));
    pageLengths = SafeMalloc(ChunksInFile * sizeof(*pageLengths));

    hdr_size = 6u;
    if (wup_vfs_read_vswap(hdr_size, pageOffsets, ChunksInFile * 4u) != ChunksInFile * 4u)
        Quit("Erreur lecture offsets VSWAP.BS1 !");
    hdr_size += ChunksInFile * 4u;
    if (wup_vfs_read_vswap(hdr_size, pageLengths, ChunksInFile * 2u) != ChunksInFile * 2u)
        Quit("Erreur lecture tailles VSWAP.BS1 !");

    pageOffsets[ChunksInFile] = vswap_filesize;

    pm_pool = SafeMalloc((size_t)PM_CACHE_SLOTS * 4096u);
    for (int i = 0; i < PM_CACHE_SLOTS; i++) {
        pm_slot_page[i] = -1;
        pm_slot_lru[i]  = 0;
    }
    pm_lru_clock = 1;
}

void PM_Shutdown(void)
{
    SafeFree(pm_pool);
    SafeFree(pageLengths);
    SafeFree(pageOffsets);
    SafeFree(PMPages);
    SafeFree(PMPageData);
}

uint32_t PM_GetPageSize(int page)
{
    if (page < 0 || page >= ChunksInFile || !pageOffsets)
        return 0;
    if (!pageOffsets[page])
        return 0;
    if (page + 1 < ChunksInFile && pageOffsets[page + 1] > pageOffsets[page])
        return pageOffsets[page + 1] - pageOffsets[page];
    return pageLengths[page];
}

byte *PM_GetPage(int page)
{
    if (page < 0 || page >= ChunksInFile || !pm_pool || !pageOffsets)
        return pm_pool;

    for (int i = 0; i < PM_CACHE_SLOTS; i++) {
        if (pm_slot_page[i] == page) {
            pm_slot_lru[i] = pm_lru_clock++;
            return pm_pool + (size_t)i * 4096u;
        }
    }

    int victim = 0;
    uint32_t oldest = pm_slot_lru[0];
    for (int i = 1; i < PM_CACHE_SLOTS; i++) {
        if (pm_slot_page[i] < 0) { victim = i; break; }
        if (pm_slot_lru[i] < oldest) { oldest = pm_slot_lru[i]; victim = i; }
    }

    byte *dst = pm_pool + (size_t)victim * 4096u;
    uint32_t off = pageOffsets[page];
    uint32_t sz  = pageLengths[page];
    if (sz > 4096u) sz = 4096u;
    if (off && sz) {
        wup_vfs_read_vswap(off, dst, sz);
        if (sz < 4096u) memset(dst + sz, 0, 4096u - sz);
    } else {
        memset(dst, 0, 4096u);
    }

    pm_slot_page[victim] = page;
    pm_slot_lru[victim]  = pm_lru_clock++;
    return dst;
}

byte *PM_GetPageEnd(void)
{
    return pm_pool + (size_t)PM_CACHE_SLOTS * 4096u;
}

/* Read contiguous multi-page digitized sound data straight from VSWAP.BS1 */
uint32_t PM_ReadSoundBytes(int start_page, uint32_t want_len, byte *dst)
{
    if (!pageOffsets || !dst || want_len == 0) return 0;
    uint32_t got = 0;
    int p = PMSoundStart + start_page;
    while (got < want_len && p < ChunksInFile - 1) {
        uint32_t off = pageOffsets[p];
        uint32_t psz = PM_GetPageSize(p);
        if (!off || !psz) break;
        uint32_t take = want_len - got;
        if (take > psz) take = psz;
        wup_vfs_read_vswap(off, dst + got, take);
        got += take;
        p++;
    }
    return got;
}
