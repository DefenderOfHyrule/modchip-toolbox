#include <string.h>
#include "picofly_image.h"

#define UF2_MAGIC0          0x0A324655u
#define UF2_MAGIC1          0x9E5D5157u
#define UF2_MAGIC_END       0x0AB16F30u
#define UF2_FLAG_NOT_MAIN   0x00000001u
#define UF2_FLAG_CONTAINER  0x00001000u
#define UF2_FLAG_FAMILY     0x00002000u
#define UF2_FAMILY_RP2040   0xE48BFF56u
#define XIP_BASE_ADDR       0x10000000u
#define PAGE_SZ             256u
#define PAGES               (PF_IMAGE_MAX / PAGE_SZ)

int pf_uf2_to_image(const uint8_t *uf2, uint32_t uf2_size,
                    uint8_t *img, uint32_t *img_size, const char **err)
{
    uint8_t seen[PAGES / 8];
    uint32_t nblocks, max_page = 0, i;

    memset(seen, 0, sizeof(seen));

    if (!uf2_size || (uf2_size % 512u)) {
        *err = "not a UF2 file (size is not a multiple of 512)";
        return 1;
    }
    nblocks = uf2_size / 512u;
    memset(img, 0xFF, PF_IMAGE_MAX);

    for (i = 0; i < nblocks; i++) {
        const uint8_t *b = uf2 + (size_t)i * 512u;
        uint32_t flags = pf_rd32(b + 8), addr = pf_rd32(b + 12), len = pf_rd32(b + 16);
        uint32_t total = pf_rd32(b + 24), fam = pf_rd32(b + 28);

        if (pf_rd32(b) != UF2_MAGIC0 || pf_rd32(b + 4) != UF2_MAGIC1 || pf_rd32(b + 508) != UF2_MAGIC_END) {
            *err = "bad UF2 block magic";
            return 1;
        }
        if (flags & (UF2_FLAG_NOT_MAIN | UF2_FLAG_CONTAINER)) {
            *err = "UF2 contains non-flash or file container blocks";
            return 1;
        }
        if ((flags & UF2_FLAG_FAMILY) && fam != UF2_FAMILY_RP2040) {
            *err = "UF2 family is not RP2040";
            return 1;
        }
        if (total != nblocks) {
            *err = "UF2 block count mismatch";
            return 1;
        }
        if (len != PAGE_SZ || (addr % PAGE_SZ)) {
            *err = "UF2 block is not a 256 byte aligned page";
            return 1;
        }
        if (addr < XIP_BASE_ADDR || addr - XIP_BASE_ADDR >= PF_IMAGE_MAX) {
            *err = "UF2 writes outside 0x10000000-0x10047FFF";
            return 1;
        }
        uint32_t page = (addr - XIP_BASE_ADDR) / PAGE_SZ;
        if (seen[page / 8] & (1u << (page % 8))) {
            *err = "UF2 contains a duplicate block";
            return 1;
        }
        seen[page / 8] |= (uint8_t)(1u << (page % 8));
        if (page > max_page)
            max_page = page;
        memcpy(img + (size_t)page * PAGE_SZ, b + 32, PAGE_SZ);
    }

    for (i = 0; i <= max_page; i++) {
        if (!(seen[i / 8] & (1u << (i % 8)))) {
            *err = "UF2 has a gap - expected a contiguous image from 0x10000000";
            return 1;
        }
    }

    uint32_t size = (max_page + 1u) * PAGE_SZ;
    size = (size + PF_FLASH_SECTOR_SZ - 1u) & ~(PF_FLASH_SECTOR_SZ - 1u);
    *img_size = size;
    return 0;
}

const char *pf_err_str(int code)
{
    switch (code) {
    case PF_OK:         return "ok";
    case PF_E_JOB:      return "job header invalid";
    case PF_E_READ:     return "read failed";
    case PF_E_IMGCRC:   return "image CRC mismatch";
    case PF_E_BOOT2:    return "busk boot2/vector table invalid (not a full image starting with busk?)";
    case PF_E_SLOT:     return "slot 0 firmware header/CRC invalid (image too small or corrupt)";
    case PF_E_VERIFY:   return "verify failed";
    default:            return "internal error";
    }
}

void pf_job_build(pf_job *j, const uint8_t *img, uint32_t img_size)
{
    memset(j, 0, sizeof(*j));
    j->image_sector = PF_STAGE_IMAGE_SECTOR;
    j->image_size = img_size;
    j->image_crc = pf_crc32_update(0, img, img_size);
    pf_job_finalize(j);
}

int pf_flasher_check(const uint8_t *fw, uint32_t fw_size, const char **err)
{
    uint32_t size, i;

    if (fw_size < 8u + 256u) {
        *err = "flasher.bin is too small";
        return 1;
    }
    size = pf_rd32(fw);
    if (size + 8u != fw_size) {
        *err = "flasher.bin size field does not match the file";
        return 1;
    }
    if (pf_crc32_update(0, fw + 8, size) != pf_rd32(fw + 4)) {
        *err = "flasher.bin CRC mismatch";
        return 1;
    }
    if ((fw_size + 511u) / 512u > PF_STAGE_FLASHER_MAXSEC) {
        *err = "flasher.bin does not fit a firmware slot";
        return 1;
    }
    for (i = 8; i + PF_FLASHER_TAG_LEN <= fw_size; i++) {
        if (fw[i] == (uint8_t)PF_FLASHER_TAG[0] && !memcmp(fw + i, PF_FLASHER_TAG, PF_FLASHER_TAG_LEN))
            return 0;
    }
    *err = "this is not the flasher (tag missing) - build usk/flasher";
    return 1;
}
