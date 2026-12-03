/**
 * DRAFT append-only session journal (RAM-backed mock/store) for host tests.
 *
 * DRAFT / NOT FROZEN:
 * - Storage is a static RAM buffer (simulates flash). In real firmware this
 *   would be replaced by a QSPI/FS-backed implementation.
 * - CRC/checkpoint are simplified placeholders (TBD). See comments below.
 * - Recovery scan is a simple linear scan of framed records/checkpoints.
 *
 * Goals (per docs/paddle.md §5 and journal.h):
 * - append-only behavior
 * - CRC/checkpoint placeholders clearly marked TBD
 * - recovery scan on init
 * - overflow flag set when full
 * - never overwrite committed semantics (committed = last checkpointed data)
 */
#include "journal.h"

#include <string.h>

#include "firmware/protocol/candidate_event_v0.h"

/* RAM-backed store (draft). */
#ifndef PADDLE_JOURNAL_RAM_SIZE
#define PADDLE_JOURNAL_RAM_SIZE (64U * 1024U) /* 64 KiB draft */
#endif

static uint8_t s_buf[PADDLE_JOURNAL_RAM_SIZE];

/* Journal state */
static uint32_t s_schema_version = 0; /* set on init / first use (draft) */
static uint32_t s_event_count = 0;
static uint32_t s_next_sequence = 0;
static uint32_t s_write_pos = 0;       /* end of current (possibly uncommitted) written area */
static uint32_t s_committed_pos = 0;   /* bytes [0..s_committed_pos) are committed/immutable */
static bool s_overflowed = false;
static bool s_dirty = false;           /* uncommitted appends exist */
static bool s_inited = false;

/* Simple framing helpers (draft, little-endian) */
static void wr_u16_le_local(uint8_t *b, uint16_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)(v >> 8);
}
static uint16_t rd_u16_le_local(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}
static void wr_u32_le_local(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
}
static uint32_t rd_u32_le_local(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/*
 * TBD: CRC placeholder. Replace with protocol-final CRC (e.g. CCITT-FALSE)
 * once frozen. For now use a simple XOR-fold checksum to detect obvious corruption.
 */
static uint16_t crc16_placeholder_tbd(const uint8_t *data, size_t len) {
    /* TBD placeholder (NOT FINAL) */
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/* Record frame format (draft): [u16 len][len bytes payload][u16 crc_over(len||payload?)] 
 * For simplicity: crc covers payload only (placeholder). */
#define FRAME_HDR_SIZE 2u
#define FRAME_CRC_SIZE 2u

/* Checkpoint frame format (draft): 
 * magic[2] = "CP" (0x43,0x50), u32 event_count, u32 next_sequence, u16 crc_over(prev fields)
 * Total = 2 + 4 + 4 + 2 = 12 bytes
 */
#define CP_MAGIC0 'C'
#define CP_MAGIC1 'P'
#define CP_SIZE 12u

static void reset_state(uint32_t schema_version_hint) {
    s_schema_version = schema_version_hint;
    s_event_count = 0;
    s_next_sequence = 0;
    s_write_pos = 0;
    s_committed_pos = 0;
    s_overflowed = false;
    s_dirty = false;
}

/*
 * Recovery scan (draft): linear scan from byte 0 up to scan_limit.
 * - Checkpoint frames: validated by placeholder CRC; on success they advance
 *   committed_pos and restore event_count/next_sequence.
 * - Event frames: [u16 len][payload][u16 crc_placeholder(payload)].
 * - Malformed/corrupt/incomplete frame stops scan (TBD: robust resync policy).
 *
 * This scan is intentionally simple: it proves append-only + recovery shape.
 * It does NOT parse payload schema; next_sequence is the recovered counter.
 */
static void recovery_scan(uint32_t scan_limit) {
    uint32_t pos = 0;
    uint32_t evc = 0;
    uint32_t nxt = 0;
    uint32_t committed = 0;
    uint32_t last_good = 0;

    if (scan_limit > (uint32_t)PADDLE_JOURNAL_RAM_SIZE) {
        scan_limit = (uint32_t)PADDLE_JOURNAL_RAM_SIZE;
    }

    while (pos + FRAME_HDR_SIZE + FRAME_CRC_SIZE <= scan_limit) {
        /* Checkpoint frame? */
        if (pos + CP_SIZE <= scan_limit &&
            s_buf[pos] == (uint8_t)CP_MAGIC0 && s_buf[pos + 1] == (uint8_t)CP_MAGIC1) {
            uint16_t got = rd_u16_le_local(&s_buf[pos + 10]);
            uint16_t exp = crc16_placeholder_tbd(&s_buf[pos], 10);
            if (got != exp) {
                break; /* corrupt checkpoint => stop (TBD) */
            }
            evc = rd_u32_le_local(&s_buf[pos + 2]);
            nxt = rd_u32_le_local(&s_buf[pos + 6]);
            pos += CP_SIZE;
            committed = pos;
            last_good = pos;
            continue;
        }

        /* Event frame */
        uint16_t rec_len = rd_u16_le_local(&s_buf[pos]);
        if (rec_len == 0 || rec_len > 4096u) {
            break;
        }
        uint32_t frame_size = (uint32_t)FRAME_HDR_SIZE + (uint32_t)rec_len + (uint32_t)FRAME_CRC_SIZE;
        if (pos + frame_size > scan_limit) {
            break; /* incomplete */
        }
        uint16_t crc_got = rd_u16_le_local(&s_buf[pos + FRAME_HDR_SIZE + rec_len]);
        uint16_t crc_exp = crc16_placeholder_tbd(&s_buf[pos + FRAME_HDR_SIZE], rec_len);
        if (crc_got != crc_exp) {
            break; /* corrupt */
        }
        evc += 1;
        nxt += 1; /* draft: monotonic counter; payload seq parsing TBD */
        pos += frame_size;
        last_good = pos;
    }

    s_event_count = evc;
    s_next_sequence = nxt;
    s_write_pos = last_good;
    s_committed_pos = committed;
    /* Any valid data after committed_pos is uncommitted; never overwrite committed_pos. */
    s_dirty = (s_write_pos > s_committed_pos);
}

paddle_journal_status_t paddle_journal_init(void) {
    if (!s_inited) {
        /*
         * First init in this process: s_buf is static storage. For host tests
         * this allows simulating reboot by resetting runtime state while keeping
         * buffer contents (see paddle_journal_test_simulate_reboot). We scan the
         * whole buffer; an all-zero fresh buffer yields no valid frames.
         */
        s_inited = true;
        reset_state(0);
        recovery_scan((uint32_t)PADDLE_JOURNAL_RAM_SIZE);
        return PADDLE_JOURNAL_OK;
    }

    /* Re-init: rescan up to current write position (or full buffer) to be safe. */
    recovery_scan((uint32_t)PADDLE_JOURNAL_RAM_SIZE);
    return PADDLE_JOURNAL_OK;
}

/* --- Test helpers (host-only mock) --------------------------------------- */

/* Reset runtime state only; keep buffer bytes. Next init() rescans buffer. */
void paddle_journal_test_simulate_reboot(void) {
    s_inited = false;
    reset_state(0);
}

/* Full reset: clear buffer and runtime state (fresh empty store). */
void paddle_journal_test_reset_all(void) {
    memset(s_buf, 0, sizeof(s_buf));
    s_inited = false;
    reset_state(0);
}

/* Expose buffer for tests that need to corrupt bytes / inspect raw storage. */
uint8_t *paddle_journal_test_buffer(void) { return s_buf; }
uint32_t paddle_journal_test_buffer_size(void) { return (uint32_t)PADDLE_JOURNAL_RAM_SIZE; }
uint32_t paddle_journal_test_committed_pos(void) { return s_committed_pos; }

paddle_journal_status_t paddle_journal_append_event(const uint8_t *record, size_t len) {
    if (!s_inited) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    if (record == NULL || len == 0) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    if (len > 4096) {
        /* draft cap */
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* Never overwrite committed data: append starts at s_write_pos (>= s_committed_pos by design) */
    uint32_t need = (uint32_t)(FRAME_HDR_SIZE + len + FRAME_CRC_SIZE);
    if (s_write_pos + need > (uint32_t)PADDLE_JOURNAL_RAM_SIZE) {
        s_overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }

    /* Write frame: [len][payload][crc] */
    wr_u16_le_local(&s_buf[s_write_pos], (uint16_t)len);
    memcpy(&s_buf[s_write_pos + FRAME_HDR_SIZE], record, len);
    uint16_t crc = crc16_placeholder_tbd(record, len);
    wr_u16_le_local(&s_buf[s_write_pos + FRAME_HDR_SIZE + len], crc);

    s_write_pos += need;
    s_event_count += 1;
    s_next_sequence += 1; /* draft: caller does not pass seq; we increment */
    s_dirty = true;

    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_journal_append_candidate_event_v0(const paddle_candidate_event_v0_t *ev) {
    /* DRAFT/TBD: wires candidate_event_v0 codec (encode + CRC-16 placeholder)
     * into the journal append path. CRC parameters are NOT protocol-final. */
    if (ev == NULL) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    uint8_t record[PADDLE_CE_V0_SIZE];
    if (paddle_candidate_event_v0_encode(record, ev) != 0) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }

    /* Validation: CRC placeholder must verify before append (TBD final CRC). */
    int crc_ok = paddle_candidate_event_v0_verify_crc_placeholder(record);
    if (crc_ok != 1) {
        return PADDLE_JOURNAL_ERR_CORRUPT;
    }

    return paddle_journal_append_event(record, PADDLE_CE_V0_SIZE);
}

paddle_journal_status_t paddle_journal_checkpoint(void) {
    if (!s_inited) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    if (!s_dirty) {
        /* Nothing to checkpoint; still update committed_pos to write_pos (idempotent) */
        s_committed_pos = s_write_pos;
        return PADDLE_JOURNAL_OK;
    }

    uint32_t need = CP_SIZE;
    if (s_write_pos + need > (uint32_t)PADDLE_JOURNAL_RAM_SIZE) {
        s_overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }

    /* Write checkpoint: magic, event_count, next_sequence, crc */
    s_buf[s_write_pos + 0] = (uint8_t)CP_MAGIC0;
    s_buf[s_write_pos + 1] = (uint8_t)CP_MAGIC1;
    wr_u32_le_local(&s_buf[s_write_pos + 2], s_event_count);
    wr_u32_le_local(&s_buf[s_write_pos + 6], s_next_sequence);
    uint16_t crc = crc16_placeholder_tbd(&s_buf[s_write_pos], 10);
    wr_u16_le_local(&s_buf[s_write_pos + 10], crc);

    s_write_pos += need;
    s_committed_pos = s_write_pos;
    s_dirty = false;

    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_journal_get_info(paddle_journal_info_t *out) {
    if (!s_inited || out == NULL) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    out->schema_version = s_schema_version;
    out->event_count = s_event_count;
    out->next_sequence = s_next_sequence;
    out->usable_bytes = (uint32_t)PADDLE_JOURNAL_RAM_SIZE;
    out->used_bytes = s_write_pos;
    out->overflowed = s_overflowed;
    out->dirty = s_dirty;
    return PADDLE_JOURNAL_OK;
}