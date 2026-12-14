/*
 * DRAFT / TBD — BLE session index helpers populated from session_file/recorder
 * metadata (RAM-backed). See docs/paddle.md §6, docs/hardware/ble-gatt-stub.md.
 *
 * Bounds-checked; non-blocking; no allocation; no radio/flash/sensor I/O.
 * Mappings and CRC/digest/state semantics are DRAFT/TBD and MUST be frozen in
 * protocol/ before any real sync implementation.
 */

#include "ble_service.h"

#include <string.h>

#include "../storage/session_file.h"

static void put_u32_le_local(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
    b[2] = (uint8_t)((v >> 16) & 0xFFu);
    b[3] = (uint8_t)((v >> 24) & 0xFFu);
}

int paddle_ble_session_index_entry_from_session_file(paddle_ble_session_index_entry_t *out,
                                                     const struct paddle_session_file *sf,
                                                     bool synced) {
    if (!out || !sf) return -1;
    // DRAFT/TBD: allow buf==NULL only when cap==0 and no bytes committed.
    if (!sf->buf && !sf->io && sf->cap != 0u) return -1;
    if (sf->committed_pos > sf->cap) return -1;
    if (sf->write_pos > sf->cap) return -1;
    if (sf->committed_pos > sf->write_pos) return -1;

    paddle_session_file_info_t info;
    if (paddle_session_file_get_info(sf, &info) != PADDLE_JOURNAL_OK) return -1;

    memset(out, 0, sizeof(*out));
    out->synced = synced;
    out->event_count = info.event_count;
    out->byte_length = info.committed_pos; // DRAFT/TBD: committed durable byte length
    out->first_sequence = sf->has_first_event_seq ? sf->first_event_seq : 0u;
    out->last_sequence = sf->has_first_event_seq ? sf->last_event_seq : 0u;

    if (info.overflowed) {
        out->state = PADDLE_BLE_SESSION_STATE_OVERFLOWED;
    } else if (info.trailer_written) {
        out->state = PADDLE_BLE_SESSION_STATE_COMPLETE;
    } else if (info.header_written) {
        out->state = PADDLE_BLE_SESSION_STATE_RECORDING;
    } else {
        out->state = PADDLE_BLE_SESSION_STATE_UNKNOWN;
    }

    if (info.header_written) {
        paddle_session_header_v0_t hdr;
        uint32_t next_off = 0u;
        if (paddle_session_file_read_header(sf, 0u, &hdr, &next_off) == PADDLE_JOURNAL_OK) {
            memcpy(out->session_id, hdr.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN);
            // DRAFT/TBD: start_ms is uint32_t in BLE index; session_start_unix_ms is uint64_t.
            out->start_ms = (uint32_t)(hdr.session_start_unix_ms & 0xFFFFFFFFu);
        }
    }

    if (info.trailer_written) {
        paddle_session_trailer_v0_t tr;
        uint32_t next_off = 0u;
        if (paddle_session_file_read_trailer(sf, 0u, &tr, &next_off) == PADDLE_JOURNAL_OK) {
            // DRAFT/TBD: map trailer digest placeholder into first 4 bytes of BLE digest.
            put_u32_le_local(out->content_digest, tr.session_crc32_placeholder);
            // DRAFT/TBD: if trailer reports overflow/incomplete status, reflect conservatively.
            // session_status semantics are DRAFT/TBD; only override to INCOMPLETE for nonzero
            // status values that are not "completed" (1) when not already overflowed.
            if (!info.overflowed && tr.session_status != 0u && tr.session_status != 1u) {
                out->state = PADDLE_BLE_SESSION_STATE_INCOMPLETE;
            }
        }
    }

    return 0;
}

int paddle_ble_session_index_upsert_from_session_file(const struct paddle_session_file *sf,
                                                      bool synced) {
    paddle_ble_session_index_entry_t entry;
    if (paddle_ble_session_index_entry_from_session_file(&entry, sf, synced) != 0) {
        return -1;
    }
    return paddle_ble_session_index_upsert_entry(&entry);
}
