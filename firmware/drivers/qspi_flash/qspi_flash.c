/**
 * DRAFT / NOT VERIFIED — QSPI flash driver stub.
 *
 * This file intentionally contains NO hardware-specific implementation.
 * It exists to make the interface concrete and to document required behavior.
 *
 * TODO(phase0): replace with a real implementation for the selected core/SDK
 * after the flash spike (see docs/hardware/flash-spike.md). Do not assume any
 * JEDEC ID, capacity, or erase geometry until measured.
 */

#include "qspi_flash.h"

#include <string.h>

static bool s_inited = false;
static paddle_qspi_info_t s_info;

paddle_qspi_status_t paddle_qspi_init(void) {
    /* TODO(phase0): initialize QSPI peripheral, detect flash, populate s_info. */
    memset(&s_info, 0, sizeof(s_info));
    s_inited = false; /* Stub: leave uninitialized until real impl exists. */
    return PADDLE_QSPI_ERR_UNSUPPORTED;
}

paddle_qspi_status_t paddle_qspi_get_info(paddle_qspi_info_t *out) {
    if (out == NULL) {
        return PADDLE_QSPI_ERR_BAD_ARG;
    }
    if (!s_inited) {
        memset(out, 0, sizeof(*out));
        return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    }
    *out = s_info;
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_read(uint32_t addr, uint8_t *out, size_t len) {
    (void)addr;
    (void)out;
    (void)len;
    /* TODO(phase0): implement flash read. */
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    return PADDLE_QSPI_ERR_UNSUPPORTED;
}

paddle_qspi_status_t paddle_qspi_write(uint32_t addr, const uint8_t *data, size_t len) {
    (void)addr;
    (void)data;
    (void)len;
    /* TODO(phase0): implement flash program/write with alignment checks. */
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    return PADDLE_QSPI_ERR_UNSUPPORTED;
}

paddle_qspi_status_t paddle_qspi_erase(uint32_t addr, uint32_t len) {
    (void)addr;
    (void)len;
    /* TODO(phase0): implement erase; enforce sector/block alignment. */
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    return PADDLE_QSPI_ERR_UNSUPPORTED;
}

paddle_qspi_status_t paddle_qspi_sync(void) {
    /* TODO(phase0): wait for write/erase completion if needed. */
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    return PADDLE_QSPI_ERR_UNSUPPORTED;
}

paddle_qspi_status_t paddle_qspi_deinit(void) {
    /* TODO(phase0): put flash/peripheral into low-power state as needed. */
    s_inited = false;
    memset(&s_info, 0, sizeof(s_info));
    return PADDLE_QSPI_OK;
}