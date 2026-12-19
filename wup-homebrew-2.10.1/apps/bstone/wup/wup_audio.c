/* wup_audio.c: Native 48 kHz stereo audio engine for Blake Stone (Shareware .BS1).
 *  - Authentic OPL2 (integer dbopl) IMF music (700 Hz) + AdLib SFX (140 Hz)
 *  - 4-channel 8-bit digitized VSWAP.BS1 SFX (7042 Hz, stereo panning, rumble)
 *  - Synthesizes at 16 kHz and 3x-upsamples to 48 kHz stereo on a dedicated libwup thread. */
#include "wup.h"
#include "dbopl.h"
#undef bool
#undef true
#undef false
#include "3d_def.h"

extern uint32_t PM_ReadSoundBytes(int start_page, uint32_t want_len, byte *dst);
extern byte    *CA_LoadMusicChunk(int achunk, int *out_len);

#define WUP_SYNTH_RATE   16000
#define WUP_SLICE_SRC    160     /* 10 ms at 16 kHz */
#define WUP_SLICE_OUT    480     /* 10 ms at 48 kHz (exact 3x upsample) */
#define ORIGSAMPLERATE   7042
#define NUM_DIGI_VOICES  4
#define MAX_DIGI_BYTES   24576   /* Largest BS1 digi sound is 22,828 bytes */

/* Exported globals expected by Blake4SDL */
globalsound_t channelSoundPos[MIX_CHANNELS];
bool          sqActive = false;
bool          SoundPositioned = false;
int           SoundMode = sdm_Off;
int           DigiMode = sds_Off;
int           MusicMode = smm_Off;
int           NumDigi = 0;
int16_t       DigiMap[LASTSOUND];
int8_t       *DigiChannel = NULL;
digiinfo     *DigiList = NULL;

static bool   SD_Started = false;
static int    SoundNumber = 0;
static int    SoundPriority = 0;
static int    LeftPosition = 0;
static int    RightPosition = 0;

/* Audio thread & sync */
static int audio_thr = -1;
static int audio_sem = -1;
static volatile int audio_running = 0;
static int audio_hw_open = 0;

static void audio_lock(void)   { if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
static void audio_unlock(void) { if (audio_sem > 0) wup_sem_signal(audio_sem); }

/* OPL2 chip + AdLib SFX + IMF sequencer state */
static Chip opl_chip;
static int  opl_inited = 0;

static const byte *alSound = NULL;
static byte        alBlock = 0;
static uint32_t    alLengthLeft = 0;
static int         alSoundTickAcc = 0;

static const word *sqHack = NULL;
static const word *sqHackPtr = NULL;
static int32_t     sqHackLen = 0;
static int32_t     sqHackSeqLen = 0;
static uint32_t    sqHackTime = 0;
static uint32_t    imf_tick_count = 0;
static int         imf_sample_acc = 0;
static int         music_fading = 0;
static int         music_fade_gain = 256;

static void opl_write(uint32_t reg, uint8_t val) {
    if (opl_inited) Chip__WriteReg(&opl_chip, reg, val);
}

static void opl_silence_all(void) {
    for (int i = 0; i < 9; i++) {
        opl_write(0xB0 + i, 0);
        opl_write(0x40 + i, 0x3F);
    }
    for (int i = 0x20; i <= 0xF5; i++) opl_write((uint32_t)i, 0);
    opl_write(0x01, 0x20); /* waveform select enable */
}

static void al_set_inst(const Instrument *inst) {
    opl_write(0x20 + 0, inst->mChar);
    opl_write(0x20 + 3, inst->cChar);
    opl_write(0x40 + 0, inst->mScale);
    opl_write(0x40 + 3, inst->cScale);
    opl_write(0x60 + 0, inst->mAttack);
    opl_write(0x60 + 3, inst->cAttack);
    opl_write(0x80 + 0, inst->mSus);
    opl_write(0x80 + 3, inst->cSus);
    opl_write(0xE0 + 0, inst->mWave);
    opl_write(0xE0 + 3, inst->cWave);
    opl_write(0xC0 + 0, inst->nConn);
}

static void al_stop_locked(void) {
    alSound = NULL;
    alLengthLeft = 0;
    SoundNumber = 0;
    SoundPriority = 0;
    opl_write(0xB0, 0);
}

/* 4-channel 8-bit digitized PCM mixer */
typedef struct {
    volatile int active;
    int          digi_idx;
    byte        *buf;
    uint32_t     length;
    uint32_t     phase;   /* 16.16 fixed point */
    uint32_t     step;    /* 16.16 fixed point */
    volatile int lvol;    /* 0..256 */
    volatile int rvol;    /* 0..256 */
    uint32_t     age;
} digi_voice_t;

static digi_voice_t digi_voices[NUM_DIGI_VOICES];
static uint32_t     digi_age_clock = 1;

static void calc_digi_vol(int leftpos, int rightpos, int *lv, int *rv) {
    if (leftpos < 0) leftpos = 0; else if (leftpos > 15) leftpos = 15;
    if (rightpos < 0) rightpos = 0; else if (rightpos > 15) rightpos = 15;
    /* In Wolf/Blake, 0 = loudest, 15 = quietest */
    *lv = ((15 - leftpos) * 256) / 15;
    *rv = ((15 - rightpos) * 256) / 15;
}

static void trigger_rumble(int sound) {
    switch (sound) {
        case ATKCHARGEDSND:
        case SHOOTSND:         wup_bstone_rumble(35); break;
        case ATKBURSTRIFLESND: wup_bstone_rumble(45); break;
        case ATKIONCANNONSND:  wup_bstone_rumble(65); break;
        case ATKGRENADESND:
        case EXPLODE1SND:
        case EXPLODE2SND:      wup_bstone_rumble(110); break;
        case PLAYERDEATHSND:   wup_bstone_rumble(180); break;
        default: break;
    }
}

/* Advance IMF music at 700 Hz and AdLib SFX at 140 Hz (called under audio_lock) */
static void step_opl_ticks(void) {
    /* 1) IMF music @ 700 Hz */
    if (sqActive && sqHackPtr && sqHackLen > 0) {
        while (sqHackLen >= 4 && sqHackTime <= imf_tick_count) {
            byte reg = (byte)(*sqHackPtr & 0xFF);
            byte val = (byte)((*sqHackPtr >> 8) & 0xFF);
            sqHackPtr++;
            uint16_t delay = *sqHackPtr++;
            sqHackLen -= 4;
            /* Channel 0 is reserved for AdLib SFX while an SFX is playing */
            if (!alSound || (reg != 0xA0 && reg != 0xB0 && reg != 0xC0 &&
                             reg != 0x20 && reg != 0x23 && reg != 0x40 && reg != 0x43 &&
                             reg != 0x60 && reg != 0x63 && reg != 0x80 && reg != 0x83 &&
                             reg != 0xE0 && reg != 0xE3)) {
                opl_write(reg, val);
            }
            sqHackTime = imf_tick_count + delay;
        }
        imf_tick_count++;
        if (sqHackLen < 4) {
            sqHackPtr = sqHack;
            sqHackLen = sqHackSeqLen;
            sqHackTime = 0;
            imf_tick_count = 0;
        }
        if (music_fading) {
            music_fade_gain -= 2;
            if (music_fade_gain <= 0) {
                music_fade_gain = 0;
                music_fading = 0;
                sqActive = false;
                opl_silence_all();
            }
        }
    }

    /* 2) AdLib SFX @ 140 Hz (every 5th 700 Hz tick) */
    alSoundTickAcc++;
    if (alSoundTickAcc >= 5) {
        alSoundTickAcc = 0;
        if (alSound) {
            if (*alSound) {
                opl_write(0xA0, *alSound);
                opl_write(0xB0, alBlock);
            } else {
                opl_write(0xB0, 0);
            }
            alSound++;
            if (--alLengthLeft == 0) {
                al_stop_locked();
            }
        }
    }
}

/* Audio Thread */
static int32_t opl_buf[WUP_SLICE_SRC];
static int16_t mix_l[WUP_SLICE_SRC];
static int16_t mix_r[WUP_SLICE_SRC];
static int16_t out_stereo[WUP_SLICE_OUT * 2];

static void audio_thread_fn(void *arg) {
    (void)arg;
    int16_t prev_l = 0, prev_r = 0;
    const int samples_per_imf_tick = WUP_SYNTH_RATE; /* Bresenham: *700 vs *16000 */

    while (audio_running) {
        if (!audio_hw_open) {
            wup_thread_sleep(10);
            continue;
        }
        if (wup_audio_queued() > 1440 || wup_audio_room() < WUP_SLICE_OUT) {
            wup_thread_sleep(4);
            continue;
        }
        int muted = wup_bstone_is_muted();
        if (muted || (!sqActive && !alSound &&
                      !digi_voices[0].active && !digi_voices[1].active &&
                      !digi_voices[2].active && !digi_voices[3].active)) {
            memset(out_stereo, 0, sizeof out_stereo);
            prev_l = prev_r = 0;
            wup_audio_queue(out_stereo, WUP_SLICE_OUT);
            continue;
        }

        audio_lock();
        /* Render OPL2 chunk-by-chunk across 700 Hz tick boundaries */
        int pos = 0;
        while (pos < WUP_SLICE_SRC) {
            /* Samples until next 700 Hz tick: imf_sample_acc counts in units of 700 */
            int rem = (samples_per_imf_tick - imf_sample_acc + 699) / 700;
            if (rem < 1) rem = 1;
            if (pos + rem > WUP_SLICE_SRC) rem = WUP_SLICE_SRC - pos;
            if (opl_inited && (sqActive || alSound)) {
                Chip__GenerateBlock2(&opl_chip, (Bitu)rem, opl_buf + pos);
            } else {
                memset(opl_buf + pos, 0, (size_t)rem * sizeof(int32_t));
            }
            pos += rem;
            imf_sample_acc += rem * 700;
            while (imf_sample_acc >= samples_per_imf_tick) {
                imf_sample_acc -= samples_per_imf_tick;
                step_opl_ticks();
            }
        }

        /* Mix OPL2 + 4 digitized PCM voices */
        int mg = music_fading ? music_fade_gain : 256;
        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int32_t fm = (opl_buf[i] * mg) >> 8;
            int32_t sl = fm, sr = fm;

            for (int v = 0; v < NUM_DIGI_VOICES; v++) {
                digi_voice_t *dv = &digi_voices[v];
                if (!dv->active) continue;
                uint32_t idx = dv->phase >> 16;
                if (idx >= dv->length) {
                    dv->active = 0;
                    if (dv->digi_idx >= 0 && dv->digi_idx < NumDigi && DigiChannel)
                        DigiChannel[dv->digi_idx] = -1;
                    continue;
                }
                int32_t s = ((int32_t)dv->buf[idx] - 128) * 160;
                sl += (s * dv->lvol) >> 8;
                sr += (s * dv->rvol) >> 8;
                dv->phase += dv->step;
            }
            if (sl > 32767) sl = 32767; else if (sl < -32768) sl = -32768;
            if (sr > 32767) sr = 32767; else if (sr < -32768) sr = -32768;
            mix_l[i] = (int16_t)sl;
            mix_r[i] = (int16_t)sr;
        }
        audio_unlock();

        /* Exact 3x linear upsample 16 kHz -> 48 kHz stereo */
        int16_t *dst = out_stereo;
        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int16_t cl = mix_l[i], cr = mix_r[i];
            int16_t l0 = (int16_t)((prev_l * 2 + cl) / 3);
            int16_t r0 = (int16_t)((prev_r * 2 + cr) / 3);
            int16_t l1 = (int16_t)((prev_l + cl * 2) / 3);
            int16_t r1 = (int16_t)((prev_r + cr * 2) / 3);
            *dst++ = l0; *dst++ = r0;
            *dst++ = l1; *dst++ = r1;
            *dst++ = cl; *dst++ = cr;
            prev_l = cl; prev_r = cr;
        }
        wup_audio_queue(out_stereo, WUP_SLICE_OUT);
    }
}

/* ---------------- Public id_sd.h API ---------------- */
void Delay(int32_t wolfticks) {
    if (wolfticks > 0) SDL_Delay((uint32_t)((wolfticks * 100) / 7));
}

static void setup_digi(void) {
    byte *info = PM_GetPage(ChunksInFile - 1);
    NumDigi = (int)(PM_GetPageSize(ChunksInFile - 1) / 4u);
    if (NumDigi <= 0 || NumDigi > 128) { NumDigi = 0; return; }

    DigiList = SafeMalloc((size_t)NumDigi * sizeof(*DigiList));
    for (int i = 0; i < NumDigi; i++) {
        uint16_t sp = (uint16_t)(info[i * 4 + 0] | (info[i * 4 + 1] << 8));
        uint16_t ln = (uint16_t)(info[i * 4 + 2] | (info[i * 4 + 3] << 8));
        if (sp >= ChunksInFile - 1) { NumDigi = i; break; }
        DigiList[i].startpage = sp;
        DigiList[i].length    = ln;
    }
    DigiChannel = SafeMalloc((size_t)NumDigi * sizeof(*DigiChannel));
    for (int i = 0; i < LASTSOUND; i++) DigiMap[i] = -1;
    for (int i = 0; i < NumDigi; i++) DigiChannel[i] = -1;
}

void SD_Startup(void) {
    if (SD_Started) return;
    memset(channelSoundPos, 0, sizeof channelSoundPos);
    memset(digi_voices, 0, sizeof digi_voices);
    for (int i = 0; i < NUM_DIGI_VOICES; i++) {
        digi_voices[i].buf = SafeMalloc(MAX_DIGI_BYTES);
        digi_voices[i].digi_idx = -1;
    }

    DBOPL_InitTables();
    Chip__Chip(&opl_chip);
    Chip__Setup(&opl_chip, WUP_SYNTH_RATE);
    opl_inited = 1;
    opl_silence_all();

    setup_digi();

    SoundMode = sdm_AdLib;
    MusicMode = smm_AdLib;
    DigiMode  = sds_SoundBlaster;

    if (audio_sem <= 0) audio_sem = wup_sem_new(1, 1);
    if (!audio_hw_open && !wup_bstone_is_muted()) {
        audio_hw_open = (wup_audio_open() == 0) ? 1 : 0;
    }
    if (!audio_running) {
        audio_running = 1;
        audio_thr = wup_thread_start(audio_thread_fn, NULL, 16384, 1);
    }
    SD_Started = true;
}

void SD_Shutdown(void) {
    if (!SD_Started) return;
    audio_running = 0;
    if (audio_thr >= 0) {
        wup_thread_join(audio_thr, 1000);
        audio_thr = -1;
    }
    if (audio_hw_open) {
        wup_audio_close();
        audio_hw_open = 0;
    }
    for (int i = 0; i < NUM_DIGI_VOICES; i++) {
        SafeFree(digi_voices[i].buf);
    }
    SafeFree(DigiChannel);
    SafeFree(DigiList);
    SD_Started = false;
}

int SD_GetChannelForDigi(int which) {
    if (which >= 0 && which < NumDigi && DigiChannel) return DigiChannel[which];
    return -1;
}

void SD_PositionSound(int leftvol, int rightvol) {
    LeftPosition  = leftvol;
    RightPosition = rightvol;
    SoundPositioned = true;
}

void SD_SetPosition(int channel, int leftvol, int rightvol) {
    if (channel < 0 || channel >= NUM_DIGI_VOICES) return;
    int lv, rv;
    calc_digi_vol(leftvol, rightvol, &lv, &rv);
    digi_voices[channel].lvol = lv;
    digi_voices[channel].rvol = rv;
}

void SD_PrepareSound(int which) { (void)which; }

int SD_PlayDigitized(int which, int leftpos, int rightpos) {
    if (DigiMode == sds_Off || which < 0 || which >= NumDigi || !DigiList) return 0;
    uint32_t len = DigiList[which].length;
    if (len == 0) return 0;
    if (len > MAX_DIGI_BYTES) len = MAX_DIGI_BYTES;

    /* Pick a free voice or oldest voice */
    int v = 0;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < NUM_DIGI_VOICES; i++) {
        if (!digi_voices[i].active) { v = i; break; }
        if (digi_voices[i].age < oldest) { oldest = digi_voices[i].age; v = i; }
    }

    int lv, rv;
    calc_digi_vol(leftpos, rightpos, &lv, &rv);

    /* Stop voice before refilling its PCM buffer */
    audio_lock();
    digi_voices[v].active = 0;
    audio_unlock();

    uint32_t got = PM_ReadSoundBytes((int)DigiList[which].startpage, len, digi_voices[v].buf);
    if (got == 0) return 0;

    audio_lock();
    if (digi_voices[v].digi_idx >= 0 && digi_voices[v].digi_idx < NumDigi && DigiChannel)
        DigiChannel[digi_voices[v].digi_idx] = -1;
    digi_voices[v].digi_idx = which;
    digi_voices[v].length   = got;
    digi_voices[v].phase    = 0;
    digi_voices[v].step     = (uint32_t)(((uint64_t)ORIGSAMPLERATE << 16) / (uint32_t)WUP_SYNTH_RATE);
    digi_voices[v].lvol     = lv;
    digi_voices[v].rvol     = rv;
    digi_voices[v].age      = digi_age_clock++;
    digi_voices[v].active   = 1;
    if (DigiChannel) DigiChannel[which] = (int8_t)v;
    audio_unlock();
    return v + 1;
}

void SD_StopDigitized(void) {
    audio_lock();
    for (int i = 0; i < NUM_DIGI_VOICES; i++) {
        digi_voices[i].active = 0;
        digi_voices[i].digi_idx = -1;
    }
    if (DigiChannel) {
        for (int i = 0; i < NumDigi; i++) DigiChannel[i] = -1;
    }
    audio_unlock();
}

int SD_PlaySound(int sound) {
    if (sound < 0 || sound >= LASTSOUND) return 0;
    int lp = SoundPositioned ? LeftPosition : 0;
    int rp = SoundPositioned ? RightPosition : 0;
    SoundPositioned = false;

    trigger_rumble(sound);

    /* Prefer digitized VSWAP sound if mapped */
    if (DigiMode != sds_Off && DigiMap[sound] != -1) {
        return SD_PlayDigitized(DigiMap[sound], lp, rp);
    }

    if (SoundMode == sdm_Off) return 0;
    int chunk = STARTADLIBSOUNDS + sound;
    if (!audiosegs[chunk]) return 0;

    const AdLibSound *s = (const AdLibSound *)audiosegs[chunk];
    if (SoundNumber && s->common.priority < SoundPriority) return 0;

    audio_lock();
    al_stop_locked();
    al_set_inst(&s->inst);
    alBlock = (byte)(((s->block & 7) << 2) | 0x20);
    alSound = s->data;
    alLengthLeft = s->common.length;
    alSoundTickAcc = 0;
    SoundNumber = sound;
    SoundPriority = s->common.priority;
    audio_unlock();
    return 1;
}

void SD_StopSound(void) {
    audio_lock();
    al_stop_locked();
    audio_unlock();
}

int SD_SoundPlaying(void) {
    if (alSound) return SoundNumber ? SoundNumber : 1;
    for (int i = 0; i < NUM_DIGI_VOICES; i++) {
        if (digi_voices[i].active) return 1;
    }
    return 0;
}

void SD_WaitSoundDone(void) {
    uint32_t t0 = SDL_GetTicks();
    while (SD_SoundPlaying() && (SDL_GetTicks() - t0) < 2500u) {
        SDL_Delay(5);
    }
}

void SD_StartMusic(int chunk) {
    SD_ContinueMusic(chunk, 0);
}

void SD_ContinueMusic(int chunk, int startoffs) {
    if (MusicMode == smm_Off) return;
    int achunk = STARTMUSIC + chunk;
    if (achunk < STARTMUSIC || achunk >= NUMSNDCHUNKS) return;

    audio_lock();
    sqActive = false;
    sqHack = NULL;
    sqHackPtr = NULL;
    music_fading = 0;
    music_fade_gain = 256;
    opl_silence_all();
    audio_unlock();

    int len = 0;
    const byte *raw = CA_LoadMusicChunk(achunk, &len);
    if (!raw || len < 4) return;
    const word *data = (const word *)raw;

    audio_lock();
    sqHack = data;
    sqHackSeqLen = len;
    if (startoffs > 0 && startoffs < len) {
        sqHackPtr = (const word *)((const byte *)data + (startoffs & ~3));
        sqHackLen = len - (startoffs & ~3);
    } else {
        sqHackPtr = data;
        sqHackLen = len;
    }
    sqHackTime = 0;
    imf_tick_count = 0;
    imf_sample_acc = 0;
    sqActive = true;
    audio_unlock();
}

void SD_MusicOn(void) {
    audio_lock();
    if (sqHack) sqActive = true;
    audio_unlock();
}

int SD_MusicOff(void) {
    audio_lock();
    sqActive = false;
    music_fading = 0;
    int off = (sqHack && sqHackPtr) ? (int)((const byte *)sqHackPtr - (const byte *)sqHack) : 0;
    opl_silence_all();
    audio_unlock();
    return off;
}

void SD_FadeOutMusic(void) {
    if (!sqActive) return;
    audio_lock();
    music_fading = 1;
    audio_unlock();
}

bool SD_MusicPlaying(void) {
    return sqActive;
}

void SD_SetSoundMode(int mode) {
    SD_StopSound();
    SoundMode = mode;
}

void SD_SetMusicMode(int mode) {
    if (mode == smm_Off) SD_MusicOff();
    MusicMode = mode;
}

void SD_SetDigiDevice(int mode) {
    if (mode == sds_Off) SD_StopDigitized();
    DigiMode = mode;
}
