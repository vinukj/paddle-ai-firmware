#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DRAFT / NOT VERIFIED — Phase 0 QSPI flash driver abstraction.
 *
 * Purpose: provide a minimal, testable interface for identifying and accessing
 * the onboard QSPI flash on Seeed XIAO nRF52840 Sense (exact chip/geometry TBD
 * by hardware spike; see docs/hardware/flash-spike.md).
 *
 * Constraints / intent (per docs/paddle.md §3, §5):
 * - No unverified claims about chip identity, capacity, or timing.
 * - API must be usable by an append-only journal backend that never overwrites
 *   committed data and supports CRC/checkpoint + power-loss recovery.
 * - Real implementation depends on the pinned toolchain/core; this header is a
 *   skeleton only.
 */

typedef enum {
    PADDLE_QSPI_OK = 0,
    PADDLE_QSPI_ERR_NOT_INITIALIZED,
    PADDLE_QSPI_ERR_IO,
    PADDLE_QSPI_ERR_TIMEOUT,
    PADDLE_QSPI_ERR_BAD_ARG,
    PADDLE_QSPI_ERR_UNSUPPORTED,
    PADDLE_QSPI_ERR_BUSY,
} paddle_qspi_status_t;

typedef struct {
    /* All fields are TBD until measured on hardware. 0 means "unknown/not read". */
    uint8_t jedec_id[3];      /* Manufacturer + memory type + capacity (JEDEC), if readable. */
    uint8_t jedec_id_valid;   /* 1 if jedec_id was read successfully, else 0. */

    uint32_t raw_capacity_bytes;  /* Total flash capacity as reported/measured. TBD. */
    uint32_t page_size_bytes;     /* Program page size. TBD. */
    uint32_t erase_sector_bytes;  /* Smallest erase unit used by journal. TBD. */
    uint32_t erase_block_bytes;   /* Larger erase unit, if applicable. TBD. */

    uint32_t max_write_bytes; /* Max single write/program size supported by path. TBD. */
    uint32_t read_align;      /* Read alignment requirement (1 if byte-addressable). TBD. */
    uint32_t write_align;     /* Program alignment requirement. TBD. */
    uint32_t erase_align;     /* Erase alignment requirement. TBD. */
} paddle_qspi_info_t;

/**
 * Initialize QSPI peripheral and flash device.
 * TODO(phase0): implement using selected core/SDK driver; verify quad mode,
 * clock, and pin mapping on XIAO nRF52840 Sense.
 */
paddle_qspi_status_t paddle_qspi_init(void);

/**
 * Read device identification/geometry. Must be called after successful init
 * (or init may fill this internally; behavior TBD).
 * TODO(phase0): read JEDEC ID and any SFDP/driver-reported geometry.
 */
paddle_qspi_status_t paddle_qspi_get_info(paddle_qspi_info_t *out);

/**
 * Read bytes from flash at absolute address.
 * TODO(phase0): define addressing base (0 = start of flash chip vs partition).
 * TODO(phase0): verify read alignment and DMA/cache constraints, if any.
 */
paddle_qspi_status_t paddle_qspi_read(uint32_t addr, uint8_t *out, size_t len);

/**
 * Program/write bytes to flash at absolute address.
 * Caller must ensure the region is erased as required by the flash technology.
 * TODO(phase0): verify page boundaries, program granularity, and whether
 * partial-page writes are allowed by chosen driver.
 */
paddle_qspi_status_t paddle_qspi_write(uint32_t addr, const uint8_t *data, size_t len);

/**
 * Erase a region. Size/alignment semantics are backend-defined (typically must
 * align to erase_sector_bytes or erase_block_bytes).
 * TODO(phase0): define whether addr/len must be sector-aligned; document errors.
 */
paddle_qspi_status_t paddle_qspi_erase(uint32_t addr, uint32_t len);

/**
 * Flush any buffered writes / wait for device ready.
 * TODO(phase0): required for power-loss checkpoint semantics? TBD.
 */
paddle_qspi_status_t paddle_qspi_sync(void);

/**
 * Deinitialize / low-power (optional).
 * TODO(phase0): decide whether needed for MVP.
 */
paddle_qspi_status_t paddle_qspi_deinit(void);

#ifdef __cplusplus
}
#endif