#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/protocol/candidate_event_v0.h"

#ifdef __cplusplus
extern "C" {
#endif

// DRAFT append-only session journal interface (Phase 1).
// Goals per docs/paddle.md: immutable committed records, CRC/checkpoint,
// power-loss recovery, never overwrite unsynced committed sessions.

typedef enum {
    PADDLE_JOURNAL_OK = 0,
    PADDLE_JOURNAL_ERR_FULL,
    PADDLE_JOURNAL_ERR_IO,
    PADDLE_JOURNAL_ERR_CORRUPT,
    PADDLE_JOURNAL_ERR_INVALID,
} paddle_journal_status_t;

typedef struct {
    uint32_t schema_version;
    uint32_t event_count;
    uint32_t next_sequence;
    uint32_t usable_bytes;
    uint32_t used_bytes;
    bool overflowed;
    bool dirty;
} paddle_journal_info_t;

// Initialize storage backend and scan/recover existing journal.
paddle_journal_status_t paddle_journal_init(void);
// Append an encoded event record (immutable once committed).
paddle_journal_status_t paddle_journal_append_event(const uint8_t *record, size_t len);
// DRAFT/TBD: encode candidate_event_v0 (CRC-16 placeholder, NOT protocol-final)
// and append the 64-byte record through the journal append path.
paddle_journal_status_t paddle_journal_append_candidate_event_v0(const paddle_candidate_event_v0_t *ev);
// Persist checkpoint/trailer metadata.
paddle_journal_status_t paddle_journal_checkpoint(void);
// Get current journal info for BLE session index / diagnostics.
paddle_journal_status_t paddle_journal_get_info(paddle_journal_info_t *out);

#ifdef __cplusplus
}
#endif
