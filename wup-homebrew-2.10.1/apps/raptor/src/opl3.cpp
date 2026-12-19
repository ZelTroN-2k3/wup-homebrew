/* opl3.cpp: Fast integer DBOPL (OPL2) backend implementing Raptor's OPL3_* API. */
#include <string.h>
#include "opl3.h"

static int32_t opl_tmp[512];

void OPL3_Reset(opl3_chip *c, uint32_t samplerate) {
    if (!c) return;
    DBOPL_InitTables();
    Chip__Chip(&c->chip);
    Chip__Setup(&c->chip, samplerate ? samplerate : 16000u);
    Chip__WriteReg(&c->chip, 0x01, 0x20);
    c->inited = 1;
}

void OPL3_WriteReg(opl3_chip *c, uint16_t reg, uint8_t v) {
    if (!c || !c->inited) return;
    /* Ignore OPL3 bank-2 writes (0x100+) since we run pure fast 9-voice OPL2 */
    if (reg >= 0x100) return;
    Chip__WriteReg(&c->chip, (Bit32u)reg, (Bit8u)v);
}

void OPL3_WriteRegBuffered(opl3_chip *c, uint16_t reg, uint8_t v) {
    OPL3_WriteReg(c, reg, v);
}

void OPL3_GenerateStream(opl3_chip *c, int16_t *sndptr, uint32_t numsamples) {
    if (!c || !c->inited || !sndptr || !numsamples) return;
    while (numsamples > 0) {
        uint32_t chunk = (numsamples > 512u) ? 512u : numsamples;
        Chip__GenerateBlock2(&c->chip, (Bitu)chunk, opl_tmp);
        for (uint32_t i = 0; i < chunk; i++) {
            int32_t s = opl_tmp[i] >> 1;
            if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
            *sndptr++ = (int16_t)s;
            *sndptr++ = (int16_t)s;
        }
        numsamples -= chunk;
    }
}
