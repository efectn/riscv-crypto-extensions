#ifndef HAL_MCUBOOT_SIM_H
#define HAL_MCUBOOT_SIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MCUBOOT_SIM_SECTOR_SIZE     4096U
#define MCUBOOT_SIM_SLOT_SIZE       81920U /* 20 sectors (80 KiB): 64 KiB payload + header + TLV + move sector */
#define MCUBOOT_SIM_SCRATCH_SIZE    4096U
#define MCUBOOT_SIM_ALIGN           4U
#define MCUBOOT_SIM_ERASED_VAL      0xFFU

/* Reset all virtual flash areas to erased state (0xFF) and disarm fault injection. */
void mcuboot_sim_flash_reset(void);

/* Load raw image bytes into primary (slot 0) or secondary (slot 1), erasing slot first. */
int mcuboot_sim_load_primary(const uint8_t *img, uint32_t len);
int mcuboot_sim_load_secondary(const uint8_t *img, uint32_t len);

/* Direct mutable pointers for tamper tests and post-boot plaintext verification. */
uint8_t *mcuboot_sim_primary_ptr(void);
uint8_t *mcuboot_sim_secondary_ptr(void);

/* Power-fail simulation: fail flash_area_write() after `after_writes` successful writes. */
void mcuboot_sim_arm_write_fault(uint32_t after_writes);
void mcuboot_sim_disarm_write_fault(void);
int mcuboot_sim_fault_triggered(void);
uint32_t mcuboot_sim_write_count(void);

/* Non-volatile hardware security counter simulation (MCUBOOT_HW_ROLLBACK_PROT). */
void mcuboot_sim_set_security_counter(uint32_t val);
uint32_t mcuboot_sim_get_security_counter(void);

#ifdef __cplusplus
}
#endif

#endif /* HAL_MCUBOOT_SIM_H */
