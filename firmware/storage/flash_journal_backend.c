/**
 * DRAFT / NOT VERIFIED — flash-backed journal backend (mock-QSPI-testable).
 *
 * Implements a minimal append-only journal over the qspi_flash abstraction.
 * Intended for host tests with a mock flash array; NOT validated on hardware.
 *
 * Invariants (aligned with docs/paddle.md §5, docs/hardware/on-flash-journal-format.md):
 * - Append-only: write cursor only moves forward.
 * - Never overwrite committed data: committed cursor is only advanced by checkpoint.
 * - CRC/checkpoint placeholders: DRAFT/TBD, same placeholder as RAM journal.
 * - Recovery scan on init: restores last good committed state; corrupt/incomplete
 *   tail is discarded (not trusted).
 * - Overflow: returns ERR_FULL and sets overflowed flag; no overwrite.
 *
 * DRAFT/TBD: erase/program alignment, real NOR constraints, flash region header,
 * durable sync barriers, final CRC params, session header/trailer, wear policy.
 */
#include "flash_journal_backend.h"

#include <string.h>

#include "firmware/drivers/qspi_flash/qspi_flash.h"

static paddle_flash_journal_config_t s_cfg;
static bool s_cfg_set = false;
static bool s_inited = false;

static uint32_t s_event_count = 0;
static uint32_t s_next_sequence = 0;
static uint32_t s_write_pos = 0;     /* region-relative */
static uint32_t s_committed_pos = 0; /* region-relative */
static bool s_overflowed = false;
static bool s_dirty = false;
static bool s_recovered_from_power_loss = false;

#define FRAME_HDR_SIZE 2u
#define FRAME_CRC_SIZE 2u
#define CP_MAGIC0 'C'
#define CP_MAGIC1 'P'
#define CP_SIZE 12u

static void wr_u16_le(uint8_t *b, uint16_t v) { b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)(v >> 8); }
static uint16_t rd_u16_le(const uint8_t *b) { return (uint16_t)b[0] | ((uint16_t)b[1] << 8); }
static void wr_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF); b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF); b[3] = (uint8_t)((v >> 24) & 0xFF);
}
static uint32_t rd_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* DRAFT/TBD: CRC placeholder (same as RAM journal draft). NOT protocol-final. */
static uint16_t crc16_placeholder_tbd(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static paddle_journal_status_t qspi_read_region(uint32_t region_off, uint8_t *out, size_t len) {
    if (region_off > s_cfg.region_size_bytes || len > (size_t)(s_cfg.region_size_bytes - region_off)) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    paddle_qspi_status_t st = paddle_qspi_read(s_cfg.region_addr + region_off, out, len);
    return (st == PADDLE_QSPI_OK) ? PADDLE_JOURNAL_OK : PADDLE_JOURNAL_ERR_IO;
}

static paddle_journal_status_t qspi_write_region(uint32_t region_off, const uint8_t *data, size_t len) {
    if (region_off > s_cfg.region_size_bytes || len > (size_t)(s_cfg.region_size_bytes - region_off)) {
        return PADDLE_JOURNAL_ERR_FULL;
    }
    paddle_qspi_status_t st = paddle_qspi_write(s_cfg.region_addr + region_off, data, len);
    return (st == PADDLE_QSPI_OK) ? PADDLE_JOURNAL_OK : PADDLE_JOURNAL_ERR_IO;
}

static void reset_runtime(void) {
    s_event_count = 0;
    s_next_sequence = 0;
    s_write_pos = 0;
    s_committed_pos = 0;
    s_overflowed = false;
    s_dirty = false;
    s_recovered_from_power_loss = false;
}

static paddle_journal_status_t recovery_scan(void) {
    reset_runtime();
    uint32_t pos = 0;
    uint32_t evc = 0;
    uint32_t nxt = 0;
    uint32_t committed = 0;
    uint32_t last_good = 0;
    bool saw_tail = false;

    while (pos + FRAME_HDR_SIZE + FRAME_CRC_SIZE <= s_cfg.region_size_bytes) {
        uint8_t hdr[2];
        paddle_journal_status_t st = qspi_read_region(pos, hdr, sizeof(hdr));
        if (st != PADDLE_JOURNAL_OK) return st;

        /* Erased flash (0xFF) marks end of written journal. */
        if (hdr[0] == 0xFFu && hdr[1] == 0xFFu) {
            break;
        }

        /* Checkpoint frame? */
        if (hdr[0] == (uint8_t)CP_MAGIC0 && hdr[1] == (uint8_t)CP_MAGIC1) {
            if (pos + CP_SIZE > s_cfg.region_size_bytes) { saw_tail = true; break; }
            uint8_t cp[CP_SIZE];
            st = qspi_read_region(pos, cp, sizeof(cp));
            if (st != PADDLE_JOURNAL_OK) return st;
            uint16_t got = rd_u16_le(&cp[10]);
            uint16_t exp = crc16_placeholder_tbd(cp, 10);
            if (got != exp) { saw_tail = true; break; }
            evc = rd_u32_le(&cp[2]);
            nxt = rd_u32_le(&cp[6]);
            pos += CP_SIZE;
            committed = pos;
            last_good = pos;
            continue;
        }

        uint16_t rec_len = rd_u16_le(hdr);
        if (rec_len == 0 || rec_len > 4096u) { saw_tail = true; break; }
        uint32_t frame_size = (uint32_t)FRAME_HDR_SIZE + (uint32_t)rec_len + (uint32_t)FRAME_CRC_SIZE;
        if (pos + frame_size > s_cfg.region_size_bytes) { saw_tail = true; break; }

        uint8_t *payload = (uint8_t *)0;
        /* Read payload into a small stack buffer in chunks is overkill; use stack buffer. */
        uint8_t buf[4096];
        st = qspi_read_region(pos + FRAME_HDR_SIZE, buf, rec_len);
        if (st != PADDLE_JOURNAL_OK) return st;
        uint8_t crc_buf[2];
        st = qspi_read_region(pos + FRAME_HDR_SIZE + rec_len, crc_buf, 2);
        if (st != PADDLE_JOURNAL_OK) return st;
        uint16_t crc_got = rd_u16_le(crc_buf);
        uint16_t crc_exp = crc16_placeholder_tbd(buf, rec_len);
        if (crc_got != crc_exp) { saw_tail = true; break; }
        (void)payload;
        evc += 1;
        nxt += 1; /* DRAFT: sequence from counter; payload seq parse TBD */
        pos += frame_size;
        last_good = pos;
    }

    s_event_count = evc;
    s_next_sequence = nxt;
    s_write_pos = last_good;
    s_committed_pos = committed;
    s_dirty = (s_write_pos > s_committed_pos);
    s_recovered_from_power_loss = saw_tail;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_configure(const paddle_flash_journal_config_t *cfg) {
    if (cfg == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    if (cfg->region_size_bytes == 0) return PADDLE_JOURNAL_ERR_INVALID;
    /* DRAFT/TBD: validate alignment against measured QSPI geometry. */
    s_cfg = *cfg;
    s_cfg_set = true;
    s_inited = false;
    reset_runtime();
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_init(void) {
    if (!s_cfg_set) return PADDLE_JOURNAL_ERR_INVALID;
    paddle_qspi_status_t qst = paddle_qspi_init();
    if (qst != PADDLE_QSPI_OK && qst != PADDLE_QSPI_ERR_BUSY) {
        /* Mock may already be inited; tolerate OK only. */
        return PADDLE_JOURNAL_ERR_IO;
    }
    paddle_journal_status_t st = recovery_scan();
    if (st != PADDLE_JOURNAL_OK) {
        s_inited = false;
        return st;
    }
    s_inited = true;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_append_event(const uint8_t *record, size_t len) {
    if (!s_inited) return PADDLE_JOURNAL_ERR_INVALID;
    if (record == NULL || len == 0 || len > 4096u) return PADDLE_JOURNAL_ERR_INVALID;

    uint32_t need = (uint32_t)(FRAME_HDR_SIZE + len + FRAME_CRC_SIZE);
    if (s_write_pos + need > s_cfg.region_size_bytes) {
        s_overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }

    uint8_t hdr[2];
    wr_u16_le(hdr, (uint16_t)len);
    paddle_journal_status_t st = qspi_write_region(s_write_pos, hdr, sizeof(hdr));
    if (st != PADDLE_JOURNAL_OK) return st;
    st = qspi_write_region(s_write_pos + FRAME_HDR_SIZE, record, len);
    if (st != PADDLE_JOURNAL_OK) return st;
    uint16_t crc = crc16_placeholder_tbd(record, len);
    uint8_t crc_b[2];
    wr_u16_le(crc_b, crc);
    st = qspi_write_region(s_write_pos + FRAME_HDR_SIZE + (uint32_t)len, crc_b, sizeof(crc_b));
    if (st != PADDLE_JOURNAL_OK) return st;

    s_write_pos += need;
    s_event_count += 1;
    s_next_sequence += 1;
    s_dirty = true;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_checkpoint(void) {
    if (!s_inited) return PADDLE_JOURNAL_ERR_INVALID;
    if (!s_dirty) {
        s_committed_pos = s_write_pos;
        return PADDLE_JOURNAL_OK;
    }
    if (s_write_pos + CP_SIZE > s_cfg.region_size_bytes) {
        s_overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }
    uint8_t cp[CP_SIZE];
    cp[0] = (uint8_t)CP_MAGIC0;
    cp[1] = (uint8_t)CP_MAGIC1;
    wr_u32_le(&cp[2], s_event_count);
    wr_u32_le(&cp[6], s_next_sequence);
    uint16_t crc = crc16_placeholder_tbd(cp, 10);
    wr_u16_le(&cp[10], crc);

    paddle_journal_status_t st = qspi_write_region(s_write_pos, cp, sizeof(cp));
    if (st != PADDLE_JOURNAL_OK) return st;
    st = (paddle_qspi_sync() == PADDLE_QSPI_OK) ? PADDLE_JOURNAL_OK : PADDLE_JOURNAL_ERR_IO;
    if (st != PADDLE_JOURNAL_OK) return st;

    s_write_pos += CP_SIZE;
    s_committed_pos = s_write_pos;
    s_dirty = false;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_flash_journal_get_info(paddle_flash_journal_info_t *out) {
    if (out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    if (!s_cfg_set) return PADDLE_JOURNAL_ERR_INVALID;
    out->schema_version = 0; /* DRAFT/TBD */
    out->event_count = s_event_count;
    out->next_sequence = s_next_sequence;
    out->usable_bytes = s_cfg.region_size_bytes;
    out->used_bytes = s_write_pos;
    out->overflowed = s_overflowed;
    out->dirty = s_dirty;
    out->recovered_from_power_loss = s_recovered_from_power_loss;
    return s_inited ? PADDLE_JOURNAL_OK : PADDLE_JOURNAL_ERR_INVALID;
}

paddle_journal_status_t paddle_flash_journal_format(void) {
    if (!s_cfg_set) return PADDLE_JOURNAL_ERR_INVALID;
    /* DRAFT/TBD: explicit confirmation/authorization required in real use. */
    uint32_t erase_unit = s_cfg.erase_unit_bytes ? s_cfg.erase_unit_bytes : 4096u;
    /* Erase full region in erase-unit chunks. */
    for (uint32_t off = 0; off < s_cfg.region_size_bytes; off += erase_unit) {
        uint32_t len = erase_unit;
        if (off + len > s_cfg.region_size_bytes) len = s_cfg.region_size_bytes - off;
        /* If tail is not erase-aligned, this is a config problem; fail. */
        if (len != erase_unit) return PADDLE_JOURNAL_ERR_INVALID;
        paddle_qspi_status_t qst = paddle_qspi_erase(s_cfg.region_addr + off, len);
        if (qst != PADDLE_QSPI_OK) return PADDLE_JOURNAL_ERR_IO;
    }
    reset_runtime();
    s_inited = true; /* formatted empty journal is initialized */
    return PADDLE_JOURNAL_OK;
}

/* --- Test helpers (host-only, not in public header) --- */
void paddle_flash_journal_test_reset_state(void) {
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg_set = false;
    s_inited = false;
    reset_runtime();
}

void paddle_flash_journal_test_simulate_reboot(void) {
    /* Lose runtime state; flash contents remain in mock. */
    s_inited = false;
    reset_runtime();
}
