#pragma once

#include <stddef.h>
#include <stdint.h>

#include "firmware/drivers/qspi_flash/qspi_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Host-test mock QSPI flash (RAM array with simple NOR-like semantics).
 * DRAFT/TEST-ONLY: not a hardware model. Erased bytes read as 0xFF. Writes
 * only clear bits (1->0); attempting to set any 0->1 returns ERR_IO unless
 * the region was erased first. This catches missing-erase bugs in journal code. */
void mock_qspi_flash_reset(uint32_t capacity_bytes, uint32_t erase_sector_bytes);
uint8_t *mock_qspi_flash_buffer(void);
uint32_t mock_qspi_flash_capacity(void);
void mock_qspi_flash_set_fail_after_writes(int count); /* <0 disables */

#ifdef __cplusplus
}
#endif
