#ifndef SYSFLASH_H
#define SYSFLASH_H

#include "mcuboot_config/mcuboot_config.h"

#define FLASH_AREA_IMAGE_PRIMARY(x)   ((void)(x), 1)
#define FLASH_AREA_IMAGE_SECONDARY(x) ((void)(x), 2)
#define FLASH_AREA_IMAGE_SCRATCH      3

#endif /* SYSFLASH_H */
