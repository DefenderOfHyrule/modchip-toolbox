#ifndef PF_ENGINE_H
#define PF_ENGINE_H

#include "pf_common.h"

typedef struct pf_io {
    void *ctx;
    int (*read_sector)(void *ctx, uint32_t lba, uint8_t *dst);
    const uint8_t *(*flash_ptr)(void *ctx, uint32_t off);
    int (*erase)(void *ctx, uint32_t off);
    int (*program)(void *ctx, uint32_t off, const uint8_t *src, uint32_t len);
    void (*phase)(void *ctx, int phase);
} pf_io;

#define PF_PHASE_VALIDATE 1
#define PF_PHASE_FLASH    2

#define PF_WORK_SIZE (PF_FLASH_SECTOR_SZ + 512u)

int pf_run(const pf_job *job, const pf_io *io, uint8_t *work);

#endif
