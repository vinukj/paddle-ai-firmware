/*
 * DRAFT / TBD — Host smoke tests for populating BLE session index entries from
 * session_file/recorder metadata (RAM-backed).
 *
 * Covers:
 * - paddle_ble_session_index_entry_from_session_file() bounds/invalid args
 * - Mapping from session_file header/info/trailer metadata to BLE index entry
 * - paddle_ble_session_index_upsert_from_session_file() insert/update/bounds
 *
 * NOT protocol-final: UUIDs, layouts, CRC/digest mappings, and state mapping are
 * DRAFT/TBD placeholders and must be frozen in protocol/.
 *
 * Compile/run from repo root:
 *   cc -std=c11 -Wall -Wextra -Wpedantic -I. \
 *     firmware/ble/ble_service.c \
 *     firmware/ble/ble_session_index.c \
 *     firmware/storage/session_file.c \
 *     firmware/protocol/session_header_v0.c \
 *     firmware/protocol/candidate_event_v0.c \
 *     firmware/protocol/session_trailer_v0.c \
 *     firmware/tests/test_ble_session_index_from_session_file.c \
 *     -o /tmp/test_ble_session_index_from_session_file && \
 *     /tmp/test_ble_session_index_from_session_file
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "firmware/ble/ble_service.h"
#include "firmware/storage/session_file.h"

static void make_header(paddle_session_header_v0_t *hdr, uint8_t uuid_seed, uint64_t start_ms) {
    memset(hdr, 0, sizeof(*hdr));
    memcpy(hdr->header_magic, "PDSH", 4);
    hdr->header_version = 0;
    hdr->schema_version = 0;
    hdr->protocol_version = 0;
    hdr->record_size_bytes = PADDLE_CE_V0_SIZE;
    hdr->session_start_unix_ms = start_ms;
    for (size_t i = 0; i < sizeof(hdr->device_session_uuid); ++i) {
        hdr->device_session_uuid[i] = (uint8_t)(uuid_seed + (uint8_t)i);
    }
}

static void make_event(paddle_candidate_event_v0_t *ev, uint32_t seq) {
    memset(ev, 0, sizeof(*ev));
    ev->schema_version = 0;
    ev->event_flags = 0;
    ev->event_sequence = seq;
    ev->event_start_ms = 1000u + seq; /* DRAFT/TBD */
    ev->total_event_duration_ms = 100u;
}

static void make_trailer(paddle_session_trailer_v0_t *tr,
                         const paddle_session_header_v0_t *hdr,
                         uint8_t session_status,
                         uint32_t crc32_placeholder) {
    memset(tr, 0, sizeof(*tr));
    memcpy(tr->trailer_magic, "PDST", 4);
    tr->trailer_version = 0;
    tr->schema_version = hdr->schema_version;
    tr->session_status = session_status;
    memcpy(tr->device_session_uuid, hdr->device_session_uuid, sizeof(tr->device_session_uuid));
    tr->session_crc32_placeholder = crc32_placeholder;
}

static void test_from_session_file_bounds(void) {
    paddle_ble_session_index_entry_t out;
    uint8_t buf[512];
    paddle_session_file_t sf;

    memset(&out, 0xAA, sizeof(out));
    assert(paddle_ble_session_index_entry_from_session_file(NULL, NULL, false) == -1);
    assert(paddle_ble_session_index_entry_from_session_file(&out, NULL, false) == -1);

    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    assert(paddle_ble_session_index_entry_from_session_file(NULL, &sf, false) == -1);

    /* DRAFT/TBD: invalid buffer/cap invariants are rejected. */
    sf.buf = NULL;
    sf.cap = 16u;
    sf.committed_pos = 0u;
    sf.write_pos = 0u;
    assert(paddle_ble_session_index_entry_from_session_file(&out, &sf, false) == -1);

    sf.buf = buf;
    sf.cap = (uint32_t)sizeof(buf);
    sf.committed_pos = sf.cap + 1u;
    sf.write_pos = sf.cap + 1u;
    assert(paddle_ble_session_index_entry_from_session_file(&out, &sf, false) == -1);

    sf.committed_pos = 4u;
    sf.write_pos = 2u;
    assert(paddle_ble_session_index_entry_from_session_file(&out, &sf, false) == -1);
}

static void test_from_session_file_header_only(void) {
    uint8_t buf[1024];
    paddle_session_file_t sf;
    paddle_session_header_v0_t hdr;
    paddle_ble_session_index_entry_t entry;

    memset(buf, 0, sizeof(buf));
    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    make_header(&hdr, 0x10, 0x1122334455667788ULL); /* DRAFT/TBD: trunc to uint32 */
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);

    memset(&entry, 0xCC, sizeof(entry));
    assert(paddle_ble_session_index_entry_from_session_file(&entry, &sf, true) == 0);

    assert(memcmp(entry.session_id, hdr.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(entry.start_ms == 0x55667788u); /* DRAFT/TBD truncation mapping */
    assert(entry.end_ms == 0u);
    assert(entry.event_count == 0u);
    assert(entry.byte_length == sf.committed_pos);
    assert(entry.first_sequence == 0u);
    assert(entry.last_sequence == 0u);
    assert(entry.state == PADDLE_BLE_SESSION_STATE_RECORDING);
    assert(entry.synced == true);
    for (size_t i = 0; i < PADDLE_BLE_SESSION_DIGEST_LEN; ++i) {
        assert(entry.content_digest[i] == 0u);
    }
}

static void test_from_session_file_events_and_trailer(void) {
    uint8_t buf[4096];
    paddle_session_file_t sf;
    paddle_session_header_v0_t hdr;
    paddle_session_trailer_v0_t tr;
    paddle_ble_session_index_entry_t entry;

    memset(buf, 0, sizeof(buf));
    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    make_header(&hdr, 0x20, 1000u);
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);

    for (uint32_t seq = 7; seq <= 9; ++seq) {
        paddle_candidate_event_v0_t ev;
        make_event(&ev, seq);
        assert(paddle_session_file_append_event(&sf, &ev) == PADDLE_JOURNAL_OK);
    }

    make_trailer(&tr, &hdr, 1u /* DRAFT/TBD completed */, 0xA1B2C3D4u);
    tr.final_event_count = sf.event_count;
    tr.first_event_seq = sf.first_event_seq;
    tr.last_event_seq = sf.last_event_seq;
    tr.session_bytes = sf.write_pos + PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_ST_V0_SIZE;
    assert(paddle_session_file_write_trailer(&sf, &tr) == PADDLE_JOURNAL_OK);

    assert(paddle_ble_session_index_entry_from_session_file(&entry, &sf, false) == 0);
    assert(memcmp(entry.session_id, hdr.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(entry.event_count == 3u);
    assert(entry.byte_length == sf.committed_pos);
    assert(entry.first_sequence == 7u);
    assert(entry.last_sequence == 9u);
    assert(entry.state == PADDLE_BLE_SESSION_STATE_COMPLETE);
    assert(entry.synced == false);
    /* DRAFT/TBD: digest first 4 bytes mirror trailer.session_crc32_placeholder LE. */
    assert(entry.content_digest[0] == 0xD4u);
    assert(entry.content_digest[1] == 0xC3u);
    assert(entry.content_digest[2] == 0xB2u);
    assert(entry.content_digest[3] == 0xA1u);
    for (size_t i = 4; i < PADDLE_BLE_SESSION_DIGEST_LEN; ++i) {
        assert(entry.content_digest[i] == 0u);
    }
}

static void test_from_session_file_overflow_and_incomplete(void) {
    uint8_t buf[4096];
    paddle_session_file_t sf;
    paddle_session_header_v0_t hdr;
    paddle_session_trailer_v0_t tr;
    paddle_ble_session_index_entry_t entry;

    /* Overflowed session should map to OVERFLOWED even if trailer written. */
    memset(buf, 0, sizeof(buf));
    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    make_header(&hdr, 0x30, 2000u);
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);
    sf.overflowed = true; /* DRAFT/TBD: simulate overflow metadata */
    make_trailer(&tr, &hdr, 2u /* DRAFT/TBD: incomplete/overflow status */, 0u);
    tr.final_event_count = 0u;
    tr.session_bytes = sf.write_pos + PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_ST_V0_SIZE;
    assert(paddle_session_file_write_trailer(&sf, &tr) == PADDLE_JOURNAL_OK);
    assert(paddle_ble_session_index_entry_from_session_file(&entry, &sf, false) == 0);
    assert(entry.state == PADDLE_BLE_SESSION_STATE_OVERFLOWED);

    /* Non-completed, non-overflow trailer status maps conservatively to INCOMPLETE. */
    memset(buf, 0, sizeof(buf));
    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    make_header(&hdr, 0x40, 3000u);
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);
    make_trailer(&tr, &hdr, 2u /* DRAFT/TBD: not-completed status */, 0u);
    tr.final_event_count = 0u;
    tr.session_bytes = sf.write_pos + PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_ST_V0_SIZE;
    assert(paddle_session_file_write_trailer(&sf, &tr) == PADDLE_JOURNAL_OK);
    assert(paddle_ble_session_index_entry_from_session_file(&entry, &sf, false) == 0);
    assert(entry.state == PADDLE_BLE_SESSION_STATE_INCOMPLETE);
}

static void test_upsert_from_session_file(void) {
    uint8_t buf_a[2048];
    uint8_t buf_b[2048];
    uint8_t buf_a2[2048];
    paddle_session_file_t sf_a;
    paddle_session_file_t sf_b;
    paddle_session_file_t sf_a2;
    paddle_session_header_v0_t hdr_a;
    paddle_session_header_v0_t hdr_b;
    paddle_ble_session_index_t idx;

    assert(paddle_ble_init() == 0);

    memset(buf_a, 0, sizeof(buf_a));
    memset(buf_b, 0, sizeof(buf_b));
    memset(buf_a2, 0, sizeof(buf_a2));
    assert(paddle_session_file_init(&sf_a, buf_a, (uint32_t)sizeof(buf_a)) == PADDLE_JOURNAL_OK);
    assert(paddle_session_file_init(&sf_b, buf_b, (uint32_t)sizeof(buf_b)) == PADDLE_JOURNAL_OK);
    assert(paddle_session_file_init(&sf_a2, buf_a2, (uint32_t)sizeof(buf_a2)) == PADDLE_JOURNAL_OK);

    make_header(&hdr_a, 0x50, 111u);
    make_header(&hdr_b, 0x60, 222u);
    assert(paddle_session_file_write_header(&sf_a, &hdr_a) == PADDLE_JOURNAL_OK);
    assert(paddle_session_file_write_header(&sf_b, &hdr_b) == PADDLE_JOURNAL_OK);

    /* Same UUID as A, different metadata/content (DRAFT/TBD upsert by session_id). */
    memcpy(&hdr_a, &hdr_a, sizeof(hdr_a)); /* no-op, keep uuid */
    make_header(&hdr_a, 0x50, 333u);
    assert(paddle_session_file_write_header(&sf_a2, &hdr_a) == PADDLE_JOURNAL_OK);
    {
        paddle_candidate_event_v0_t ev;
        make_event(&ev, 42u);
        assert(paddle_session_file_append_event(&sf_a2, &ev) == PADDLE_JOURNAL_OK);
    }

    assert(paddle_ble_session_index_upsert_from_session_file(&sf_a, false) == 0);
    assert(paddle_ble_session_index_upsert_from_session_file(&sf_b, true) == 0);
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == 2u);
    assert(idx.total_sessions == 2u);
    assert(idx.entries[0].synced == false);
    assert(idx.entries[1].synced == true);

    /* Upsert same session_id replaces entry (bounds-checked, no duplicate). */
    assert(paddle_ble_session_index_upsert_from_session_file(&sf_a2, true) == 0);
    paddle_ble_get_session_index(&idx);
    assert(idx.entry_count == 2u);
    assert(idx.total_sessions == 2u);
    assert(memcmp(idx.entries[0].session_id, hdr_a.device_session_uuid, PADDLE_BLE_SESSION_ID_LEN) == 0);
    assert(idx.entries[0].start_ms == 333u);
    assert(idx.entries[0].event_count == 1u);
    assert(idx.entries[0].synced == true);
}

static void test_upsert_bounds_and_uninitialized(void) {
    uint8_t buf[1024];
    paddle_session_file_t sf;
    paddle_session_header_v0_t hdr;

    /* Uninitialized service rejects upsert. */
    /* Use a fresh process-like state by checking init behavior; paddle_ble_init
     * is idempotent-ish in stub but we test invalid arg path separately. */
    memset(buf, 0, sizeof(buf));
    assert(paddle_session_file_init(&sf, buf, (uint32_t)sizeof(buf)) == PADDLE_JOURNAL_OK);
    make_header(&hdr, 0x70, 1u);
    assert(paddle_session_file_write_header(&sf, &hdr) == PADDLE_JOURNAL_OK);

    assert(paddle_ble_init() == 0);
    assert(paddle_ble_session_index_upsert_from_session_file(NULL, false) == -1);

    /* Fill to capacity with unique session IDs; next unique insert should fail. */
    assert(paddle_ble_init() == 0); /* reset state */
    for (uint16_t i = 0; i < PADDLE_BLE_MAX_SESSION_INDEX; ++i) {
        uint8_t b[1024];
        paddle_session_file_t sfi;
        paddle_session_header_v0_t hi;
        memset(b, 0, sizeof(b));
        assert(paddle_session_file_init(&sfi, b, (uint32_t)sizeof(b)) == PADDLE_JOURNAL_OK);
        make_header(&hi, (uint8_t)(0x80u + i), (uint64_t)(100u + i));
        assert(paddle_session_file_write_header(&sfi, &hi) == PADDLE_JOURNAL_OK);
        assert(paddle_ble_session_index_upsert_from_session_file(&sfi, false) == 0);
    }
    {
        uint8_t b[1024];
        paddle_session_file_t sfi;
        paddle_session_header_v0_t hi;
        memset(b, 0, sizeof(b));
        assert(paddle_session_file_init(&sfi, b, (uint32_t)sizeof(b)) == PADDLE_JOURNAL_OK);
        make_header(&hi, 0xFF, 999u);
        assert(paddle_session_file_write_header(&sfi, &hi) == PADDLE_JOURNAL_OK);
        assert(paddle_ble_session_index_upsert_from_session_file(&sfi, false) == -1);
    }
}

int main(void) {
    test_from_session_file_bounds();
    test_from_session_file_header_only();
    test_from_session_file_events_and_trailer();
    test_from_session_file_overflow_and_incomplete();
    test_upsert_from_session_file();
    test_upsert_bounds_and_uninitialized();
    puts("test_ble_session_index_from_session_file: PASS");
    return 0;
}
