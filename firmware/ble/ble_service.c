#include "ble_service.h"

#include <stdio.h>
#include <string.h>

#include "../storage/session_file.h"

// DRAFT BLE stub implementation.
// NON-BLOCKING CONTRACT: no busy waits, no blocking BLE calls, no flash writes,
// and no sensor acquisition work in these functions. Real stack integration must
// preserve this property (docs/paddle.md §6, §5).
//
// TODO(Phase 0 BLE spike): select and integrate Adafruit Bluefruit nRF52 or
// ArduinoBLE after coexistence testing. Likely integration points:
//   - init: configure stack, GATT service/characteristics, security/capabilities
//   - start/stop advertising: begin/end GAP advertising with session/device data
//   - poll: process BLE events, resume/transfer state machine, enqueue chunks
// Keep radio/stack callbacks short; defer heavy work to poll/journal tasks.

typedef struct {
    bool initialized;
    bool advertising;
    bool connected;
    uint16_t mtu; // negotiated ATT MTU; 0 unknown
    paddle_ble_error_t last_error;
    paddle_ble_device_info_t device_info;
    paddle_ble_session_index_t session_index;
    paddle_ble_transfer_status_t transfer_status;
} paddle_ble_state_t;

typedef struct {
    paddle_ble_notify_outbox_entry_t entries[PADDLE_BLE_NOTIFY_OUTBOX_CAP];
    uint16_t head;
    uint16_t tail;
    uint16_t count;
    uint16_t enqueued_total;
    uint16_t dequeued_total;
    uint16_t dropped_backpressure;
    uint16_t last_payload_len;
} paddle_ble_notify_outbox_t;

static paddle_ble_state_t g_ble;
static paddle_ble_notify_outbox_t g_notify_outbox;

// DRAFT/TBD: attached chunk-read source. Not owned; pointer must remain valid
// while attached. Supports RAM and session_file-backed committed bytes.
typedef struct {
    paddle_ble_transfer_source_kind_t kind;
    uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN];
    const uint8_t *data;
    const paddle_session_file_t *sf; /* non-NULL for io/flash-backed sessions */
    uint32_t len;
} paddle_ble_transfer_source_t;

static paddle_ble_transfer_source_t g_transfer_source;

// Draft GATT service descriptor placeholder. UUIDs/properties/sizes are TBD.
// TODO(Phase 2): finalize characteristic properties, security, MTU, and payload
// encoding in protocol/ before wiring to a real GATT stack.
static const paddle_ble_gatt_char_desc_t g_paddle_gatt_chars[] = {
    {PADDLE_BLE_UUID_CHAR_DEVICE_INFO,      PADDLE_BLE_GATT_PROP_READ,                PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX},
    {PADDLE_BLE_UUID_CHAR_SESSION_INDEX,    PADDLE_BLE_GATT_PROP_READ | PADDLE_BLE_GATT_PROP_NOTIFY, PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX},
    {PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, PADDLE_BLE_GATT_PROP_WRITE | PADDLE_BLE_GATT_PROP_NOTIFY, PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD},
    {PADDLE_BLE_UUID_CHAR_DATA_CHUNK,       PADDLE_BLE_GATT_PROP_NOTIFY,              244u /* TODO: derive from negotiated MTU */},
    {PADDLE_BLE_UUID_CHAR_STATUS_ERROR,     PADDLE_BLE_GATT_PROP_READ | PADDLE_BLE_GATT_PROP_NOTIFY, 32u},
};

static const paddle_ble_gatt_service_desc_t g_paddle_gatt_service = {
    PADDLE_BLE_UUID_SERVICE_PADDLE,
    g_paddle_gatt_chars,
    sizeof(g_paddle_gatt_chars) / sizeof(g_paddle_gatt_chars[0]),
};

static bool g_gatt_service_initialized = false;

static uint16_t clamp_u16(uint16_t v, uint16_t lo, uint16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint16_t effective_att_mtu(void) {
    // DRAFT/TBD: 0 means MTU unknown/not negotiated yet. In that state we use a
    // permissive stub cap (PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX) to preserve
    // existing draft behavior; once negotiated, clamp to ATT MTU bounds.
    if (g_ble.mtu == 0u) return 0u;
    return clamp_u16(g_ble.mtu, PADDLE_BLE_ATT_MTU_DEFAULT, PADDLE_BLE_ATT_MTU_MAX);
}

static void notify_outbox_reset(void) {
    memset(&g_notify_outbox, 0, sizeof(g_notify_outbox));
}

static void notify_outbox_get_status_internal(paddle_ble_notify_outbox_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->depth = g_notify_outbox.count;
    out->capacity = PADDLE_BLE_NOTIFY_OUTBOX_CAP;
    out->enqueued_total = g_notify_outbox.enqueued_total;
    out->dequeued_total = g_notify_outbox.dequeued_total;
    out->dropped_backpressure = g_notify_outbox.dropped_backpressure;
    out->last_payload_len = g_notify_outbox.last_payload_len;
    out->backpressure = g_notify_outbox.count >= PADDLE_BLE_NOTIFY_OUTBOX_CAP;
}

static void set_default_device_info(paddle_ble_device_info_t *info) {
    if (!info) return;
    memset(info, 0, sizeof(*info));
    // TODO(Phase 1/2): replace placeholders with board/device identity, build
    // version, protocol/schema versions, battery, and capability bits.
    for (size_t i = 0; i < PADDLE_BLE_DEVICE_ID_LEN; ++i) {
        info->device_id[i] = (uint8_t)(i + 1);
    }
    snprintf(info->firmware_version, sizeof(info->firmware_version), "%s", "0.0.0-draft");
    snprintf(info->hardware_revision, sizeof(info->hardware_revision), "%s", "xiao-nrf52840");
    info->protocol_version = 0; // TODO(protocol): freeze protocol version.
    info->schema_version = 0;   // TODO(protocol): wire to candidate/session schema.
    info->battery_percent = 0xFF; // unknown
    info->capability_flags = 0; // TODO: set IMU/PDM/flash/BLE/resume capability bits.
}

static void set_default_session_index(paddle_ble_session_index_t *index) {
    if (!index) return;
    memset(index, 0, sizeof(*index));
    // TODO(Phase 1/2): populate from journal/session metadata. Sessions must be
    // immutable/addressable by sequence/range for resumable sync.
    index->total_sessions = 0;
    index->newest_sequence_hint = 0;
    index->oldest_index = 0;
    index->entry_count = 0;
}

static void set_default_transfer_status(paddle_ble_transfer_status_t *status) {
    if (!status) return;
    memset(status, 0, sizeof(*status));
    status->sync_state = PADDLE_BLE_SYNC_IDLE;
    status->last_error = PADDLE_BLE_ERR_NONE;
    status->resume_cursor = 0;
    status->expected_bytes = 0;
    status->transferred_bytes = 0;
}

const paddle_ble_gatt_service_desc_t *paddle_ble_gatt_get_service_desc(void) {
    return &g_paddle_gatt_service;
}

int paddle_ble_gatt_service_init(void) {
    // TODO(Phase 0/2 BLE spike): register service/characteristics with selected
    // BLE stack. Keep registration deterministic and non-blocking; do not touch
    // IMU sampling, PDM, or flash journal paths.
    g_gatt_service_initialized = true;
    return 0;
}

int paddle_ble_gatt_poll(void) {
    if (!g_ble.initialized || !g_gatt_service_initialized) {
        return -1;
    }

    // DRAFT/TBD: bounded, non-blocking notify outbox pacing. Real stack will
    // convert queued intents into ATT notifications/indications respecting MTU,
    // CCCD, and connection event budgets. Never block sensor acquisition or
    // journal commits.
    const uint16_t max_drain_per_poll = 1u; // DRAFT/TBD pacing knob
    uint16_t drained = 0u;
    while (drained < max_drain_per_poll && g_notify_outbox.count > 0u) {
        if (!g_ble.connected) {
            // DRAFT/TBD: retain queued notifications while disconnected; real
            // policy (drop/retain/expire) must be frozen in protocol/.
            break;
        }
        // DRAFT/TBD placeholder: pop one queued item as "sent" to prove bounded
        // non-blocking pacing. Real stack will handle ATT flow control/errors.
        (void)paddle_ble_notify_outbox_pop(NULL);
        drained++;
    }

    if (g_notify_outbox.count < PADDLE_BLE_NOTIFY_OUTBOX_CAP &&
        g_ble.last_error == PADDLE_BLE_ERR_BACKPRESSURE) {
        g_ble.last_error = PADDLE_BLE_ERR_NONE;
    }
    return 0;
}

int paddle_ble_get_session_index_page(const paddle_ble_session_index_query_t *query,
                                      paddle_ble_session_index_page_t *out) {
    if (!out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    if (!g_ble.initialized || !query) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }

    if (query->max_entries > PADDLE_BLE_MAX_SESSION_INDEX) {
        g_ble.last_error = PADDLE_BLE_ERR_OUT_OF_RANGE;
        return -1;
    }

    // DRAFT/TBD: paging is backed by the in-RAM g_ble.session_index snapshot.
    // `total_sessions` reflects the total sessions in that index (existing
    // semantics). `requested_offset` is treated as an index into the full session
    // list in current stored order (not a byte offset and not a filtered-list
    // offset) for DRAFT/TBD simplicity. TODO(protocol): freeze offset/cursor
    // semantics and stable ordering when backed by journal metadata.
    out->total_sessions = g_ble.session_index.total_sessions;
    out->offset = query->requested_offset;
    out->entry_count = 0;
    out->has_more = false;

    // DRAFT/TBD: include_synced==false skips entries where synced==true.
    // Synced filtering affects which entries are copied/considered for has_more,
    // but offset remains an index into the full stored list. TODO(protocol):
    // define filter semantics, ordering, and paging cursor behavior.
    const uint16_t total = g_ble.session_index.entry_count;
    for (uint16_t i = query->requested_offset; i < total; ++i) {
        const paddle_ble_session_index_entry_t *e = &g_ble.session_index.entries[i];
        if (!query->include_synced && e->synced) {
            continue;
        }
        if (out->entry_count < query->max_entries) {
            out->entries[out->entry_count] = *e;
            out->entry_count++;
        } else {
            out->has_more = true;
            break;
        }
    }

    // If we filled the page exactly at scan end without taking the else branch,
    // check remaining entries for any additional matching entry.
    if (!out->has_more && out->entry_count == query->max_entries && query->max_entries > 0u) {
        uint16_t scan_start = query->requested_offset;
        uint16_t matched = 0u;
        for (uint16_t i = scan_start; i < total; ++i) {
            const paddle_ble_session_index_entry_t *e = &g_ble.session_index.entries[i];
            if (!query->include_synced && e->synced) {
                continue;
            }
            matched++;
            if (matched > query->max_entries) {
                out->has_more = true;
                break;
            }
        }
    }

    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return 0;
}

int paddle_ble_init(void) {
    memset(&g_ble, 0, sizeof(g_ble));
    set_default_device_info(&g_ble.device_info);
    set_default_session_index(&g_ble.session_index);
    set_default_transfer_status(&g_ble.transfer_status);
    memset(&g_transfer_source, 0, sizeof(g_transfer_source));
    g_transfer_source.kind = PADDLE_BLE_TRANSFER_SOURCE_NONE;
    notify_outbox_reset();

    // TODO(Phase 0 BLE spike): initialize selected BLE stack here. Keep init
    // deterministic and report failure without blocking forever.
    g_ble.initialized = true;
    g_ble.advertising = false;
    g_ble.connected = false;
    g_ble.mtu = 0; // DRAFT/TBD: unknown until ATT MTU exchange; effective default used for sizing.
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    g_gatt_service_initialized = false;
    (void)paddle_ble_gatt_service_init();
    return 0;
}

int paddle_ble_start_advertising(void) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    // TODO(Phase 2): configure advertising payload/scan response from device
    // info and session availability; start GAP advertising via selected stack.
    g_ble.advertising = true;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return 0;
}

int paddle_ble_stop_advertising(void) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    // TODO(Phase 2): stop GAP advertising via selected stack.
    g_ble.advertising = false;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return 0;
}

int paddle_ble_poll(void) {
    if (!g_ble.initialized) {
        return -1;
    }

    // TODO(Phase 2): non-blocking service loop:
    // - process BLE stack events/notifications
    // - advance transfer state machine (list/select/resume/chunk/verify/ack)
    // - enforce idempotent resume by (device_id, session_id, event_sequence)
    // - never mark synced/deleted until phone commits and ACKs
    // - validate all lengths/offsets/counts before allocation/copy
    // - keep source data until explicit user-authorized delete
    (void)paddle_ble_gatt_poll();
    return 0;
}

void paddle_ble_gatt_set_negotiated_mtu(uint16_t mtu) {
    // DRAFT/TBD: stack reports negotiated ATT MTU asynchronously; this hook keeps
    // stub behavior deterministic for tests and Phase 2 integration.
    if (mtu == 0u) {
        g_ble.mtu = 0u;
        return;
    }
    g_ble.mtu = clamp_u16(mtu, PADDLE_BLE_ATT_MTU_DEFAULT, PADDLE_BLE_ATT_MTU_MAX);
}

uint16_t paddle_ble_gatt_get_negotiated_mtu(void) {
    return g_ble.mtu;
}

void paddle_ble_gatt_set_connected(bool connected) {
    g_ble.connected = connected;
}

uint16_t paddle_ble_gatt_max_notify_payload(void) {
    uint16_t max_payload = PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX;
    uint16_t mtu = effective_att_mtu();
    if (mtu >= PADDLE_BLE_ATT_MTU_DEFAULT) {
        uint16_t mtu_payload = (mtu > PADDLE_BLE_ATT_NOTIFY_OVERHEAD)
                                   ? (uint16_t)(mtu - PADDLE_BLE_ATT_NOTIFY_OVERHEAD)
                                   : 0u;
        if (mtu_payload < max_payload) max_payload = mtu_payload;
    }
    if (max_payload > PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX) {
        max_payload = PADDLE_BLE_NOTIFY_OUTBOX_PAYLOAD_MAX;
    }
    return max_payload;
}

uint16_t paddle_ble_transfer_effective_chunk_size(uint16_t requested) {
    uint16_t max_payload = paddle_ble_gatt_max_notify_payload();
    uint16_t cap = PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES;
    if (max_payload < cap) cap = max_payload;
    if (cap == 0u) cap = 1u; // DRAFT/TBD: defensive floor; real stack should never hit.

    uint16_t sz = requested;
    if (sz == 0u) sz = cap;
    if (sz > cap) sz = cap;
    return sz;
}

void paddle_ble_notify_outbox_get_status(paddle_ble_notify_outbox_status_t *out) {
    notify_outbox_get_status_internal(out);
}

int paddle_ble_notify_outbox_peek(paddle_ble_notify_outbox_entry_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (g_notify_outbox.count == 0u) return -1;
    *out = g_notify_outbox.entries[g_notify_outbox.head];
    return 0;
}

int paddle_ble_notify_outbox_pop(paddle_ble_notify_outbox_entry_t *out) {
    if (g_notify_outbox.count == 0u) {
        if (out) memset(out, 0, sizeof(*out));
        return -1;
    }
    if (out) {
        *out = g_notify_outbox.entries[g_notify_outbox.head];
    }
    g_notify_outbox.head = (uint16_t)((g_notify_outbox.head + 1u) % PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    g_notify_outbox.count--;
    g_notify_outbox.dequeued_total++;
    return 0;
}

void paddle_ble_get_status(paddle_ble_status_t *out) {
    if (!out) return;
    out->initialized = g_ble.initialized;
    out->advertising = g_ble.advertising;
    out->connected = g_ble.connected;
    out->mtu = g_ble.mtu;
    out->last_error = g_ble.last_error;
    notify_outbox_get_status_internal(&out->notify_outbox);
}

void paddle_ble_get_device_info(paddle_ble_device_info_t *out) {
    if (!out) return;
    *out = g_ble.device_info;
}

void paddle_ble_get_session_index(paddle_ble_session_index_t *out) {
    if (!out) return;
    *out = g_ble.session_index;
}

void paddle_ble_get_transfer_status(paddle_ble_transfer_status_t *out) {
    if (!out) return;
    *out = g_ble.transfer_status;
}

#include "ble_gatt.h"

#include <string.h>

// DRAFT/TBD session index serialization/deserialization placeholders.
// - Explicit byte layout, little-endian, fixed-size buffers.
// - Version/checksum fields are placeholders; freeze in protocol/ before sync.
// - Bounds-checked: no allocation, no unbounded copies, rejects overflow.

#define ENTRY_SER_VER_OFFSET 0u
#define ENTRY_SER_FLAGS_OFFSET 1u
#define ENTRY_SER_STATE_OFFSET 2u
#define ENTRY_SER_RESERVED0_OFFSET 3u
#define ENTRY_SER_START_MS_OFFSET 4u
#define ENTRY_SER_END_MS_OFFSET 8u
#define ENTRY_SER_EVENT_COUNT_OFFSET 12u
#define ENTRY_SER_BYTE_LENGTH_OFFSET 16u
#define ENTRY_SER_FIRST_SEQ_OFFSET 20u
#define ENTRY_SER_LAST_SEQ_OFFSET 24u
#define ENTRY_SER_SESSION_ID_OFFSET 28u
#define ENTRY_SER_DIGEST_OFFSET (28u + PADDLE_BLE_SESSION_ID_LEN)
#define ENTRY_SER_CHECKSUM_OFFSET (ENTRY_SER_DIGEST_OFFSET + PADDLE_BLE_SESSION_DIGEST_LEN)
// Remaining bytes up to PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX are reserved/padding (TBD).

typedef enum {
    ENTRY_FLAG_SYNCED = 1u << 0,
} entry_flag_t;

static void put_u16_le(uint8_t *b, uint16_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
    b[2] = (uint8_t)((v >> 16) & 0xFFu);
    b[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint16_t get_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static uint32_t get_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static uint16_t checksum_placeholder(const uint8_t *data, size_t len) {
    // DRAFT/TBD: simple sum placeholder, NOT cryptographic and NOT protocol-final.
    uint32_t sum = 0;
    for (size_t i = 0; i < len; ++i) sum += data[i];
    return (uint16_t)(sum & 0xFFFFu);
}

int paddle_ble_session_index_query_validate(const paddle_ble_session_index_query_t *query) {
    if (!query) return -1;
    if (query->max_entries > PADDLE_BLE_MAX_SESSION_INDEX) return -1;
    // requested_offset is uint16_t; upper bound against total sessions is enforced
    // by caller/service when total is known. TODO(protocol): define paging limits.
    return 0;
}

int paddle_ble_session_index_upsert_entry(const paddle_ble_session_index_entry_t *entry) {
    if (!g_ble.initialized) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    if (!entry) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }
    if ((uint32_t)entry->state > (uint32_t)PADDLE_BLE_SESSION_STATE_OVERFLOWED) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }

    // DRAFT/TBD: upsert by session_id when non-zero; else append if space.
    bool have_id = false;
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        if (entry->session_id[i] != 0u) {
            have_id = true;
            break;
        }
    }

    if (have_id) {
        for (uint16_t i = 0; i < g_ble.session_index.entry_count &&
                             i < PADDLE_BLE_MAX_SESSION_INDEX; ++i) {
            if (memcmp(g_ble.session_index.entries[i].session_id, entry->session_id,
                       PADDLE_BLE_SESSION_ID_LEN) == 0) {
                g_ble.session_index.entries[i] = *entry;
                if (g_ble.session_index.total_sessions < g_ble.session_index.entry_count) {
                    g_ble.session_index.total_sessions = g_ble.session_index.entry_count;
                }
                if ((uint16_t)entry->last_sequence > g_ble.session_index.newest_sequence_hint) {
                    g_ble.session_index.newest_sequence_hint = (uint16_t)entry->last_sequence;
                }
                return 0;
            }
        }
    }

    if (g_ble.session_index.entry_count >= PADDLE_BLE_MAX_SESSION_INDEX) {
        g_ble.last_error = PADDLE_BLE_ERR_OUT_OF_RANGE;
        return -1;
    }

    uint16_t slot = g_ble.session_index.entry_count;
    g_ble.session_index.entries[slot] = *entry;
    g_ble.session_index.entry_count++;
    if (g_ble.session_index.total_sessions < g_ble.session_index.entry_count) {
        g_ble.session_index.total_sessions = g_ble.session_index.entry_count;
    }
    if ((uint16_t)entry->last_sequence > g_ble.session_index.newest_sequence_hint) {
        g_ble.session_index.newest_sequence_hint = (uint16_t)entry->last_sequence;
    }
    return 0;
}

int paddle_ble_session_index_find_entry(const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
                                        paddle_ble_session_index_entry_t *out) {
    if (!out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    if (!g_ble.initialized || !session_id) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }

    /* DRAFT/TBD: reject all-zero session_id as invalid/ambiguous (upsert treats
     * all-zero as "no id"). Bounds-checked linear scan over RAM snapshot only. */
    bool have_id = false;
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        if (session_id[i] != 0u) {
            have_id = true;
            break;
        }
    }
    if (!have_id) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return -1;
    }

    for (uint16_t i = 0; i < g_ble.session_index.entry_count &&
                         i < PADDLE_BLE_MAX_SESSION_INDEX; ++i) {
        if (memcmp(g_ble.session_index.entries[i].session_id, session_id,
                   PADDLE_BLE_SESSION_ID_LEN) == 0) {
            *out = g_ble.session_index.entries[i];
            return 0;
        }
    }

    return -1;
}

int paddle_ble_session_index_entry_serialize(uint8_t out[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX],
                                             const paddle_ble_session_index_entry_t *entry) {
    if (!out || !entry) return -1;
    if (ENTRY_SER_CHECKSUM_OFFSET + 2u > PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) return -1;
    if ((size_t)entry->state > 0xFFu) return -1;

    memset(out, 0, PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX);
    out[ENTRY_SER_VER_OFFSET] = (uint8_t)PADDLE_BLE_SESSION_INDEX_ENTRY_SER_VER;
    out[ENTRY_SER_FLAGS_OFFSET] = entry->synced ? ENTRY_FLAG_SYNCED : 0u;
    out[ENTRY_SER_STATE_OFFSET] = (uint8_t)entry->state;
    out[ENTRY_SER_RESERVED0_OFFSET] = 0u; // TODO(protocol): reserved/version flags

    put_u32_le(out + ENTRY_SER_START_MS_OFFSET, entry->start_ms);
    put_u32_le(out + ENTRY_SER_END_MS_OFFSET, entry->end_ms);
    put_u32_le(out + ENTRY_SER_EVENT_COUNT_OFFSET, entry->event_count);
    put_u32_le(out + ENTRY_SER_BYTE_LENGTH_OFFSET, entry->byte_length);
    put_u32_le(out + ENTRY_SER_FIRST_SEQ_OFFSET, entry->first_sequence);
    put_u32_le(out + ENTRY_SER_LAST_SEQ_OFFSET, entry->last_sequence);
    memcpy(out + ENTRY_SER_SESSION_ID_OFFSET, entry->session_id, PADDLE_BLE_SESSION_ID_LEN);
    memcpy(out + ENTRY_SER_DIGEST_OFFSET, entry->content_digest, PADDLE_BLE_SESSION_DIGEST_LEN);

    uint16_t csum = checksum_placeholder(out, ENTRY_SER_CHECKSUM_OFFSET);
    put_u16_le(out + ENTRY_SER_CHECKSUM_OFFSET, csum);
    // Trailing bytes remain zero (reserved/padding TBD).
    return 0;
}

int paddle_ble_session_index_entry_deserialize(paddle_ble_session_index_entry_t *entry,
                                               const uint8_t in[PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX]) {
    if (!entry || !in) return -1;
    if (ENTRY_SER_CHECKSUM_OFFSET + 2u > PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) return -1;

    uint8_t ver = in[ENTRY_SER_VER_OFFSET];
    if (ver != (uint8_t)PADDLE_BLE_SESSION_INDEX_ENTRY_SER_VER) {
        // TODO(protocol): support version negotiation/migration once frozen.
        return -1;
    }

    uint16_t expected = checksum_placeholder(in, ENTRY_SER_CHECKSUM_OFFSET);
    uint16_t got = get_u16_le(in + ENTRY_SER_CHECKSUM_OFFSET);
    if (expected != got) {
        return -1;
    }

    uint8_t state = in[ENTRY_SER_STATE_OFFSET];
    if (state > (uint8_t)PADDLE_BLE_SESSION_STATE_OVERFLOWED) {
        // TODO(protocol): define unknown-state handling; reject for draft safety.
        return -1;
    }

    memset(entry, 0, sizeof(*entry));
    entry->start_ms = get_u32_le(in + ENTRY_SER_START_MS_OFFSET);
    entry->end_ms = get_u32_le(in + ENTRY_SER_END_MS_OFFSET);
    entry->event_count = get_u32_le(in + ENTRY_SER_EVENT_COUNT_OFFSET);
    entry->byte_length = get_u32_le(in + ENTRY_SER_BYTE_LENGTH_OFFSET);
    entry->first_sequence = get_u32_le(in + ENTRY_SER_FIRST_SEQ_OFFSET);
    entry->last_sequence = get_u32_le(in + ENTRY_SER_LAST_SEQ_OFFSET);
    entry->state = (paddle_ble_session_state_t)state;
    entry->synced = (in[ENTRY_SER_FLAGS_OFFSET] & ENTRY_FLAG_SYNCED) != 0;
    memcpy(entry->session_id, in + ENTRY_SER_SESSION_ID_OFFSET, PADDLE_BLE_SESSION_ID_LEN);
    memcpy(entry->content_digest, in + ENTRY_SER_DIGEST_OFFSET, PADDLE_BLE_SESSION_DIGEST_LEN);
    return 0;
}

#define PAGE_SER_VER_OFFSET 0u
#define PAGE_SER_FLAGS_OFFSET 1u
#define PAGE_SER_TOTAL_OFFSET 2u
#define PAGE_SER_OFFSET_OFFSET 4u
#define PAGE_SER_COUNT_OFFSET 6u
#define PAGE_SER_RESERVED_OFFSET 8u
#define PAGE_SER_ENTRIES_OFFSET 12u
#define PAGE_SER_HEADER_SIZE 12u

int paddle_ble_session_index_page_serialize(uint8_t *out,
                                            size_t out_cap,
                                            size_t *out_len,
                                            const paddle_ble_session_index_page_t *page) {
    if (out_len) *out_len = 0;
    if (!out || !page) return -1;
    if (out_cap < PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;
    if (page->entry_count > PADDLE_BLE_MAX_SESSION_INDEX) return -1;
    if (page->offset > 0xFFFFu || page->total_sessions > 0xFFFFu || page->entry_count > 0xFFFFu) return -1;

    size_t needed = PAGE_SER_HEADER_SIZE + ((size_t)page->entry_count * PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) + 2u; // +2 checksum TBD
    if (needed > out_cap || needed > PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;

    memset(out, 0, needed);
    out[PAGE_SER_VER_OFFSET] = (uint8_t)PADDLE_BLE_SESSION_INDEX_PAGE_SER_VER;
    out[PAGE_SER_FLAGS_OFFSET] = page->has_more ? 1u : 0u;
    put_u16_le(out + PAGE_SER_TOTAL_OFFSET, page->total_sessions);
    put_u16_le(out + PAGE_SER_OFFSET_OFFSET, page->offset);
    put_u16_le(out + PAGE_SER_COUNT_OFFSET, page->entry_count);
    put_u16_le(out + PAGE_SER_RESERVED_OFFSET, 0u); // TODO(protocol): page flags/reserved

    size_t pos = PAGE_SER_ENTRIES_OFFSET;
    for (uint16_t i = 0; i < page->entry_count; ++i) {
        if (pos + PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX > out_cap) return -1;
        if (paddle_ble_session_index_entry_serialize(out + pos, &page->entries[i]) != 0) return -1;
        pos += PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX;
    }

    uint16_t csum = checksum_placeholder(out, pos);
    put_u16_le(out + pos, csum);
    pos += 2u;

    if (out_len) *out_len = pos;
    return 0;
}

int paddle_ble_session_index_page_deserialize(paddle_ble_session_index_page_t *page,
                                              const uint8_t *in,
                                              size_t in_len) {
    if (!page || !in) return -1;
    memset(page, 0, sizeof(*page));
    if (in_len < PAGE_SER_HEADER_SIZE + 2u) return -1;
    if (in_len > PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX) return -1;

    uint8_t ver = in[PAGE_SER_VER_OFFSET];
    if (ver != (uint8_t)PADDLE_BLE_SESSION_INDEX_PAGE_SER_VER) {
        return -1; // TODO(protocol): versioned migration
    }

    uint16_t total = get_u16_le(in + PAGE_SER_TOTAL_OFFSET);
    uint16_t offset = get_u16_le(in + PAGE_SER_OFFSET_OFFSET);
    uint16_t count = get_u16_le(in + PAGE_SER_COUNT_OFFSET);
    if (count > PADDLE_BLE_MAX_SESSION_INDEX) return -1;

    size_t needed = PAGE_SER_HEADER_SIZE + ((size_t)count * PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX) + 2u;
    if (needed > in_len) return -1;

    size_t csum_pos = needed - 2u;
    uint16_t expected = checksum_placeholder(in, csum_pos);
    uint16_t got = get_u16_le(in + csum_pos);
    if (expected != got) return -1;

    page->total_sessions = total;
    page->offset = offset;
    page->entry_count = count;
    page->has_more = (in[PAGE_SER_FLAGS_OFFSET] & 1u) != 0;

    size_t pos = PAGE_SER_ENTRIES_OFFSET;
    for (uint16_t i = 0; i < count; ++i) {
        if (paddle_ble_session_index_entry_deserialize(&page->entries[i], in + pos) != 0) {
            memset(page, 0, sizeof(*page));
            return -1;
        }
        pos += PADDLE_BLE_SESSION_INDEX_ENTRY_SERIALIZED_MAX;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// DRAFT: GATT read/notify/write handler stubs (non-blocking, bounds-checked).
// These do not touch radio/flash/sensor paths. Real stack callbacks must remain
// short and defer work to poll() (docs/paddle.md §5, §6).
// ---------------------------------------------------------------------------

static bool uuid_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    return strcmp(a, b) == 0;
}

static paddle_ble_gatt_status_t serialize_device_info_draft(uint8_t *out,
                                                            size_t out_cap,
                                                            size_t *out_len,
                                                            const paddle_ble_device_info_t *info) {
    // DRAFT/TBD layout placeholder. Do not treat as protocol-final.
    // Layout: [ver:u8][battery:u8][proto:u16le][schema:u16le][caps:u32le]
    //         [device_id[8]][fw_ver[16]][hw_rev[16]] = 50 bytes, zero-padded to max.
    const size_t draft_len = 50u;
    if (!out || !out_len || !info) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (out_cap < draft_len) return PADDLE_BLE_GATT_STATUS_NO_MEM;
    memset(out, 0, draft_len);
    out[0] = 0u; // DRAFT serialization version
    out[1] = info->battery_percent;
    put_u16_le(out + 2, info->protocol_version);
    put_u16_le(out + 4, info->schema_version);
    put_u32_le(out + 6, info->capability_flags);
    memcpy(out + 10, info->device_id, PADDLE_BLE_DEVICE_ID_LEN);
    memcpy(out + 18, info->firmware_version, PADDLE_BLE_FW_VERSION_LEN);
    memcpy(out + 34, info->hardware_revision, PADDLE_BLE_HW_REV_LEN);
    *out_len = draft_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t serialize_status_draft(uint8_t *out,
                                                       size_t out_cap,
                                                       size_t *out_len,
                                                       const paddle_ble_transfer_status_t *st,
                                                       paddle_ble_error_t last_error) {
    // DRAFT/TBD: [ver:u8][sync_state:u8][last_error:u16le][resume:u32le][expected:u32le][transferred:u32le]
    const size_t draft_len = 18u;
    if (!out || !out_len || !st) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (out_cap < draft_len) return PADDLE_BLE_GATT_STATUS_NO_MEM;
    memset(out, 0, draft_len);
    out[0] = 0u;
    out[1] = (uint8_t)st->sync_state;
    put_u16_le(out + 2, (uint16_t)last_error);
    put_u32_le(out + 4, st->resume_cursor);
    put_u32_le(out + 8, st->expected_bytes);
    put_u32_le(out + 12, st->transferred_bytes);
    *out_len = draft_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_gatt_handle_read(const char *char_uuid,
                                                     uint16_t att_offset,
                                                     uint8_t *out,
                                                     size_t out_cap,
                                                     size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!char_uuid || !out || !out_len) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    static uint8_t scratch[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
    size_t value_len = 0;
    paddle_ble_gatt_status_t st = PADDLE_BLE_GATT_STATUS_NOT_FOUND;

    if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_DEVICE_INFO)) {
        st = serialize_device_info_draft(scratch, sizeof(scratch), &value_len, &g_ble.device_info);
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_SESSION_INDEX)) {
        /* Static: page holds 8 entries (~0.6KB); handle_read runs on the
         * small BLE callback task stack as well as the loop task. */
        static paddle_ble_session_index_page_t page;
        paddle_ble_session_index_query_t q;
        memset(&q, 0, sizeof(q));
        q.requested_offset = g_ble.session_index.oldest_index;
        q.max_entries = PADDLE_BLE_MAX_SESSION_INDEX;
        q.include_synced = true;
        // DRAFT/TBD: paging is implemented over the in-RAM snapshot; not yet
        // journal-backed. TODO(Phase 2/protocol): page from journal metadata.
        if (paddle_ble_get_session_index_page(&q, &page) != 0) {
            return PADDLE_BLE_GATT_STATUS_BUSY;
        }
        if (paddle_ble_session_index_page_serialize(scratch, sizeof(scratch), &value_len, &page) != 0) {
            return PADDLE_BLE_GATT_STATUS_UNSUPPORTED;
        }
        st = PADDLE_BLE_GATT_STATUS_OK;
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_STATUS_ERROR)) {
        st = serialize_status_draft(scratch, sizeof(scratch), &value_len, &g_ble.transfer_status, g_ble.last_error);
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL)) {
        // Write/notify-oriented characteristic: read not supported in this draft stub.
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    } else if (uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_DATA_CHUNK)) {
        // DRAFT real-data path: serve current requested session chunk bytes.
        // Format: [ver=u8][flags=u8][chunk_index=u16le][offset=u32le][payload_len=u16le][crc16=u16le][payload...]
        if (g_transfer_source.kind == PADDLE_BLE_TRANSFER_SOURCE_NONE ||
            (g_transfer_source.data == NULL && g_transfer_source.sf == NULL)) {
            return PADDLE_BLE_GATT_STATUS_BUSY;
        }
        uint32_t offset = g_ble.transfer_status.resume_cursor;
        uint16_t max_payload = paddle_ble_gatt_max_notify_payload();
        if (max_payload > 180u) max_payload = 180u; // keep room for header in one read
        if (offset > g_transfer_source.len) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
        uint32_t remaining = g_transfer_source.len - offset;
        uint16_t payload_len = (remaining < max_payload) ? (uint16_t)remaining : max_payload;
        uint8_t *p = scratch;
        p[0] = 0; // ver
        p[1] = (remaining <= payload_len) ? 0x01 : 0x00; // is_last flag
        put_u16_le(p + 2, (uint16_t)(g_ble.transfer_status.next_chunk_index));
        put_u32_le(p + 4, offset);
        put_u16_le(p + 8, payload_len);
        put_u16_le(p + 10, 0); // crc TBD
        if (payload_len > 0) {
            if (g_transfer_source.sf != NULL && g_transfer_source.sf->io != NULL) {
                if (!g_transfer_source.sf->io->read(g_transfer_source.sf->io->ctx, offset,
                                                    p + 12, payload_len)) {
                    return PADDLE_BLE_GATT_STATUS_BUSY;
                }
            } else {
                memcpy(p + 12, g_transfer_source.data + offset, payload_len);
            }
        }
        value_len = (size_t)12 + (size_t)payload_len;
        st = PADDLE_BLE_GATT_STATUS_OK;
    } else {
        return PADDLE_BLE_GATT_STATUS_NOT_FOUND;
    }

    if (st != PADDLE_BLE_GATT_STATUS_OK) return st;
    if ((size_t)att_offset > value_len) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;

    size_t remaining = value_len - (size_t)att_offset;
    size_t copy_len = remaining < out_cap ? remaining : out_cap;
    if (copy_len > 0) {
        memcpy(out, scratch + att_offset, copy_len);
    }
    *out_len = copy_len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_gatt_handle_notify(const char *char_uuid,
                                                       const uint8_t *payload,
                                                       size_t payload_len) {
    if (!char_uuid) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (payload_len > 0 && !payload) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    const paddle_ble_gatt_service_desc_t *svc = paddle_ble_gatt_get_service_desc();
    const paddle_ble_gatt_char_desc_t *found = NULL;
    for (size_t i = 0; i < svc->char_count; ++i) {
        if (uuid_eq(svc->chars[i].uuid, char_uuid)) {
            found = &svc->chars[i];
            break;
        }
    }
    if (!found) return PADDLE_BLE_GATT_STATUS_NOT_FOUND;
    if ((found->properties & PADDLE_BLE_GATT_PROP_NOTIFY) == 0) {
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    }

    // DRAFT/TBD: MTU-aware bounds. Descriptor max_len is a draft cap; effective
    // ATT notify payload is min(descriptor max, negotiated MTU-3, outbox slot max).
    uint16_t max_payload = paddle_ble_gatt_max_notify_payload();
    if (found->max_len > 0 && max_payload > found->max_len) {
        max_payload = found->max_len;
    }
    if (payload_len > (size_t)max_payload) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_NO_MEM;
    }

    if (g_notify_outbox.count >= PADDLE_BLE_NOTIFY_OUTBOX_CAP) {
        g_notify_outbox.dropped_backpressure++;
        g_ble.last_error = PADDLE_BLE_ERR_BACKPRESSURE;
        return PADDLE_BLE_GATT_STATUS_QUEUE_FULL;
    }

    // DRAFT/TBD: enqueue notify intent only. No radio I/O, no blocking.
    // TODO(Phase 2): check CCCD subscription, stack notify buffer, retry pacing.
    paddle_ble_notify_outbox_entry_t *e = &g_notify_outbox.entries[g_notify_outbox.tail];
    memset(e, 0, sizeof(*e));
    snprintf(e->char_uuid, sizeof(e->char_uuid), "%s", char_uuid);
    e->payload_len = (uint16_t)payload_len;
    if (payload_len > 0) {
        memcpy(e->payload, payload, payload_len);
    }
    g_notify_outbox.tail = (uint16_t)((g_notify_outbox.tail + 1u) % PADDLE_BLE_NOTIFY_OUTBOX_CAP);
    g_notify_outbox.count++;
    g_notify_outbox.enqueued_total++;
    g_notify_outbox.last_payload_len = (uint16_t)payload_len;
    g_ble.last_error = PADDLE_BLE_ERR_NONE;
    return PADDLE_BLE_GATT_STATUS_OK;
}

static bool session_id_eq(const uint8_t a[PADDLE_BLE_SESSION_ID_LEN],
                          const uint8_t b[PADDLE_BLE_SESSION_ID_LEN]);
static uint16_t clamp_chunk_size(uint16_t requested);

paddle_ble_gatt_status_t paddle_ble_gatt_handle_write(const char *char_uuid,
                                                      const uint8_t *payload,
                                                      size_t payload_len) {
    if (!char_uuid) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (payload_len > 0 && !payload) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;

    if (!uuid_eq(char_uuid, PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL)) {
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    }

    if (payload_len > PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD) {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_NO_MEM;
    }

    // Simple mobile client format (32 bytes): [op:u8][flags:u8][chunk_index:u16][offset:u32][len:u16][resume:u16][session_id:16]
    // This is a real-data path for store-and-forward sync.
    if (payload_len == 32u) {
        uint8_t op = payload[0];
        uint16_t chunk_index = get_u16_le(payload + 2);
        uint32_t offset = get_u32_le(payload + 4);
        uint16_t len = get_u16_le(payload + 8);
        const uint8_t *sid = payload + 12;
        if (op == 1 || op == 2) { // requestRange/resume
            // select session if needed
            if (!g_ble.transfer_status.session_selected || !session_id_eq(g_ble.transfer_status.selected_session_id, sid)) {
                paddle_ble_session_index_entry_t e;
                if (paddle_ble_session_index_find_entry(sid, &e) == 0) {
                    g_ble.transfer_status.expected_bytes = e.byte_length;
                }
                memcpy(g_ble.transfer_status.selected_session_id, sid, PADDLE_BLE_SESSION_ID_LEN);
                g_ble.transfer_status.session_selected = true;
                g_ble.transfer_status.transferred_bytes = 0;
                g_ble.transfer_status.phone_commit_acked = false;
                g_ble.transfer_status.delete_requested = false;
                g_ble.transfer_status.deleted = false;
            }
            g_ble.transfer_status.next_chunk_index = chunk_index;
            g_ble.transfer_status.resume_cursor = offset;
            if (len > 0) g_ble.transfer_status.effective_chunk_size = clamp_chunk_size(len);
            g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
            g_ble.last_error = PADDLE_BLE_ERR_NONE;
            return PADDLE_BLE_GATT_STATUS_OK;
        } else if (op == 5) { // commit ack
            if (g_ble.transfer_status.session_selected && session_id_eq(g_ble.transfer_status.selected_session_id, sid)) {
                g_ble.transfer_status.phone_commit_acked = true;
                g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_COMPLETE;
                g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
                return PADDLE_BLE_GATT_STATUS_OK;
            }
            g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
            return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
        } else if (op == 6) { // delete
            if (g_ble.transfer_status.session_selected && session_id_eq(g_ble.transfer_status.selected_session_id, sid) && g_ble.transfer_status.phone_commit_acked) {
                g_ble.transfer_status.delete_requested = true;
                g_ble.transfer_status.deleted = true;
                g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_COMPLETE;
                /* Draft single-session behavior: remove from index so phone won't re-sync. */
                g_ble.session_index.total_sessions = 0;
                g_ble.session_index.oldest_index = 0;
                memset(&g_ble.session_index.entries[0], 0, sizeof(g_ble.session_index.entries[0]));
                g_transfer_source.kind = PADDLE_BLE_TRANSFER_SOURCE_NONE;
                g_transfer_source.data = NULL;
                g_transfer_source.len = 0;
                g_ble.last_error = PADDLE_BLE_ERR_NONE;
                return PADDLE_BLE_GATT_STATUS_OK;
            }
            g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
            return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
        } else if (op == 0x10) { // START SESSION (real device command)
            g_ble.last_error = PADDLE_BLE_ERR_NONE;
            return PADDLE_BLE_GATT_STATUS_OK; // handled by app-level hook
        } else if (op == 0x11) { // STOP SESSION
            g_ble.last_error = PADDLE_BLE_ERR_NONE;
            return PADDLE_BLE_GATT_STATUS_OK; // handled by app-level hook
        }
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    // DRAFT/TBD: decode full transfer control request when payload matches draft layout.
    // Legacy small payloads remain accepted as bounds-validated no-op for stub compat.
    const size_t draft_req_len = 1u + 1u + PADDLE_BLE_SESSION_ID_LEN + 4u + 4u + 2u + 2u + 4u + 4u;
    if (payload_len < draft_req_len) {
        g_ble.last_error = PADDLE_BLE_ERR_NONE;
        return PADDLE_BLE_GATT_STATUS_OK;
    }

    paddle_ble_transfer_control_request_t req;
    memset(&req, 0, sizeof(req));
    {
        size_t off = 0;
        req.version = payload[off++];
        req.cmd = (paddle_ble_transfer_cmd_type_t)payload[off++];
        memcpy(req.session_id, payload + off, PADDLE_BLE_SESSION_ID_LEN);
        off += PADDLE_BLE_SESSION_ID_LEN;
        req.resume_cursor = get_u32_le(payload + off); off += 4;
        req.chunk_index = get_u32_le(payload + off); off += 4;
        req.chunk_size = get_u16_le(payload + off); off += 2;
        req.range_count = get_u16_le(payload + off); off += 2;
        req.expected_bytes = get_u32_le(payload + off); off += 4;
        req.flags = get_u32_le(payload + off); off += 4;
    }

    paddle_ble_transfer_control_response_t rsp;
    memset(&rsp, 0, sizeof(rsp));
    paddle_ble_gatt_status_t st = paddle_ble_transfer_handle_control(&req, &rsp);
    (void)rsp; // TODO(Phase 2): encode and notify response over STATUS/CONTROL char
    if (st == PADDLE_BLE_GATT_STATUS_OK) {
        g_ble.last_error = PADDLE_BLE_ERR_NONE;
    } else {
        g_ble.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
    }
    return st;
}

// ---------------------------------------------------------------------------
// DRAFT/TBD: Phase 2 transfer control + data chunk handlers.
// Non-blocking, bounds-checked, no radio/flash/sensor access.
// ---------------------------------------------------------------------------

static bool session_id_eq(const uint8_t a[PADDLE_BLE_SESSION_ID_LEN],
                          const uint8_t b[PADDLE_BLE_SESSION_ID_LEN]) {
    return memcmp(a, b, PADDLE_BLE_SESSION_ID_LEN) == 0;
}

static bool session_id_is_zero(const uint8_t id[PADDLE_BLE_SESSION_ID_LEN]) {
    for (size_t i = 0; i < PADDLE_BLE_SESSION_ID_LEN; ++i) {
        if (id[i] != 0) return false;
    }
    return true;
}

static uint16_t crc16_draft(const uint8_t *data, size_t len) {
    // DRAFT/TBD: CRC-16/CCITT-FALSE placeholder for chunk integrity.
    // Freeze polynomial/init/refin/refout/xorout in protocol/.
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000u) crc = (uint16_t)((crc << 1) ^ 0x1021u);
            else crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static uint16_t clamp_chunk_size(uint16_t requested) {
    // DRAFT/TBD: MTU-aware chunk sizing per docs/paddle.md §6.
    return paddle_ble_transfer_effective_chunk_size(requested);
}

static void fill_transfer_response(paddle_ble_transfer_control_response_t *rsp,
                                   const paddle_ble_transfer_control_request_t *req,
                                   paddle_ble_transfer_rsp_status_t status) {
    if (!rsp) return;
    memset(rsp, 0, sizeof(*rsp));
    rsp->version = PADDLE_BLE_TRANSFER_RSP_SER_VER;
    if (req) rsp->cmd = req->cmd;
    rsp->status = status;
    rsp->sync_state = g_ble.transfer_status.sync_state;
    rsp->resume_cursor = g_ble.transfer_status.resume_cursor;
    rsp->next_chunk_index = g_ble.transfer_status.next_chunk_index;
    rsp->chunk_size = g_ble.transfer_status.effective_chunk_size;
    rsp->expected_bytes = g_ble.transfer_status.expected_bytes;
    rsp->transferred_bytes = g_ble.transfer_status.transferred_bytes;
}

int paddle_ble_transfer_control_request_validate(const paddle_ble_transfer_control_request_t *req) {
    if (!req) return -1;
    if (req->version != PADDLE_BLE_TRANSFER_CMD_SER_VER) return -1;
    if (req->cmd <= PADDLE_BLE_TRANSFER_CMD_NONE || req->cmd > PADDLE_BLE_TRANSFER_CMD_CANCEL) return -1;
    if (req->chunk_size > PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES) return -1;
    // DRAFT/TBD: additional semantic validation (session exists, cursor in range) in handler.
    return 0;
}

int paddle_ble_data_chunk_validate(const paddle_ble_data_chunk_t *chunk) {
    if (!chunk) return -1;
    if (chunk->header.version != PADDLE_BLE_DATA_CHUNK_SER_VER) return -1;
    if (chunk->header.header_len != PADDLE_BLE_DATA_CHUNK_HEADER_SIZE) return -1;
    if (chunk->header.payload_len > PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES) return -1;
    if (session_id_is_zero(chunk->header.session_id)) return -1;
    uint16_t crc = crc16_draft(chunk->payload, chunk->header.payload_len);
    if (crc != chunk->header.payload_crc16) return -1;
    return 0;
}

static paddle_ble_gatt_status_t attach_source_internal(paddle_ble_transfer_source_kind_t kind,
                                                       const uint8_t *session_id,
                                                       const uint8_t *data,
                                                       size_t len,
                                                       bool has_io_source) {
    if (!session_id || (!data && len > 0 && !has_io_source)) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (session_id_is_zero(session_id)) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (len > (size_t)UINT32_MAX) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;

    memset(&g_transfer_source, 0, sizeof(g_transfer_source));
    g_transfer_source.kind = kind;
    memcpy(g_transfer_source.session_id, session_id, PADDLE_BLE_SESSION_ID_LEN);
    g_transfer_source.data = data;
    g_transfer_source.len = (uint32_t)len;

    // DRAFT/TBD: expose attached source metadata in transfer status snapshot for observability.
    // This does not select the session or change sync state.
    g_ble.transfer_status.source_kind = kind;
    g_ble.transfer_status.source_len = (uint32_t)len;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_transfer_attach_ram_source(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    const uint8_t *source,
    size_t source_len) {
    return attach_source_internal(PADDLE_BLE_TRANSFER_SOURCE_RAM, session_id, source, source_len, false);
}

paddle_ble_gatt_status_t paddle_ble_transfer_attach_session_file_source(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    const struct paddle_session_file *session_file) {
    if (!session_file) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    // DRAFT/TBD: serve committed bytes only. committed_pos is the safe durable boundary
    // after recovery/checkpoint; callers should checkpoint before attach if needed.
    const paddle_session_file_t *sf = (const paddle_session_file_t *)session_file;
    if (!sf->buf && !sf->io && sf->committed_pos > 0) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (sf->committed_pos > sf->cap) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    {
        paddle_ble_gatt_status_t st = attach_source_internal(PADDLE_BLE_TRANSFER_SOURCE_SESSION_FILE,
                                                             session_id, sf->buf, (size_t)sf->committed_pos,
                                                             sf->io != NULL);
        if (st == PADDLE_BLE_GATT_STATUS_OK && sf->io != NULL) {
            g_transfer_source.sf = sf;
        }
        return st;
    }
}

void paddle_ble_transfer_detach_source(void) {
    memset(&g_transfer_source, 0, sizeof(g_transfer_source));
    g_transfer_source.kind = PADDLE_BLE_TRANSFER_SOURCE_NONE;
    g_ble.transfer_status.source_kind = PADDLE_BLE_TRANSFER_SOURCE_NONE;
    g_ble.transfer_status.source_len = 0;
}

paddle_ble_gatt_status_t paddle_ble_transfer_validate_resume_cursor(
    const uint8_t session_id[PADDLE_BLE_SESSION_ID_LEN],
    uint32_t resume_cursor,
    uint32_t chunk_index,
    uint16_t chunk_size) {
    if (!session_id || session_id_is_zero(session_id)) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(session_id, g_ble.transfer_status.selected_session_id)) {
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    uint16_t csz = clamp_chunk_size(chunk_size != 0 ? chunk_size : g_ble.transfer_status.effective_chunk_size);
    uint64_t offset64 = (uint64_t)chunk_index * (uint64_t)csz;
    if (offset64 > (uint64_t)UINT32_MAX) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;

    uint32_t offset = (uint32_t)offset64;
    uint32_t limit = g_ble.transfer_status.expected_bytes;
    if (g_transfer_source.kind != PADDLE_BLE_TRANSFER_SOURCE_NONE &&
        session_id_eq(g_transfer_source.session_id, session_id)) {
        // DRAFT/TBD: attached source is the authoritative readable byte range.
        limit = g_transfer_source.len;
    }

    if (resume_cursor > limit) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (offset > limit) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    // DRAFT/TBD: cursor/index consistency is protocol-defined; for now require cursor to not
    // point past chunk start+payload when used as byte cursor.
    (void)resume_cursor;
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_transfer_set_test_source(const uint8_t *session_id,
                                                            const uint8_t *source,
                                                            size_t source_len) {
    // DRAFT/TBD compat hook: alias for RAM attach.
    return paddle_ble_transfer_attach_ram_source(session_id, source, source_len);
}

static paddle_ble_gatt_status_t handle_select_session(const paddle_ble_transfer_control_request_t *req,
                                                      paddle_ble_transfer_control_response_t *rsp) {
    if (session_id_is_zero(req->session_id)) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_INVALID);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    uint32_t select_limit = req->expected_bytes;
    if (g_transfer_source.kind != PADDLE_BLE_TRANSFER_SOURCE_NONE &&
        session_id_eq(g_transfer_source.session_id, req->session_id)) {
        select_limit = g_transfer_source.len;
        if (req->expected_bytes > 0 && req->expected_bytes < select_limit) {
            select_limit = req->expected_bytes;
        }
    }
    if (select_limit > 0 && req->resume_cursor > select_limit) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    uint16_t csz = clamp_chunk_size(req->chunk_size);
    uint64_t offset64 = (uint64_t)req->chunk_index * (uint64_t)csz;
    if (select_limit > 0 && offset64 > (uint64_t)select_limit) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    // DRAFT/TBD: validate session exists in journal/session index and is readable.
    memcpy(g_ble.transfer_status.selected_session_id, req->session_id, PADDLE_BLE_SESSION_ID_LEN);
    g_ble.transfer_status.session_selected = true;
    g_ble.transfer_status.resume_cursor = req->resume_cursor;
    g_ble.transfer_status.next_chunk_index = req->chunk_index;
    g_ble.transfer_status.expected_bytes = req->expected_bytes;
    g_ble.transfer_status.transferred_bytes = 0;
    g_ble.transfer_status.effective_chunk_size = csz;
    g_ble.transfer_status.phone_commit_acked = false;
    g_ble.transfer_status.delete_requested = false;
    g_ble.transfer_status.deleted = false;
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
    fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t handle_resume(const paddle_ble_transfer_control_request_t *req,
                                              paddle_ble_transfer_control_response_t *rsp) {
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    uint32_t limit = g_ble.transfer_status.expected_bytes;
    if (g_transfer_source.kind != PADDLE_BLE_TRANSFER_SOURCE_NONE &&
        session_id_eq(g_transfer_source.session_id, req->session_id)) {
        limit = g_transfer_source.len;
        if (g_ble.transfer_status.expected_bytes > 0 && g_ble.transfer_status.expected_bytes < limit) {
            limit = g_ble.transfer_status.expected_bytes;
        }
    }
    if (req->resume_cursor > limit) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    uint16_t csz = clamp_chunk_size(req->chunk_size != 0 ? req->chunk_size : g_ble.transfer_status.effective_chunk_size);
    uint64_t offset64 = (uint64_t)req->chunk_index * (uint64_t)csz;
    if (offset64 > (uint64_t)limit) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    // DRAFT/TBD: map resume_cursor to chunk index using frozen chunking rules.
    g_ble.transfer_status.resume_cursor = req->resume_cursor;
    g_ble.transfer_status.next_chunk_index = req->chunk_index;
    if (req->chunk_size != 0) {
        g_ble.transfer_status.effective_chunk_size = clamp_chunk_size(req->chunk_size);
    }
    g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t handle_chunk_ack(const paddle_ble_transfer_control_request_t *req,
                                                 paddle_ble_transfer_control_response_t *rsp) {
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    if (g_ble.transfer_status.sync_state != PADDLE_BLE_SYNC_TRANSFERRING &&
        g_ble.transfer_status.sync_state != PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    // DRAFT/TBD: verify acked chunk index/offset matches outstanding transfer window.
    uint16_t csz = g_ble.transfer_status.effective_chunk_size;
    if (csz == 0) csz = PADDLE_BLE_TRANSFER_MAX_CHUNK_BYTES;
    uint32_t offset = req->chunk_index * (uint32_t)csz;
    if (offset > g_ble.transfer_status.expected_bytes) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BOUNDS);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    uint32_t acked_bytes = offset;
    uint32_t remaining = g_ble.transfer_status.expected_bytes - offset;
    uint32_t chunk_bytes = csz < remaining ? csz : remaining;
    acked_bytes += chunk_bytes;
    if (acked_bytes > g_ble.transfer_status.transferred_bytes) {
        g_ble.transfer_status.transferred_bytes = acked_bytes;
    }
    g_ble.transfer_status.resume_cursor = g_ble.transfer_status.transferred_bytes;
    g_ble.transfer_status.next_chunk_index = req->chunk_index + 1u;
    if (g_ble.transfer_status.expected_bytes > 0 &&
        g_ble.transfer_status.transferred_bytes >= g_ble.transfer_status.expected_bytes) {
        g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK;
    } else {
        g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
    }
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t handle_phone_commit_ack(const paddle_ble_transfer_control_request_t *req,
                                                        paddle_ble_transfer_control_response_t *rsp) {
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    if (g_ble.transfer_status.sync_state != PADDLE_BLE_SYNC_AWAITING_COMMIT_ACK &&
        g_ble.transfer_status.sync_state != PADDLE_BLE_SYNC_COMPLETE) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    // DRAFT/TBD: verify whole-session digest/count on phone before ACK; device only marks state.
    g_ble.transfer_status.phone_commit_acked = true;
    g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_COMPLETE;
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
    return PADDLE_BLE_GATT_STATUS_OK;
}

static paddle_ble_gatt_status_t handle_delete_session(const paddle_ble_transfer_control_request_t *req,
                                                      paddle_ble_transfer_control_response_t *rsp) {
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    if (!g_ble.transfer_status.phone_commit_acked) {
        // MUST NOT delete unsynced/uncommitted source data (docs/paddle.md §6).
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_UNCOMMITTED);
        return PADDLE_BLE_GATT_STATUS_NOT_PERMITTED;
    }
    // DRAFT/TBD: perform user-authorized delete in journal/storage after commit ACK.
    g_ble.transfer_status.delete_requested = true;
    g_ble.transfer_status.deleted = true; // draft in-memory marker only
    g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_COMPLETE;
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
    return PADDLE_BLE_GATT_STATUS_OK;
}

paddle_ble_gatt_status_t paddle_ble_transfer_handle_control(
    const paddle_ble_transfer_control_request_t *req,
    paddle_ble_transfer_control_response_t *rsp) {
    if (!rsp) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    memset(rsp, 0, sizeof(*rsp));
    if (!req) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_INVALID);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    if (!g_ble.initialized) {
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_BUSY);
        return PADDLE_BLE_GATT_STATUS_BUSY;
    }
    if (paddle_ble_transfer_control_request_validate(req) != 0) {
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_INVALID);
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    switch (req->cmd) {
        case PADDLE_BLE_TRANSFER_CMD_SELECT_SESSION:
            return handle_select_session(req, rsp);
        case PADDLE_BLE_TRANSFER_CMD_RESUME:
            return handle_resume(req, rsp);
        case PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK:
            // DRAFT/TBD: REQUEST_CHUNK may be handled by build_chunk; for control flow, acknowledge.
            if (!g_ble.transfer_status.session_selected ||
                !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
                fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_STATE);
                return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
            }
            g_ble.transfer_status.next_chunk_index = req->chunk_index;
            if (req->chunk_size != 0) g_ble.transfer_status.effective_chunk_size = clamp_chunk_size(req->chunk_size);
            g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
            fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
            return PADDLE_BLE_GATT_STATUS_OK;
        case PADDLE_BLE_TRANSFER_CMD_CHUNK_ACK:
            return handle_chunk_ack(req, rsp);
        case PADDLE_BLE_TRANSFER_CMD_PHONE_COMMIT_ACK:
            return handle_phone_commit_ack(req, rsp);
        case PADDLE_BLE_TRANSFER_CMD_DELETE_SESSION:
            return handle_delete_session(req, rsp);
        case PADDLE_BLE_TRANSFER_CMD_PAUSE:
            if (g_ble.transfer_status.session_selected) {
                g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_IDLE; // DRAFT/TBD: dedicated paused state
            }
            fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
            return PADDLE_BLE_GATT_STATUS_OK;
        case PADDLE_BLE_TRANSFER_CMD_CANCEL:
            g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_IDLE;
            g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
            fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_OK);
            return PADDLE_BLE_GATT_STATUS_OK;
        default:
            fill_transfer_response(rsp, req, PADDLE_BLE_TRANSFER_RSP_ERR_INVALID);
            return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
}

paddle_ble_gatt_status_t paddle_ble_transfer_build_chunk(
    const paddle_ble_transfer_control_request_t *req,
    const uint8_t *source,
    size_t source_len,
    paddle_ble_data_chunk_t *out_chunk) {
    if (!out_chunk) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    memset(out_chunk, 0, sizeof(*out_chunk));
    if (!req) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (paddle_ble_transfer_control_request_validate(req) != 0) return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    if (!g_ble.initialized) return PADDLE_BLE_GATT_STATUS_BUSY;
    if (!g_ble.transfer_status.session_selected ||
        !session_id_eq(req->session_id, g_ble.transfer_status.selected_session_id)) {
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    if (req->cmd != PADDLE_BLE_TRANSFER_CMD_REQUEST_CHUNK && req->cmd != PADDLE_BLE_TRANSFER_CMD_RESUME) {
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    const uint8_t *src = source;
    size_t src_len = source_len;
    if (!src) {
        // DRAFT/TBD: fall back to attached RAM/session_file source when session matches.
        if (g_transfer_source.kind == PADDLE_BLE_TRANSFER_SOURCE_NONE ||
            !session_id_eq(g_transfer_source.session_id, req->session_id)) {
            g_ble.transfer_status.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
            return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
        }
        src = g_transfer_source.data;
        src_len = (size_t)g_transfer_source.len;
    }
    if (!src && src_len > 0) {
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_INVALID_REQUEST;
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    uint16_t csz = clamp_chunk_size(req->chunk_size != 0 ? req->chunk_size : g_ble.transfer_status.effective_chunk_size);
    uint32_t idx = req->chunk_index;
    uint64_t offset64 = (uint64_t)idx * (uint64_t)csz;
    uint32_t limit = (uint32_t)(src_len > UINT32_MAX ? UINT32_MAX : src_len);
    if (g_ble.transfer_status.expected_bytes > 0 && g_ble.transfer_status.expected_bytes < limit) {
        // DRAFT/TBD: never serve past selected session's expected byte length.
        limit = g_ble.transfer_status.expected_bytes;
    }

    // DRAFT/TBD: validate resume cursor bounds against servable range.
    if (req->resume_cursor > limit) {
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_OUT_OF_RANGE;
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }

    if (offset64 > (uint64_t)limit) {
        g_ble.transfer_status.last_error = PADDLE_BLE_ERR_OUT_OF_RANGE;
        return PADDLE_BLE_GATT_STATUS_INVALID_ARG;
    }
    size_t offset = (size_t)offset64;
    size_t remaining = (size_t)limit - offset;
    uint16_t payload_len = (uint16_t)(remaining < csz ? remaining : csz);

    out_chunk->header.version = PADDLE_BLE_DATA_CHUNK_SER_VER;
    out_chunk->header.flags = (offset + payload_len >= (size_t)limit) ? 0x01u : 0x00u; // DRAFT/TBD: last-chunk flag
    out_chunk->header.header_len = PADDLE_BLE_DATA_CHUNK_HEADER_SIZE;
    memcpy(out_chunk->header.session_id, req->session_id, PADDLE_BLE_SESSION_ID_LEN);
    out_chunk->header.chunk_index = idx;
    out_chunk->header.offset = (uint32_t)offset;
    out_chunk->header.payload_len = payload_len;
    if (payload_len > 0) {
        memcpy(out_chunk->payload, src + offset, payload_len);
    }
    out_chunk->header.payload_crc16 = crc16_draft(out_chunk->payload, payload_len);
    out_chunk->header.session_crc32 = 0; // TODO(protocol): whole-session digest

    g_ble.transfer_status.next_chunk_index = idx;
    g_ble.transfer_status.sync_state = PADDLE_BLE_SYNC_TRANSFERRING;
    g_ble.transfer_status.last_error = PADDLE_BLE_ERR_NONE;
    return PADDLE_BLE_GATT_STATUS_OK;
}
