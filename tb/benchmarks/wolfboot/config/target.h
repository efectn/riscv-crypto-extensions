#ifndef H_TARGETS_TARGET_
#define H_TARGETS_TARGET_

#include <stdint.h>

#define WOLFBOOT_FIXED_PARTITIONS

#define WOLFBOOT_SECTOR_SIZE              4096U
#define WOLFBOOT_PARTITION_SIZE           81920U
#define WOLFBOOT_PARTITION_UPDATE_SIZE    WOLFBOOT_PARTITION_SIZE

/* Internal boot partition is backed by a static .bss array in hal_rv32_sim.c */
extern uint8_t wb_sim_boot_part[WOLFBOOT_PARTITION_SIZE];

#define WOLFBOOT_PARTITION_BOOT_ADDRESS   ((uintptr_t)wb_sim_boot_part)

/* External update and swap partitions live in a virtual address space
 * translated by ext_flash_read/write/erase in hal_rv32_sim.c. */
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS 0x00100000U
#define WOLFBOOT_PARTITION_SWAP_ADDRESS   0x00200000U

#define WOLFBOOT_DTS_BOOT_ADDRESS         0U
#define WOLFBOOT_DTS_UPDATE_ADDRESS       0U

#endif /* H_TARGETS_TARGET_ */
