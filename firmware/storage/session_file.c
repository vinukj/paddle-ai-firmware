/**
 * DRAFT / TBD — session file/journal framing writer-reader skeleton.
 *
 * See session_file.h and docs/hardware/on-flash-journal-format.md.
 * All framing, CRC, digest, checkpoint, and recovery semantics are DRAFT/TBD
 * and NOT protocol-final. Do not treat this as a stable ABI.
 */
#include "session_file.h"

#include <string.h>

static void wr_u16_le(uint8_t *b, uint16_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8) & 0xFFu);
    b[2] = (uint8_t)((v >> 16) & 0xFFu);
    b[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint16_t rd_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static uint32_t rd_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static uint16_t crc16_update(uint16_t crc, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint16_t paddle_session_file_crc16_placeholder(const uint8_t *data, size_t len) {
    /* DRAFT/TBD: CRC-16/CCITT-FALSE placeholder. NOT protocol-final. */
    return crc16_update(0xFFFFu, data, len);
}

static bool sf_has_storage(const paddle_session_file_t *sf) {
    return sf != NULL && (sf->buf != NULL || sf->io != NULL);
}

static bool sf_read_bytes(const paddle_session_file_t *sf, uint32_t off, uint8_t *out, uint32_t len) {
    if (sf->io != NULL) return sf->io->read(sf->io->ctx, off, out, len);
    memcpy(out, sf->buf + off, len);
    return true;
}

static bool sf_write_bytes(paddle_session_file_t *sf, uint32_t off, const uint8_t *data, uint32_t len) {
    if (sf->io != NULL) return sf->io->write(sf->io->ctx, off, data, len);
    memcpy(sf->buf + off, data, len);
    return true;
}

/* Staging for one frame (max payload frame). The view payload pointer is
 * valid until the next validate/append call; callers decode immediately. */
static uint8_t g_frame_stage[PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_SESSION_FRAME_MAX_PAYLOAD];

static bool frame_type_known(uint16_t t) {
    return t == PADDLE_SESSION_FRAME_SESSION_HEADER ||
           t == PADDLE_SESSION_FRAME_EVENT_RECORD ||
           t == PADDLE_SESSION_FRAME_CHECKPOINT ||
           t == PADDLE_SESSION_FRAME_SESSION_TRAILER;
}

paddle_journal_status_t paddle_session_file_init(paddle_session_file_t *sf, uint8_t *buf, uint32_t cap) {
    if (sf == NULL || buf == NULL || cap < PADDLE_SESSION_FRAME_OVERHEAD) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    memset(sf, 0, sizeof(*sf));
    sf->buf = buf;
    sf->cap = cap;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_init_flash(paddle_session_file_t *sf,
                                                       const paddle_session_file_io_t *io,
                                                       uint32_t cap) {
    if (sf == NULL || io == NULL || io->read == NULL || io->write == NULL ||
        cap < PADDLE_SESSION_FRAME_OVERHEAD) {
        return PADDLE_JOURNAL_ERR_INVALID;
    }
    memset(sf, 0, sizeof(*sf));
    sf->io = io;
    sf->cap = cap;
    return PADDLE_JOURNAL_OK;
}

static paddle_journal_status_t validate_frame_at(const paddle_session_file_t *sf, uint32_t offset,
                                                 paddle_session_frame_view_t *out) {
    if (!sf_has_storage(sf)) return PADDLE_JOURNAL_ERR_INVALID;
    if (offset > sf->cap) return PADDLE_JOURNAL_ERR_INVALID;
    if (sf->cap - offset < PADDLE_SESSION_FRAME_OVERHEAD) return PADDLE_JOURNAL_ERR_CORRUPT;

    uint8_t hdr[PADDLE_SESSION_FRAME_HEADER_SIZE];
    if (!sf_read_bytes(sf, offset, hdr, sizeof(hdr))) return PADDLE_JOURNAL_ERR_IO;
    uint16_t type = rd_u16_le(hdr + 0);
    uint16_t payload_len = rd_u16_le(hdr + 2);
    uint32_t seq_or_id = rd_u32_le(hdr + 4);

    /* Erased/unwritten NOR tail marker in mock-flash-mirrored buffers. */
    if (type == 0xFFFFu && payload_len == 0xFFFFu) {
        return PADDLE_JOURNAL_ERR_IO; /* sentinel: end-of-written-data */
    }
    if (!frame_type_known(type)) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (payload_len > PADDLE_SESSION_FRAME_MAX_PAYLOAD) return PADDLE_JOURNAL_ERR_CORRUPT;

    uint32_t frame_size = PADDLE_SESSION_FRAME_HEADER_SIZE + (uint32_t)payload_len + PADDLE_SESSION_FRAME_FOOTER_SIZE;
    if (frame_size > sf->cap - offset) return PADDLE_JOURNAL_ERR_CORRUPT;

    if (!sf_read_bytes(sf, offset + PADDLE_SESSION_FRAME_HEADER_SIZE, g_frame_stage,
                       (uint32_t)payload_len + PADDLE_SESSION_FRAME_FOOTER_SIZE)) {
        return PADDLE_JOURNAL_ERR_IO;
    }
    const uint8_t *payload = g_frame_stage;
    uint16_t payload_crc = rd_u16_le(g_frame_stage + payload_len);
    uint16_t frame_crc = rd_u16_le(g_frame_stage + payload_len + 2u);

    /* DRAFT/TBD verification hooks: payload CRC and frame CRC placeholders. */
    uint16_t exp_payload_crc = paddle_session_file_crc16_placeholder(payload, payload_len);
    if (exp_payload_crc != payload_crc) return PADDLE_JOURNAL_ERR_CORRUPT;
    uint16_t exp_frame_crc = crc16_update(0xFFFFu, hdr, sizeof(hdr));
    exp_frame_crc = crc16_update(exp_frame_crc, payload, (size_t)payload_len + 2u);
    if (exp_frame_crc != frame_crc) return PADDLE_JOURNAL_ERR_CORRUPT;

    if (out != NULL) {
        out->type = (paddle_session_frame_type_t)type;
        out->payload_len = payload_len;
        out->seq_or_id = seq_or_id;
        out->payload = payload;
        out->payload_crc = payload_crc;
        out->frame_crc = frame_crc;
        out->frame_size = frame_size;
    }
    return PADDLE_JOURNAL_OK;
}

int paddle_session_file_verify_frame_crc(const uint8_t *frame, uint32_t frame_size) {
    if (frame == NULL || frame_size < PADDLE_SESSION_FRAME_OVERHEAD) return -1;
    uint16_t payload_len = rd_u16_le(frame + 2);
    uint32_t expected_size = PADDLE_SESSION_FRAME_HEADER_SIZE + (uint32_t)payload_len + PADDLE_SESSION_FRAME_FOOTER_SIZE;
    if (expected_size != frame_size) return -1;
    uint16_t got = rd_u16_le(frame + PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len + 2u);
    uint16_t exp = paddle_session_file_crc16_placeholder(frame, PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len + 2u);
    return (got == exp) ? 1 : 0;
}

int paddle_session_file_verify_payload_crc(const uint8_t *frame, uint32_t frame_size) {
    if (frame == NULL || frame_size < PADDLE_SESSION_FRAME_OVERHEAD) return -1;
    uint16_t payload_len = rd_u16_le(frame + 2);
    uint32_t expected_size = PADDLE_SESSION_FRAME_HEADER_SIZE + (uint32_t)payload_len + PADDLE_SESSION_FRAME_FOOTER_SIZE;
    if (expected_size != frame_size) return -1;
    uint16_t got = rd_u16_le(frame + PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len);
    uint16_t exp = paddle_session_file_crc16_placeholder(frame + PADDLE_SESSION_FRAME_HEADER_SIZE, payload_len);
    return (got == exp) ? 1 : 0;
}

static paddle_journal_status_t append_frame(paddle_session_file_t *sf, uint16_t type, uint32_t seq_or_id,
                                            const uint8_t *payload, uint16_t payload_len) {
    if (!sf_has_storage(sf)) return PADDLE_JOURNAL_ERR_INVALID;
    if (payload == NULL && payload_len != 0) return PADDLE_JOURNAL_ERR_INVALID;
    if (payload_len > PADDLE_SESSION_FRAME_MAX_PAYLOAD) return PADDLE_JOURNAL_ERR_INVALID;

    uint32_t frame_size = PADDLE_SESSION_FRAME_HEADER_SIZE + (uint32_t)payload_len + PADDLE_SESSION_FRAME_FOOTER_SIZE;
    if (sf->write_pos > sf->cap || frame_size > sf->cap - sf->write_pos) {
        sf->overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }

    uint8_t *p = g_frame_stage;
    wr_u16_le(p + 0, type);
    wr_u16_le(p + 2, payload_len);
    wr_u32_le(p + 4, seq_or_id);
    if (payload_len > 0) {
        memcpy(p + PADDLE_SESSION_FRAME_HEADER_SIZE, payload, payload_len);
    }
    uint16_t payload_crc = paddle_session_file_crc16_placeholder(p + PADDLE_SESSION_FRAME_HEADER_SIZE, payload_len);
    wr_u16_le(p + PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len, payload_crc);
    uint16_t frame_crc = paddle_session_file_crc16_placeholder(p, PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len + 2u);
    wr_u16_le(p + PADDLE_SESSION_FRAME_HEADER_SIZE + payload_len + 2u, frame_crc);

    if (!sf_write_bytes(sf, sf->write_pos, p, frame_size)) return PADDLE_JOURNAL_ERR_IO;
    sf->write_pos += frame_size;
    sf->dirty = true;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_recover(paddle_session_file_t *sf) {
    if (!sf_has_storage(sf)) return PADDLE_JOURNAL_ERR_INVALID;

    uint32_t pos = 0;
    uint32_t committed_pos = 0;
    uint32_t event_count = 0;
    uint32_t next_sequence = 0;
    uint32_t first_event_seq = 0;
    uint32_t last_event_seq = 0;
    bool has_first = false;
    bool header_written = false;
    bool trailer_written = false;
    bool saw_torn_tail = false;

    while (pos + PADDLE_SESSION_FRAME_OVERHEAD <= sf->cap) {
        paddle_session_frame_view_t frame;
        paddle_journal_status_t st = validate_frame_at(sf, pos, &frame);
        if (st == PADDLE_JOURNAL_ERR_IO) {
            /* erased tail */
            break;
        }
        if (st != PADDLE_JOURNAL_OK) {
            saw_torn_tail = true;
            break;
        }

        if (frame.type == PADDLE_SESSION_FRAME_SESSION_HEADER) {
            header_written = true;
            /* DRAFT/TBD: header may also be treated as commit boundary by policy. */
        } else if (frame.type == PADDLE_SESSION_FRAME_EVENT_RECORD) {
            event_count += 1;
            if (!has_first) {
                first_event_seq = frame.seq_or_id;
                has_first = true;
            }
            last_event_seq = frame.seq_or_id;
            if (frame.seq_or_id >= next_sequence) {
                next_sequence = frame.seq_or_id + 1u;
            }
        } else if (frame.type == PADDLE_SESSION_FRAME_CHECKPOINT) {
            if (frame.payload_len == PADDLE_SESSION_CHECKPOINT_V0_SIZE) {
                /* DRAFT/TBD: restore counters from checkpoint payload when valid. */
                const uint8_t *pl = frame.payload;
                uint32_t ckpt_events = rd_u32_le(pl + 2);
                uint32_t ckpt_next = rd_u32_le(pl + 6);
                /* Use checkpoint values as authoritative committed counters (DRAFT/TBD). */
                event_count = ckpt_events;
                next_sequence = ckpt_next;
            }
            committed_pos = pos + frame.frame_size;
        } else if (frame.type == PADDLE_SESSION_FRAME_SESSION_TRAILER) {
            trailer_written = true;
            committed_pos = pos + frame.frame_size; /* DRAFT/TBD: trailer commits session. */
        }

        pos += frame.frame_size;
    }

    sf->write_pos = pos;
    sf->committed_pos = committed_pos;
    sf->event_count = event_count;
    sf->next_sequence = next_sequence;
    sf->first_event_seq = first_event_seq;
    sf->last_event_seq = last_event_seq;
    sf->has_first_event_seq = has_first;
    sf->header_written = header_written;
    sf->trailer_written = trailer_written;
    sf->dirty = (sf->write_pos > sf->committed_pos);
    sf->recovered_from_torn_tail = saw_torn_tail;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_write_header(paddle_session_file_t *sf,
                                                         const paddle_session_header_v0_t *hdr) {
    if (sf == NULL || hdr == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    if (sf->header_written) return PADDLE_JOURNAL_ERR_INVALID; /* DRAFT: single header for skeleton */

    uint8_t encoded[PADDLE_SH_V0_SIZE];
    if (paddle_session_header_v0_encode(encoded, hdr) != 0) return PADDLE_JOURNAL_ERR_INVALID;
    /* Verification hook (DRAFT/TBD): require CRC placeholder valid before append. */
    if (paddle_session_header_v0_verify_crc_placeholder(encoded) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;

    paddle_journal_status_t st = append_frame(sf, PADDLE_SESSION_FRAME_SESSION_HEADER, 0, encoded, PADDLE_SH_V0_SIZE);
    if (st == PADDLE_JOURNAL_OK) {
        sf->header_written = true;
    }
    return st;
}

paddle_journal_status_t paddle_session_file_append_event(paddle_session_file_t *sf,
                                                         const paddle_candidate_event_v0_t *ev) {
    if (sf == NULL || ev == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    if (sf->trailer_written) return PADDLE_JOURNAL_ERR_INVALID; /* DRAFT: no events after trailer */

    uint8_t encoded[PADDLE_CE_V0_SIZE];
    if (paddle_candidate_event_v0_encode(encoded, ev) != 0) return PADDLE_JOURNAL_ERR_INVALID;
    /* Verification hook (DRAFT/TBD): require CRC placeholder valid before append. */
    if (paddle_candidate_event_v0_verify_crc_placeholder(encoded) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;

    paddle_journal_status_t st = append_frame(sf, PADDLE_SESSION_FRAME_EVENT_RECORD, ev->event_sequence,
                                              encoded, PADDLE_CE_V0_SIZE);
    if (st == PADDLE_JOURNAL_OK) {
        sf->event_count += 1;
        if (!sf->has_first_event_seq) {
            sf->first_event_seq = ev->event_sequence;
            sf->has_first_event_seq = true;
        }
        sf->last_event_seq = ev->event_sequence;
        if (ev->event_sequence >= sf->next_sequence) {
            sf->next_sequence = ev->event_sequence + 1u;
        } else if (sf->next_sequence == sf->event_count - 1u) {
            /* fallback: keep monotonic count-based next */
            sf->next_sequence = sf->event_count;
        }
    }
    return st;
}

static void encode_checkpoint_payload(uint8_t out[PADDLE_SESSION_CHECKPOINT_V0_SIZE],
                                      const paddle_session_checkpoint_v0_t *ckpt) {
    memset(out, 0, PADDLE_SESSION_CHECKPOINT_V0_SIZE);
    out[0] = ckpt->checkpoint_version;
    out[1] = ckpt->flags;
    wr_u32_le(out + 2, ckpt->committed_event_count);
    wr_u32_le(out + 6, ckpt->next_sequence);
    wr_u32_le(out + 10, ckpt->committed_write_pos);
    wr_u32_le(out + 14, ckpt->session_digest_partial);
}

paddle_journal_status_t paddle_session_file_write_checkpoint(paddle_session_file_t *sf,
                                                             const paddle_session_checkpoint_v0_t *ckpt) {
    if (sf == NULL || ckpt == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    uint8_t payload[PADDLE_SESSION_CHECKPOINT_V0_SIZE];
    encode_checkpoint_payload(payload, ckpt);
    paddle_journal_status_t st = append_frame(sf, PADDLE_SESSION_FRAME_CHECKPOINT, ckpt->committed_event_count,
                                              payload, PADDLE_SESSION_CHECKPOINT_V0_SIZE);
    if (st == PADDLE_JOURNAL_OK) {
        sf->committed_pos = sf->write_pos;
        sf->dirty = false;
    }
    return st;
}

paddle_journal_status_t paddle_session_file_checkpoint(paddle_session_file_t *sf, uint8_t flags) {
    if (sf == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    paddle_session_checkpoint_v0_t ckpt;
    memset(&ckpt, 0, sizeof(ckpt));
    ckpt.checkpoint_version = 0; /* DRAFT/TBD */
    ckpt.flags = flags;
    ckpt.committed_event_count = sf->event_count;
    ckpt.next_sequence = sf->next_sequence;
    /* DRAFT/TBD: committed_write_pos will be after this checkpoint frame; compute before append. */
    uint32_t frame_size = PADDLE_SESSION_FRAME_OVERHEAD + PADDLE_SESSION_CHECKPOINT_V0_SIZE;
    if (sf->write_pos > sf->cap || frame_size > sf->cap - sf->write_pos) {
        sf->overflowed = true;
        return PADDLE_JOURNAL_ERR_FULL;
    }
    ckpt.committed_write_pos = sf->write_pos + frame_size;
    ckpt.session_digest_partial = 0; /* DRAFT/TBD */
    return paddle_session_file_write_checkpoint(sf, &ckpt);
}

paddle_journal_status_t paddle_session_file_write_trailer(paddle_session_file_t *sf,
                                                          const paddle_session_trailer_v0_t *trailer) {
    if (sf == NULL || trailer == NULL) return PADDLE_JOURNAL_ERR_INVALID;

    uint8_t encoded[PADDLE_ST_V0_SIZE];
    if (paddle_session_trailer_v0_encode(encoded, trailer) != 0) return PADDLE_JOURNAL_ERR_INVALID;
    /* Verification hook (DRAFT/TBD): require trailer CRC-16 placeholder valid before append. */
    if (paddle_session_trailer_v0_verify_crc16_placeholder(encoded) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;

    paddle_journal_status_t st = append_frame(sf, PADDLE_SESSION_FRAME_SESSION_TRAILER,
                                              trailer->final_event_count, encoded, PADDLE_ST_V0_SIZE);
    if (st == PADDLE_JOURNAL_OK) {
        sf->trailer_written = true;
        sf->committed_pos = sf->write_pos; /* DRAFT/TBD: trailer is a commit boundary */
        sf->dirty = false;
    }
    return st;
}

paddle_journal_status_t paddle_session_file_get_info(const paddle_session_file_t *sf,
                                                     paddle_session_file_info_t *out) {
    if (sf == NULL || out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    out->event_count = sf->event_count;
    out->next_sequence = sf->next_sequence;
    out->write_pos = sf->write_pos;
    out->committed_pos = sf->committed_pos;
    out->overflowed = sf->overflowed;
    out->dirty = sf->dirty;
    out->recovered_from_torn_tail = sf->recovered_from_torn_tail;
    out->header_written = sf->header_written;
    out->trailer_written = sf->trailer_written;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_read_frame(const paddle_session_file_t *sf,
                                                       uint32_t offset,
                                                       paddle_session_frame_view_t *out) {
    if (sf == NULL || out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    return validate_frame_at(sf, offset, out);
}

static paddle_journal_status_t read_typed_frame(const paddle_session_file_t *sf, uint32_t offset,
                                                paddle_session_frame_type_t want_type,
                                                paddle_session_frame_view_t *out, uint32_t *next_offset) {
    if (sf == NULL || out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    uint32_t pos = offset;
    while (pos + PADDLE_SESSION_FRAME_OVERHEAD <= sf->write_pos && pos + PADDLE_SESSION_FRAME_OVERHEAD <= sf->cap) {
        paddle_session_frame_view_t frame;
        paddle_journal_status_t st = validate_frame_at(sf, pos, &frame);
        if (st == PADDLE_JOURNAL_ERR_IO) return PADDLE_JOURNAL_ERR_CORRUPT;
        if (st != PADDLE_JOURNAL_OK) return st;
        if (frame.type == want_type) {
            *out = frame;
            if (next_offset != NULL) *next_offset = pos + frame.frame_size;
            return PADDLE_JOURNAL_OK;
        }
        pos += frame.frame_size;
    }
    return PADDLE_JOURNAL_ERR_INVALID; /* not found */
}

paddle_journal_status_t paddle_session_file_read_header(const paddle_session_file_t *sf,
                                                        uint32_t offset,
                                                        paddle_session_header_v0_t *out,
                                                        uint32_t *next_offset) {
    if (out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    paddle_session_frame_view_t frame;
    paddle_journal_status_t st = read_typed_frame(sf, offset, PADDLE_SESSION_FRAME_SESSION_HEADER, &frame, next_offset);
    if (st != PADDLE_JOURNAL_OK) return st;
    if (frame.payload_len != PADDLE_SH_V0_SIZE) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_session_header_v0_verify_crc_placeholder(frame.payload) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_session_header_v0_decode(out, frame.payload) != 0) return PADDLE_JOURNAL_ERR_CORRUPT;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_read_event(const paddle_session_file_t *sf,
                                                       uint32_t offset,
                                                       paddle_candidate_event_v0_t *out,
                                                       uint32_t *next_offset) {
    if (out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    paddle_session_frame_view_t frame;
    paddle_journal_status_t st = read_typed_frame(sf, offset, PADDLE_SESSION_FRAME_EVENT_RECORD, &frame, next_offset);
    if (st != PADDLE_JOURNAL_OK) return st;
    if (frame.payload_len != PADDLE_CE_V0_SIZE) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_candidate_event_v0_verify_crc_placeholder(frame.payload) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_candidate_event_v0_decode(out, frame.payload) != 0) return PADDLE_JOURNAL_ERR_CORRUPT;
    return PADDLE_JOURNAL_OK;
}

paddle_journal_status_t paddle_session_file_read_trailer(const paddle_session_file_t *sf,
                                                          uint32_t offset,
                                                          paddle_session_trailer_v0_t *out,
                                                          uint32_t *next_offset) {
    if (out == NULL) return PADDLE_JOURNAL_ERR_INVALID;
    paddle_session_frame_view_t frame;
    paddle_journal_status_t st = read_typed_frame(sf, offset, PADDLE_SESSION_FRAME_SESSION_TRAILER, &frame, next_offset);
    if (st != PADDLE_JOURNAL_OK) return st;
    if (frame.payload_len != PADDLE_ST_V0_SIZE) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_session_trailer_v0_verify_crc16_placeholder(frame.payload) != 1) return PADDLE_JOURNAL_ERR_CORRUPT;
    if (paddle_session_trailer_v0_decode(out, frame.payload) != 0) return PADDLE_JOURNAL_ERR_CORRUPT;
    return PADDLE_JOURNAL_OK;
}
