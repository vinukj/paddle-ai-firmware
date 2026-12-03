/**
 * DRAFT / NOT VERIFIED — flash-backed journal backend stub.
 *
 * This is a placeholder implementation to capture the intended interface and
 * invariants for a QSPI/flash-backed journal. It does NOT access real flash.
 *
 * TODO(phase0/1):
 * - Wire to firmware/drivers/qspi_flash/qspi_flash.{h,c} after spike.
 * - Define on-flash framing (record, checkpoint, session header/trailer).
 * - Implement recovery scan with torn-write detection.
 * - Verify append-only behavior on real NOR flash erase/program constraints.
 * - Confirm CRC parameters (currently placeholders in existing draft code).
 * - Measure usable bytes and enforce >=15-20% reserve (docs/paddle.md §5).
 */

#include "flash_journal_backend.h"

#include <string.h>

static paddle_flash_journal_config_t s_cfg;
static bool s_cfg_set = false;
static bool s_inited = false;

paddle_journal_status_t paddle_flash_journal_configure(const paddle_flash_journal_config_t *cfg) {
    if (cfg == NULL) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    /* TODO(phase0): validate region_addr/size alignment against QSPI geometry. */
    if (cfg->region_size_bytes == 0) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    s_cfg = *cfg;
    s_cfg_set = true;
    s_inited = false;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_init(void) {
    if (!s_cfg_set) {
        /* TODO(phase0): decide default config from measured flash layout. */
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* TODO(phase0): initialize QSPI, scan region, recover committed state. */
    s_inited = false;
    return PADDLE_JOURNAL_ERR_IO; /* Stub: no real flash backend wired. */
}

paddle_journal_status_t paddle_flash_journal_append_event(const uint8_t *record, size_t len) {
    if (!s_inited) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    if (record == NULL || len == 0) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* TODO(phase1): append framed record at write cursor; set overflow on full. */
    (void)record;
    (void)len;
    return PADDLE_JOURNAL_ERR_IO;
}

paddle_journal_status_t paddle_flash_journal_checkpoint(void) {
    if (!s_inited) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* TODO(phase1): write checkpoint marker, sync/flush, advance committed cursor. */
    return PADDLE_JOURNAL_ERR_IO;
}

paddle_journal_status_t paddle_flash_journal_get_info(paddle_flash_journal_info_t *out) {
    if (out == NULL) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    memset(out, 0, sizeof(*out));
    if (!s_cfg_set) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* TODO(phase0): report measured usable/used bytes and recovery flags. */
    out->usable_bytes = s_cfg.region_size_bytes;
    return s_inited ? PADDLE_JOURNAL_OK : PADDLE_JOURNAL_ERR_INVALID;
}

paddle_journal_status_t paddle_flash_journal_format(void) {
    if (!s_cfg_set) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* TODO(phase0): erase/program initial empty journal state; require explicit
     * confirmation in any user-facing path. */
    s_inited = false;
    return PADDLE_JOURNAL_ERR_IO;
}