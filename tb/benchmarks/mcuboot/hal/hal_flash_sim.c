#include <string.h>

#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"
#include "hal_mcuboot_sim.h"

static uint8_t g_primary_flash[MCUBOOT_SIM_SLOT_SIZE] __attribute__((aligned(16)));
static uint8_t g_secondary_flash[MCUBOOT_SIM_SLOT_SIZE] __attribute__((aligned(16)));
static uint8_t g_scratch_flash[MCUBOOT_SIM_SCRATCH_SIZE] __attribute__((aligned(16)));

static uint32_t g_write_count = 0U;
static int g_fault_armed = 0;
static uint32_t g_fault_after = 0U;
static int g_fault_hit = 0;

static const struct flash_area g_areas[] = {
    {
        .fa_id = 1,
        .fa_device_id = FLASH_DEVICE_ID,
        .pad16 = 0,
        .fa_off = 0U,
        .fa_size = MCUBOOT_SIM_SLOT_SIZE,
    },
    {
        .fa_id = 2,
        .fa_device_id = FLASH_DEVICE_ID,
        .pad16 = 0,
        .fa_off = MCUBOOT_SIM_SLOT_SIZE,
        .fa_size = MCUBOOT_SIM_SLOT_SIZE,
    },
    {
        .fa_id = 3,
        .fa_device_id = FLASH_DEVICE_ID,
        .pad16 = 0,
        .fa_off = 2U * MCUBOOT_SIM_SLOT_SIZE,
        .fa_size = MCUBOOT_SIM_SCRATCH_SIZE,
    },
};

static uint8_t *area_storage(const struct flash_area *area)
{
    if (area == NULL) {
        return NULL;
    }
    switch (area->fa_id) {
    case 1:
        return g_primary_flash;
    case 2:
        return g_secondary_flash;
    case 3:
        return g_scratch_flash;
    default:
        return NULL;
    }
}

void mcuboot_sim_flash_reset(void)
{
    memset(g_primary_flash, MCUBOOT_SIM_ERASED_VAL, sizeof(g_primary_flash));
    memset(g_secondary_flash, MCUBOOT_SIM_ERASED_VAL, sizeof(g_secondary_flash));
    memset(g_scratch_flash, MCUBOOT_SIM_ERASED_VAL, sizeof(g_scratch_flash));
    g_write_count = 0U;
    g_fault_armed = 0;
    g_fault_after = 0U;
    g_fault_hit = 0;
}

int mcuboot_sim_load_primary(const uint8_t *img, uint32_t len)
{
    if (img == NULL || len > sizeof(g_primary_flash)) {
        return -1;
    }
    memset(g_primary_flash, MCUBOOT_SIM_ERASED_VAL, sizeof(g_primary_flash));
    memcpy(g_primary_flash, img, len);
    return 0;
}

int mcuboot_sim_load_secondary(const uint8_t *img, uint32_t len)
{
    if (img == NULL || len > sizeof(g_secondary_flash)) {
        return -1;
    }
    memset(g_secondary_flash, MCUBOOT_SIM_ERASED_VAL, sizeof(g_secondary_flash));
    memcpy(g_secondary_flash, img, len);
    return 0;
}

uint8_t *mcuboot_sim_primary_ptr(void)
{
    return g_primary_flash;
}

uint8_t *mcuboot_sim_secondary_ptr(void)
{
    return g_secondary_flash;
}

void mcuboot_sim_arm_write_fault(uint32_t after_writes)
{
    g_write_count = 0U;
    g_fault_armed = 1;
    g_fault_after = after_writes;
    g_fault_hit = 0;
}

void mcuboot_sim_disarm_write_fault(void)
{
    g_fault_armed = 0;
}

int mcuboot_sim_fault_triggered(void)
{
    return g_fault_hit;
}

uint32_t mcuboot_sim_write_count(void)
{
    return g_write_count;
}

int flash_device_base(uint8_t fd_id, uintptr_t *ret)
{
    if (fd_id != FLASH_DEVICE_ID || ret == NULL) {
        return -1;
    }
    *ret = 0;
    return 0;
}

int flash_area_open(uint8_t id, const struct flash_area **area_out)
{
    if (area_out == NULL) {
        return -1;
    }
    for (size_t i = 0; i < sizeof(g_areas) / sizeof(g_areas[0]); i++) {
        if (g_areas[i].fa_id == id) {
            *area_out = &g_areas[i];
            return 0;
        }
    }
    return -1;
}

void flash_area_close(const struct flash_area *area)
{
    (void)area;
}

int flash_area_read(const struct flash_area *area, uint32_t off, void *dst, uint32_t len)
{
    uint8_t *buf = area_storage(area);
    if (buf == NULL || dst == NULL || off > area->fa_size || len > area->fa_size - off) {
        return -1;
    }
    memcpy(dst, buf + off, len);
    return 0;
}

int flash_area_write(const struct flash_area *area, uint32_t off, const void *src, uint32_t len)
{
    uint8_t *buf = area_storage(area);
    if (buf == NULL || src == NULL || off > area->fa_size || len > area->fa_size - off) {
        return -1;
    }
    if ((off % MCUBOOT_SIM_ALIGN) != 0U || (len % MCUBOOT_SIM_ALIGN) != 0U) {
        return -1;
    }
    if (g_fault_armed) {
        if (g_write_count >= g_fault_after) {
            g_fault_hit = 1;
            return -1;
        }
    }
    memcpy(buf + off, src, len);
    g_write_count++;
    return 0;
}

int flash_area_erase(const struct flash_area *area, uint32_t off, uint32_t len)
{
    uint8_t *buf = area_storage(area);
    if (buf == NULL || off > area->fa_size || len > area->fa_size - off) {
        return -1;
    }
    if ((off % MCUBOOT_SIM_SECTOR_SIZE) != 0U || (len % MCUBOOT_SIM_SECTOR_SIZE) != 0U) {
        return -1;
    }
    if (g_fault_armed && g_fault_hit) {
        return -1;
    }
    memset(buf + off, MCUBOOT_SIM_ERASED_VAL, len);
    return 0;
}

uint32_t flash_area_align(const struct flash_area *area)
{
    (void)area;
    return MCUBOOT_SIM_ALIGN;
}

uint8_t flash_area_erased_val(const struct flash_area *area)
{
    (void)area;
    return MCUBOOT_SIM_ERASED_VAL;
}

int flash_area_get_sectors(int fa_id, uint32_t *count, struct flash_sector *sectors)
{
    const struct flash_area *fa = NULL;
    uint32_t num;

    if (count == NULL || sectors == NULL) {
        return -1;
    }
    if (flash_area_open((uint8_t)fa_id, &fa) != 0) {
        return -1;
    }
    num = fa->fa_size / MCUBOOT_SIM_SECTOR_SIZE;
    if (*count < num) {
        return -1;
    }
    for (uint32_t i = 0; i < num; i++) {
        sectors[i].fs_off = i * MCUBOOT_SIM_SECTOR_SIZE;
        sectors[i].fs_size = MCUBOOT_SIM_SECTOR_SIZE;
    }
    *count = num;
    return 0;
}

int flash_area_get_sector(const struct flash_area *fa, uint32_t off, struct flash_sector *sector)
{
    if (fa == NULL || sector == NULL || off >= fa->fa_size) {
        return -1;
    }
    sector->fs_off = (off / MCUBOOT_SIM_SECTOR_SIZE) * MCUBOOT_SIM_SECTOR_SIZE;
    sector->fs_size = MCUBOOT_SIM_SECTOR_SIZE;
    return 0;
}

int flash_area_sector_from_off(uint32_t off, struct flash_sector *sector)
{
    if (sector == NULL) {
        return -1;
    }
    sector->fs_off = (off / MCUBOOT_SIM_SECTOR_SIZE) * MCUBOOT_SIM_SECTOR_SIZE;
    sector->fs_size = MCUBOOT_SIM_SECTOR_SIZE;
    return 0;
}

int flash_area_id_from_image_slot(int slot)
{
    return flash_area_id_from_multi_image_slot(0, slot);
}

int flash_area_id_from_multi_image_slot(int image_index, int slot)
{
    (void)image_index;
    if (slot == 0) {
        return FLASH_AREA_IMAGE_PRIMARY(0);
    }
    if (slot == 1) {
        return FLASH_AREA_IMAGE_SECONDARY(0);
    }
    return -1;
}

int flash_area_id_to_multi_image_slot(int image_index, int area_id)
{
    (void)image_index;
    if (area_id == FLASH_AREA_IMAGE_PRIMARY(0)) {
        return 0;
    }
    if (area_id == FLASH_AREA_IMAGE_SECONDARY(0)) {
        return 1;
    }
    return -1;
}
