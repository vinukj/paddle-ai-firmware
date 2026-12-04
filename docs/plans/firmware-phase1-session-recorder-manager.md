# Firmware Phase 1 Session Recorder Manager (Draft)

Status: **DRAFT / TBD** — host-testable session lifecycle skeleton, not hardware-validated, not protocol-final.

## Scope

Adds a draft Phase 1 session recorder manager module in `firmware/recorder/` that coordinates session lifecycle around existing draft APIs:

- `firmware/recorder/session_recorder_manager.h/.c` — manager state machine and lifecycle APIs.
- Integrates with existing draft modules: `recorder` (sample pipeline), `session_file` (framed buffer), `session_header_v0`, `session_trailer_v0`, `candidate_event_v0`.
- `firmware/tests/test_session_recorder_manager.c` — host `cc` tests (RAM buffer, mock-like behavior through session_file).
- No `platformio.ini` or `src/main.cpp` changes.

## APIs (DRAFT/TBD)

- `paddle_session_recorder_manager_init` — initialize manager/embedded recorder.
- `paddle_session_recorder_manager_attach_session_file` — attach caller-owned `paddle_session_file_t`.
- `paddle_session_recorder_manager_configure_detector` — configure unverified detector thresholds/windows.
- `paddle_session_recorder_manager_set_config` — set draft header/trailer templates and checkpoint policy.
- `paddle_session_recorder_manager_start` — write draft session header, arm recorder sink, enter RECORDING.
- `paddle_session_recorder_manager_feed_sample` — feed IMU sample through recorder; auto-checkpoint when interval configured.
- `paddle_session_recorder_manager_checkpoint` — explicit checkpoint commit.
- `paddle_session_recorder_manager_stop` — finalize by writing draft session trailer with session counts.
- `paddle_session_recorder_manager_recover` — recover session_file state after reboot/torn-tail; restore manager/recorder sequence counters.

## Integration notes

- **Start/header**: builds `session_header_v0` from config template, enforces `PDSH` magic and record size, writes via `paddle_session_file_write_header`.
- **Feed**: delegates to `paddle_recorder_feed_sample`; recorder appends `candidate_event_v0` records through attached `session_file`.
- **Checkpoint**: delegates to `paddle_session_file_checkpoint` (DRAFT/TBD commit boundary).
- **Stop/trailer**: builds `session_trailer_v0` from config template + session_file info/counts, writes via `paddle_session_file_write_trailer`.
- **Recover**: calls `paddle_session_file_recover`, syncs recorder `next_event_sequence`/appended counts from recovered info. Detector config is not persisted; caller must reconfigure before feeding recovered active sessions.

## Intentional limits / TBD

- **Not protocol-final**: CRC/digest/checkpoint formats and trailer/header field policies are placeholders.
- **Not hardware-validated**: detector thresholds/windows, feature extraction, and timing are unverified.
- **No flash IO**: operates on caller-owned RAM/mock-flash-backed buffer through `session_file`.
- **Recovery policy is draft**: RECOVERED sessions can be promoted to RECORDING by feed/checkpoint; detector config must be re-applied by caller.
- **Error policy is draft**: storage/sink errors move manager to ERROR; richer fault handling TBD.

## Host test command

Run from repo root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I. \
  firmware/recorder/session_recorder_manager.c \
  firmware/recorder/recorder.c \
  firmware/detector/ring_buffer.c \
  firmware/detector/candidate_detector.c \
  firmware/detector/feature_window.c \
  firmware/protocol/candidate_event_v0.c \
  firmware/protocol/session_header_v0.c \
  firmware/protocol/session_trailer_v0.c \
  firmware/storage/session_file.c \
  firmware/tests/test_session_recorder_manager.c \
  -o /tmp/test_session_recorder_manager && /tmp/test_session_recorder_manager
```