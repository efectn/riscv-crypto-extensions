#ifndef MCUBOOT_HARNESS_H
#define MCUBOOT_HARNESS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MBEDTLS_BAREMETAL_HEAP_SIZE 131072
#include "mbedtls_baremetal.h"

#include "mcuboot_config/mcuboot_config.h"
#include "bootutil/bootutil.h"
#include "bootutil/image.h"
#include "bootutil/bootutil_public.h"
#include "hal_mcuboot_sim.h"

#define MCUBOOT_SIM_HEADER_SIZE 0x200U

typedef struct {
    const uint8_t *head;
    uint32_t head_len;
    const uint8_t *tail;
    uint32_t tail_len;
} mcuboot_sim_image_t;

static inline int mcuboot_harness_init(void)
{
    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(0U);
    return mbedtls_baremetal_init();
}

static inline int mcuboot_sim_load_image_to_slot(uint8_t *slot_buf,
                                                 const mcuboot_sim_image_t *img)
{
    if (slot_buf == NULL || img == NULL ||
        img->head_len > MCUBOOT_SIM_SLOT_SIZE ||
        img->tail_len > MCUBOOT_SIM_SLOT_SIZE ||
        img->head_len + img->tail_len > MCUBOOT_SIM_SLOT_SIZE) {
        return -1;
    }
    memset(slot_buf, MCUBOOT_SIM_ERASED_VAL, MCUBOOT_SIM_SLOT_SIZE);
    if (img->head_len > 0U) {
        memcpy(slot_buf, img->head, img->head_len);
    }
    if (img->tail != NULL && img->tail_len > 0U) {
        memcpy(slot_buf + (MCUBOOT_SIM_SLOT_SIZE - img->tail_len),
               img->tail, img->tail_len);
    }
    return 0;
}

static inline int mcuboot_sim_load_primary_img(const mcuboot_sim_image_t *img)
{
    return mcuboot_sim_load_image_to_slot(mcuboot_sim_primary_ptr(), img);
}

static inline int mcuboot_sim_load_secondary_img(const mcuboot_sim_image_t *img)
{
    return mcuboot_sim_load_image_to_slot(mcuboot_sim_secondary_ptr(), img);
}

/* Locate a TLV value inside an image buffer loaded into a virtual flash slot.
 * Returns pointer to TLV data and writes its length into *out_len, or NULL. */
static inline uint8_t *mcuboot_sim_find_tlv(uint8_t *slot_buf, uint16_t want_type,
                                            uint16_t *out_len)
{
    struct image_header hdr;
    memcpy(&hdr, slot_buf, sizeof(hdr));
    if (hdr.ih_magic != IMAGE_MAGIC) {
        return NULL;
    }
    if (hdr.ih_hdr_size > MCUBOOT_SIM_SLOT_SIZE ||
        hdr.ih_img_size > MCUBOOT_SIM_SLOT_SIZE - hdr.ih_hdr_size) {
        return NULL;
    }
    uint32_t off = (uint32_t)hdr.ih_hdr_size + hdr.ih_img_size;

    /* Walk protected TLV area first (if present), then unprotected TLV area. */
    for (int area = 0; area < 2; area++) {
        if (off > MCUBOOT_SIM_SLOT_SIZE - (uint32_t)sizeof(struct image_tlv_info)) {
            return NULL;
        }
        struct image_tlv_info info;
        memcpy(&info, slot_buf + off, sizeof(info));
        if (area == 0 && info.it_magic == IMAGE_TLV_PROT_INFO_MAGIC) {
            /* valid protected TLV block */
        } else if (info.it_magic == IMAGE_TLV_INFO_MAGIC) {
            area = 1; /* unprotected TLV block */
        } else {
            return NULL;
        }
        if (info.it_tlv_tot < (uint32_t)sizeof(struct image_tlv_info) ||
            info.it_tlv_tot > MCUBOOT_SIM_SLOT_SIZE - off) {
            return NULL;
        }
        uint32_t end = off + info.it_tlv_tot;
        uint32_t cur = off + (uint32_t)sizeof(struct image_tlv_info);
        while (cur <= end - (uint32_t)sizeof(struct image_tlv)) {
            struct image_tlv tlv;
            memcpy(&tlv, slot_buf + cur, sizeof(tlv));
            uint32_t val_off = cur + (uint32_t)sizeof(struct image_tlv);
            if ((uint32_t)tlv.it_len > end - val_off) {
                return NULL;
            }
            if (tlv.it_type == want_type) {
                if (out_len != NULL) {
                    *out_len = tlv.it_len;
                }
                return slot_buf + val_off;
            }
            cur = val_off + tlv.it_len;
        }
        off = end;
    }
    return NULL;
}

static inline int mcuboot_sim_primary_payload_matches(const uint8_t *expected_payload,
                                                    uint32_t payload_len)
{
    return memcmp(mcuboot_sim_primary_ptr() + MCUBOOT_SIM_HEADER_SIZE,
                  expected_payload, payload_len) == 0;
}

#endif /* MCUBOOT_HARNESS_H */
