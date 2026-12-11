#include <string.h>
#include "pf_common.h"

uint32_t pf_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t pf_crc32_update(uint32_t crc, const void *buf, size_t len)
{
    static const uint32_t t[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t c = ~crc;
    while (len--) {
        c ^= *p++;
        c = t[c & 0xF] ^ (c >> 4);
        c = t[c & 0xF] ^ (c >> 4);
    }
    return ~c;
}

uint32_t pf_boot2_crc(const uint8_t *first252)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < 252; i++) {
        crc ^= (uint32_t)first252[i] << 24;
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : (crc << 1);
    }
    return crc;
}

void pf_job_finalize(pf_job *j)
{
    j->magic = PF_JOB_MAGIC;
    j->version = PF_JOB_VERSION;
    j->header_crc = pf_crc32_update(0, j, sizeof(*j) - 4);
}

int pf_job_check(const pf_job *j)
{
    if (j->magic != PF_JOB_MAGIC || j->version != PF_JOB_VERSION)
        return PF_E_JOB;
    if (j->header_crc != pf_crc32_update(0, j, sizeof(*j) - 4))
        return PF_E_JOB;
    if ((j->image_size % PF_FLASH_SECTOR_SZ) != 0 ||
        j->image_size < PF_IMAGE_MIN || j->image_size > PF_IMAGE_MAX)
        return PF_E_JOB;
    if (j->image_sector > 0x1F80u || j->image_sector + j->image_size / 512u > 0x1F80u)
        return PF_E_JOB;
    return PF_OK;
}

void pf_val_init(pf_val *v, uint32_t image_size)
{
    memset(v, 0, sizeof(*v));
    v->image_size = image_size;
    v->sectors = image_size / 512u;
}

int pf_val_feed(pf_val *v, uint32_t index, const uint8_t sec[512])
{
    if (index != v->next || index >= v->sectors)
        return PF_E_INTERNAL;
    v->next++;
    v->crc_all = pf_crc32_update(v->crc_all, sec, 512);

    uint32_t base = index * 512u;

    if (index == 0) {
        if (pf_boot2_crc(sec) != pf_rd32(sec + 252))
            return PF_E_BOOT2;
        uint32_t sp = pf_rd32(sec + 0x100), rst = pf_rd32(sec + 0x104);
        if (sp < 0x20000000u || sp > 0x20042000u)
            return PF_E_BOOT2;
        if (!(rst & 1u))
            return PF_E_BOOT2;
        rst &= ~1u;
        if (rst < 0x10000100u || rst >= 0x10000000u + PF_SLOT0_OFF)
            return PF_E_BOOT2;
    }

    if (base == PF_SLOT0_OFF) {
        uint32_t size = pf_rd32(sec), crc = pf_rd32(sec + 4);
        if (size == 0 || size > PF_SLOT_MAX)
            return PF_E_SLOT;
        uint32_t end = PF_SLOT0_OFF + 8u + size;
        if (end > v->image_size || end > PF_SLOT1_OFF)
            return PF_E_SLOT;
        v->slot_size = size;
        v->slot_crc = crc;
        v->slot_end = end;
        v->slot_seen = 1;
        uint32_t n = 512u - 8u;
        if (n > size)
            n = size;
        v->slot_crc_run = pf_crc32_update(0, sec + 8, n);
    } else if (v->slot_seen && base > PF_SLOT0_OFF && base < v->slot_end) {
        uint32_t n = v->slot_end - base;
        if (n > 512u)
            n = 512u;
        v->slot_crc_run = pf_crc32_update(v->slot_crc_run, sec, n);
    }
    return PF_OK;
}

int pf_val_finish(pf_val *v, uint32_t expected_image_crc)
{
    if (v->next != v->sectors)
        return PF_E_INTERNAL;
    if (v->crc_all != expected_image_crc)
        return PF_E_IMGCRC;
    if (!v->slot_seen || v->slot_crc_run != v->slot_crc)
        return PF_E_SLOT;
    return PF_OK;
}

int pf_image_validate(const uint8_t *img, uint32_t size, pf_val *out)
{
    pf_val v;
    if (size % 512u || size < PF_IMAGE_MIN || size > PF_IMAGE_MAX)
        return PF_E_INTERNAL;
    pf_val_init(&v, size);
    for (uint32_t i = 0; i < v.sectors; i++) {
        int e = pf_val_feed(&v, i, img + (size_t)i * 512u);
        if (e)
            return e;
    }
    int e = pf_val_finish(&v, pf_crc32_update(0, img, size));
    if (out)
        *out = v;
    return e;
}

uint32_t pf_flash_order(uint32_t k, uint32_t n)
{
    uint32_t slot_cnt = n - 0x10u;
    if (k < slot_cnt)
        return 0x10u + k;
    k -= slot_cnt;
    if (k < 7u)
        return 8u + k;
    k -= 7u;
    if (k == 0)
        return PF_FUSE_SECTOR;
    k -= 1u;
    if (k < 7u)
        return 1u + k;
    return 0u;
}
