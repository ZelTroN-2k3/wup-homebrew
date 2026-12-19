/* opl.c (Wii U GamePad integer DBOPL wrapper for OpenTyrian):
 *  Replaces the slow double-precision adlibemu.c with 100% integer DOSBox DBOPL (~20x faster on ARM9). */
#include "opl.h"
#include "dbopl.h"

static Chip tyrian_opl_chip;
static int tyrian_opl_ready = 0;

void adlib_init(Bit32u samplerate) {
    DBOPL_InitTables();
    Chip__Chip(&tyrian_opl_chip);
    Chip__Setup(&tyrian_opl_chip, samplerate ? samplerate : 24000u);
    tyrian_opl_ready = 1;
}

void adlib_write(Bitu idx, Bit8u val) {
    if (!tyrian_opl_ready) return;
    Chip__WriteReg(&tyrian_opl_chip, (Bit32u)idx, val);
}

void adlib_getsample(Bit16s *sndptr, Bits numsamples) {
    if (!tyrian_opl_ready || numsamples <= 0) {
        for (Bits i = 0; i < numsamples; i++) sndptr[i] = 0;
        return;
    }
    static Bit32s buf[512];
    Bits done = 0;
    while (done < numsamples) {
        Bits n = numsamples - done;
        if (n > 512) n = 512;
        Chip__GenerateBlock2(&tyrian_opl_chip, (Bitu)n, buf);
        for (Bits i = 0; i < n; i++) {
            Bit32s s = buf[i];
            if (s > 32767) s = 32767;
            else if (s < -32768) s = -32768;
            sndptr[done + i] = (Bit16s)s;
        }
        done += n;
    }
}

Bitu adlib_reg_read(Bitu port) { (void)port; return 0; }
void adlib_write_index(Bitu port, Bit8u val) { (void)port; (void)val; }
