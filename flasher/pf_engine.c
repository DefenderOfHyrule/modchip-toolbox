#include <string.h>
#include "pf_engine.h"

static int all_ff(const uint8_t *p, uint32_t n)
{
    while (n--)
        if (*p++ != 0xFF)
            return 0;
    return 1;
}

static int flash_one(const pf_job *job, const pf_io *io, uint8_t *buf, uint32_t s)
{
    const uint32_t off = s * PF_FLASH_SECTOR_SZ;

    for (uint32_t k = 0; k < 8; k++)
        if (io->read_sector(io->ctx, job->image_sector + s * 8u + k, buf + k * 512u))
            return PF_E_READ;

    if (memcmp(io->flash_ptr(io->ctx, off), buf, PF_FLASH_SECTOR_SZ) == 0)
        return PF_OK;

    int e = io->erase(io->ctx, off);
    if (e)
        return e;
    if (!all_ff(buf, PF_FLASH_SECTOR_SZ)) {
        e = io->program(io->ctx, off, buf, PF_FLASH_SECTOR_SZ);
        if (e)
            return e;
    }
    if (memcmp(io->flash_ptr(io->ctx, off), buf, PF_FLASH_SECTOR_SZ) != 0)
        return PF_E_VERIFY;
    return PF_OK;
}

int pf_run(const pf_job *job, const pf_io *io, uint8_t *work)
{
    uint8_t *sec = work + PF_FLASH_SECTOR_SZ;
    int e = pf_job_check(job);
    if (e)
        return e;

    if (io->phase)
        io->phase(io->ctx, PF_PHASE_VALIDATE);
    pf_val v;
    pf_val_init(&v, job->image_size);
    for (uint32_t i = 0; i < v.sectors; i++) {
        if (io->read_sector(io->ctx, job->image_sector + i, sec))
            return PF_E_READ;
        e = pf_val_feed(&v, i, sec);
        if (e)
            return e;
    }
    e = pf_val_finish(&v, job->image_crc);
    if (e)
        return e;

    if (io->phase)
        io->phase(io->ctx, PF_PHASE_FLASH);
    const uint32_t n = job->image_size / PF_FLASH_SECTOR_SZ;
    for (uint32_t k = 0; k < n; k++) {
        e = flash_one(job, io, work, pf_flash_order(k, n));
        if (e)
            return e;
    }
    return PF_OK;
}
