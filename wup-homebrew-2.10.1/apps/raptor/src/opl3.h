#ifndef WUP_OPL3_H
#define WUP_OPL3_H

#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "dbopl.h"
#ifdef __cplusplus
}
#endif

typedef struct {
    Chip chip;
    int  inited;
} opl3_chip;

void OPL3_Reset(opl3_chip *chip, uint32_t samplerate);
void OPL3_WriteReg(opl3_chip *chip, uint16_t reg, uint8_t v);
void OPL3_WriteRegBuffered(opl3_chip *chip, uint16_t reg, uint8_t v);
void OPL3_GenerateStream(opl3_chip *chip, int16_t *sndptr, uint32_t numsamples);

#endif
