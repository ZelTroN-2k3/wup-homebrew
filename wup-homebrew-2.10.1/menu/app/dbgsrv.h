#pragma once
#include <stdint.h>

typedef enum {
    DBG_UPD_IDLE = 0,
    DBG_UPD_PREPARE,    /* reading & checking flash before writing */
    DBG_UPD_WRITE,      /* writing 4 KB flash sectors */
    DBG_UPD_VERIFY,     /* reading back sectors to verify */
    DBG_UPD_DONE,       /* update completed and verified */
    DBG_UPD_ERROR       /* interrupted or failed */
} dbg_upd_phase_t;

typedef struct {
    dbg_upd_phase_t phase;
    uint32_t done;      /* sectors done in current phase (or total fw count if total == 0) */
    uint32_t total;     /* total sectors in current phase (0 = unknown / generic fw) */
    uint32_t addr;      /* last flash address touched */
    uint32_t seq;       /* incremented on every status change */
} dbg_upd_t;

int dbgsrv_open(void);          /* listen on TCP 28802 */
void dbgsrv_close(void);
void dbgsrv_step(void);         /* run queued commands: call from the menu loop, outside lwIP callbacks */
int dbgsrv_active(void);
uint32_t dbgsrv_commands(void);
const dbg_upd_t *dbgsrv_update(void);
void dbgsrv_update_clear(void);
