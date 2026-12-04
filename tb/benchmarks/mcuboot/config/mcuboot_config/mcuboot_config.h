#ifndef MCUBOOT_CONFIG_H
#define MCUBOOT_CONFIG_H

/* Single application image (Primary Slot 0 + Secondary Slot 1). */
#define MCUBOOT_IMAGE_NUMBER 1

/* 80 KiB slots / 4 KiB sectors = 20 sectors per slot; 32 leaves headroom. */
#define MCUBOOT_MAX_IMG_SECTORS 32

/* Always validate primary slot on cold boot. */
#define MCUBOOT_VALIDATE_PRIMARY_SLOT 1

/* Use modern flash_area_get_sectors() API instead of deprecated flash_area_to_sectors(). */
#define MCUBOOT_USE_FLASH_AREA_GET_SECTORS 1

/* Use PSA Crypto backend backed by TF-PSA-Crypto (+ RV32 Zkn in crypto builds). */
#define MCUBOOT_USE_PSA_CRYPTO 1

/* Bare-metal assert header and no-op watchdog. */
#define MCUBOOT_HAVE_ASSERT_H 1
#define MCUBOOT_WATCHDOG_FEED() do { } while (0)

/* Profile-specific signature, encryption, upgrade, and rollback flags are
 * supplied via compiler -D definitions from tb/benchmarks/mcuboot/run.py:
 *   - MCUBOOT_SIGN_EC256 | MCUBOOT_SIGN_EC384 | (MCUBOOT_SIGN_RSA + MCUBOOT_SIGN_RSA_LEN=2048)
 *   - MCUBOOT_ENC_IMAGES + (MCUBOOT_ENCRYPT_KW | MCUBOOT_ENCRYPT_EC256) [+ MCUBOOT_AES_256]
 *   - MCUBOOT_SWAP_USING_MOVE | MCUBOOT_OVERWRITE_ONLY
 *   - MCUBOOT_HW_ROLLBACK_PROT
 */

#endif /* MCUBOOT_CONFIG_H */
