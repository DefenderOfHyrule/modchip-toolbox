#ifndef PF_COMMON_H
#define PF_COMMON_H

#include <stdint.h>
#include <stddef.h>

#define PF_FLASH_SECTOR_SZ    4096u
#define PF_SLOT0_OFF          0x10000u
#define PF_SLOT1_OFF          0x48000u
#define PF_SLOT_MAX           0x38000u
#define PF_IMAGE_MAX          PF_SLOT1_OFF
#define PF_IMAGE_MIN          0x11000u
#define PF_FUSE_SECTOR        0xFu

#define PF_STAGE_FLASHER_SECTOR 0x200u
#define PF_STAGE_FLASHER_MAXSEC 0x1C0u
#define PF_STAGE_JOB_SECTOR     0x3C0u
#define PF_STAGE_IMAGE_SECTOR   0x3C1u
#define PF_STAGE_END_SECTOR     (PF_STAGE_IMAGE_SECTOR + PF_IMAGE_MAX / 512u)

#define PF_FLASHER_TAG        "PF_FLASHER_TAG_V1"
#define PF_FLASHER_TAG_LEN    17u

#define PF_OK          0
#define PF_E_JOB       1
#define PF_E_READ      2
#define PF_E_IMGCRC    3
#define PF_E_BOOT2     4
#define PF_E_SLOT      5
#define PF_E_VERIFY    6
#define PF_E_INTERNAL  7

#define PF_JOB_MAGIC   0x4A4C4650u
#define PF_JOB_VERSION 1u

typedef struct pf_job {
    uint32_t magic;
    uint32_t version;
    uint32_t image_sector;
    uint32_t image_size;
    uint32_t image_crc;
    uint32_t reserved[122];
    uint32_t header_crc;
} pf_job;

typedef char pf_job_size_check[(sizeof(pf_job) == 512) ? 1 : -1];

uint32_t pf_crc32_update(uint32_t crc, const void *buf, size_t len);
uint32_t pf_boot2_crc(const uint8_t *first252);

uint32_t pf_rd32(const uint8_t *p);

void pf_job_finalize(pf_job *j);
int  pf_job_check(const pf_job *j);

typedef struct pf_val {
    uint32_t image_size;
    uint32_t sectors;
    uint32_t next;
    uint32_t crc_all;
    uint32_t slot_size;
    uint32_t slot_crc;
    uint32_t slot_crc_run;
    uint32_t slot_end;
    uint8_t  slot_seen;
} pf_val;

void pf_val_init(pf_val *v, uint32_t image_size);
int  pf_val_feed(pf_val *v, uint32_t index, const uint8_t sec[512]);
int  pf_val_finish(pf_val *v, uint32_t expected_image_crc);

int  pf_image_validate(const uint8_t *img, uint32_t size, pf_val *out);

uint32_t pf_flash_order(uint32_t k, uint32_t nsectors);

#endif
