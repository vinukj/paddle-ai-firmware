#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "firmware/protocol/candidate_event_v0.h"
#include "firmware/protocol/session_header_v0.h"
#include "firmware/protocol/session_trailer_v0.h"
#include "firmware/storage/journal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DRAFT / TBD — session file/journal framing writer-reader skeleton.
 *
 * Framing per docs/paddle.md §5 and docs/hardware/on-flash-journal-format.md.
 * All frame layouts, CRC parameters, digest coverage, checkpoint semantics,
 * and recovery behavior are DRAFT/TBD and NOT protocol-final.
 *
 * This skeleton composes existing draft codecs:
 * - session_header_v0 (128 bytes, CRC-16 placeholder)
 * - candidate_event_v0 (64 bytes, CRC-16 placeholder)
 * - session_trailer_v0 (64 bytes, CRC-16/digest placeholders)
 *
 * Records are written into a caller-provided byte buffer (RAM or mock-flash-backed
 * mirror for host tests). The format is append-only within the buffer; committed
 * bytes are never overwritten by append operations.
 */

/* DRAFT/TBD frame type values (docs/hardware/on-flash-journal-format.md §5.2). */
typedef enum {
    PADDLE_SESSION_FRAME_SESSION_HEADER = 0x0001,
    PADDLE_SESSION_FRAME_EVENT_RECORD  = 0x0002,
    PADDLE_SESSION_FRAME_CHECKPOINT    = 0x0003,
    PADDLE_SESSION_FRAME_SESSION_TRAILER = 0x0004,
} paddle_session_frame_type_t;

/* DRAFT/TBD frame envelope: [u16 type][u16 payload_len][u32 seq_or_id][payload][u16 payload_crc][u16 frame_crc] */
#define PADDLE_SESSION_FRAME_HEADER_SIZE 8u
#define PADDLE_SESSION_FRAME_FOOTER_SIZE 4u /* payload_crc + frame_crc */
#define PADDLE_SESSION_FRAME_OVERHEAD (PADDLE_SESSION_FRAME_HEADER_SIZE + PADDLE_SESSION_FRAME_FOOTER_SIZE)
#define PADDLE_SESSION_FRAME_MAX_PAYLOAD 4096u

/* DRAFT/TBD checkpoint payload (docs/hardware/on-flash-journal-format.md §6). */
#define PADDLE_SESSION_CHECKPOINT_V0_SIZE 18u

typedef struct {
    uint8_t checkpoint_version;     /* DRAFT/TBD */
    uint8_t flags;                  /* DRAFT/TBD: complete/overflow/truncated */
    uint32_t committed_event_count;  /* DRAFT/TBD */
    uint32_t next_sequence;         /* DRAFT/TBD */
    uint32_t committed_write_pos;   /* DRAFT/TBD: region-relative commit boundary */
    uint32_t session_digest_partial;/* DRAFT/TBD placeholder */
} paddle_session_checkpoint_v0_t;

/* Optional streaming backend: when set, frame bytes live in external
 * storage (e.g. QSPI flash via a sector cache) instead of a RAM buffer.
 * Both callbacks must handle arbitrary offsets/lengths. */
typedef bool (*paddle_session_file_io_read_fn)(void *ctx, uint32_t offset, uint8_t *out, uint32_t len);
typedef bool (*paddle_session_file_io_write_fn)(void *ctx, uint32_t offset, const uint8_t *data, uint32_t len);
typedef struct {
    paddle_session_file_io_read_fn read;
    paddle_session_file_io_write_fn write;
    void *ctx;
} paddle_session_file_io_t;

typedef struct paddle_session_file {
    uint8_t *buf; /* NULL when io backend is used */
    const paddle_session_file_io_t *io;
    uint32_t cap;
    uint32_t write_pos;
    uint32_t committed_pos;
    uint32_t event_count;
    uint32_t next_sequence;
    uint32_t first_event_seq;
    uint32_t last_event_seq;
    bool has_first_event_seq;
    bool overflowed;
    bool dirty;
    bool recovered_from_torn_tail; /* DRAFT/TBD diagnostic */
    bool header_written;
    bool trailer_written;
} paddle_session_file_t;

typedef struct {
    paddle_session_frame_type_t type;
    uint16_t payload_len;
    uint32_t seq_or_id;
    const uint8_t *payload;
    uint16_t payload_crc; /* DRAFT/TBD */
    uint16_t frame_crc;   /* DRAFT/TBD */
    uint32_t frame_size;
} paddle_session_frame_view_t;

typedef struct {
    uint32_t event_count;
    uint32_t next_sequence;
    uint32_t write_pos;
    uint32_t committed_pos;
    bool overflowed;
    bool dirty;
    bool recovered_from_torn_tail;
    bool header_written;
    bool trailer_written;
} paddle_session_file_info_t;

/* DRAFT/TBD CRC placeholder hook (same family as existing draft codecs; NOT protocol-final). */
uint16_t paddle_session_file_crc16_placeholder(const uint8_t *data, size_t len);

/* Initialize writer/reader state over caller-provided buffer. Does not scan. */
paddle_journal_status_t paddle_session_file_init(paddle_session_file_t *sf, uint8_t *buf, uint32_t cap);

/* Initialize over an external-storage IO backend (streaming; cap is the
 * storage region size in bytes). Does not scan; call recover() to load. */
paddle_journal_status_t paddle_session_file_init_flash(paddle_session_file_t *sf,
                                                       const paddle_session_file_io_t *io,
                                                       uint32_t cap);

/*
 * Recovery scan (DRAFT/TBD): linear scan from start of buffer, validates frame
 * CRCs and payload CRCs, restores last good committed checkpoint/session state.
 * Corrupt/incomplete/torn tail is discarded and reported via recovered_from_torn_tail.
 * Never overwrites committed data.
 */
paddle_journal_status_t paddle_session_file_recover(paddle_session_file_t *sf);

/* Compose and append encoded session_header_v0 frame. Verifies header CRC placeholder hook before write. */
paddle_journal_status_t paddle_session_file_write_header(paddle_session_file_t *sf,
                                                         const paddle_session_header_v0_t *hdr);

/* Compose and append encoded candidate_event_v0 frame. Verifies candidate CRC placeholder hook before write. */
paddle_journal_status_t paddle_session_file_append_event(paddle_session_file_t *sf,
                                                         const paddle_candidate_event_v0_t *ev);

/* Compose and append checkpoint frame (DRAFT/TBD). Commits write_pos on success. */
paddle_journal_status_t paddle_session_file_write_checkpoint(paddle_session_file_t *sf,
                                                             const paddle_session_checkpoint_v0_t *ckpt);

/* Convenience: build checkpoint from current session state and commit it. */
paddle_journal_status_t paddle_session_file_checkpoint(paddle_session_file_t *sf, uint8_t flags);

/* Compose and append encoded session_trailer_v0 frame. Verifies trailer CRC placeholder hook before write. */
paddle_journal_status_t paddle_session_file_write_trailer(paddle_session_file_t *sf,
                                                          const paddle_session_trailer_v0_t *trailer);

paddle_journal_status_t paddle_session_file_get_info(const paddle_session_file_t *sf,
                                                     paddle_session_file_info_t *out);

/* Reader: inspect frame at offset without copying payload. */
paddle_journal_status_t paddle_session_file_read_frame(const paddle_session_file_t *sf,
                                                       uint32_t offset,
                                                       paddle_session_frame_view_t *out);

/* Reader: decode/verify next session header frame found at/after offset. */
paddle_journal_status_t paddle_session_file_read_header(const paddle_session_file_t *sf,
                                                        uint32_t offset,
                                                        paddle_session_header_v0_t *out,
                                                        uint32_t *next_offset);

/* Reader: decode/verify next candidate event frame found at/after offset. */
paddle_journal_status_t paddle_session_file_read_event(const paddle_session_file_t *sf,
                                                       uint32_t offset,
                                                       paddle_candidate_event_v0_t *out,
                                                       uint32_t *next_offset);

/* Reader: decode/verify next trailer frame found at/after offset. */
paddle_journal_status_t paddle_session_file_read_trailer(const paddle_session_file_t *sf,
                                                          uint32_t offset,
                                                          paddle_session_trailer_v0_t *out,
                                                          uint32_t *next_offset);

/* Verification hooks (DRAFT/TBD): validate frame envelope CRCs and payload CRC. */
int paddle_session_file_verify_frame_crc(const uint8_t *frame, uint32_t frame_size);
int paddle_session_file_verify_payload_crc(const uint8_t *frame, uint32_t frame_size);

#ifdef __cplusplus
}
#endif
