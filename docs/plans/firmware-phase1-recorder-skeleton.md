# Firmware Phase 1 Recorder Pipeline Skeleton (Draft)

Status: **DRAFT skeleton** — host-testable wiring, not hardware-validated.

## Scope

Builds the Phase 1 recorder pipeline skeleton per `docs/paddle.md` §4–§5:

- `firmware/recorder/recorder.h/.c` — wires `ring_buffer` + `candidate_detector` +
  `feature_window` placeholder into a draft flow producing `paddle_candidate_event_v0_t`
  and appending through `session_file` API (`paddle_session_file_append_event`) where appropriate.
- `firmware/tests/test_recorder.c` — host `cc` tests with RAM buffers/mock session_file sink.

## Pipeline (draft)

1. `paddle_recorder_feed_sample()` pushes IMU sample into RAM ring buffer.
2. Sample is fed to candidate detector (threshold-crossing stub).
3. On `PADDLE_DETECTOR_FEED_CANDIDATE_READY`, recorder copies window samples from ring buffer,
   builds a `paddle_feature_window_t`, and calls `paddle_feature_window_extract()` (placeholder).
4. Feature extraction returns `NOT_IMPLEMENTED` by design; recorder marks
   `PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER` (draft quality flag, TBD) and builds a draft
   `paddle_candidate_event_v0_t`.
5. If a `paddle_session_file_t` sink is attached, event is appended via
   `paddle_session_file_append_event()`; CRC is CCITT-FALSE placeholder (NOT protocol-final).

## Intentional limits / TBD

- **Thresholds/windows unverified.** Detector config must come from Phase 0 bench measurements.
  Zero/invalid threshold config is rejected.
- **Feature extraction placeholder.** No validated feature math; no raw audio storage.
  Event fields derived from features are draft defaults/sentinels.
- **CRC/digest/units TBD.** Uses existing draft protocol v0 codecs/placeholders.
- **Ring pre/post window extraction is draft.** Copies by seq range from ring buffer;
  seq wrap/missing-sample handling TBD.
- **Not protocol-final.** Event mapping/quality flags need schema review.
- **No platformio.ini / src/main.cpp changes.** Host-testable only.

## Host test commands

Run from repo root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I. \
  firmware/recorder/recorder.c \
  firmware/detector/ring_buffer.c \
  firmware/detector/candidate_detector.c \
  firmware/detector/feature_window.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/storage/session_file.c \
  firmware/tests/test_recorder.c \
  -o /tmp/test_recorder && /tmp/test_recorder
```
