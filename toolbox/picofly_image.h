#ifndef _PICOFLY_IMAGE_H_
#define _PICOFLY_IMAGE_H_

#include <stdint.h>
#include "pf_common.h"

#define PF_UF2_MAX_SIZE   (2u * PF_IMAGE_MAX + 4096u)

int pf_uf2_to_image(const uint8_t *uf2, uint32_t uf2_size,
                    uint8_t *img, uint32_t *img_size, const char **err);

const char *pf_err_str(int code);

void pf_job_build(pf_job *j, const uint8_t *img, uint32_t img_size);

int pf_flasher_check(const uint8_t *fw, uint32_t fw_size, const char **err);

#endif
