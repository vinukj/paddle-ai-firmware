# Firmware Phase 1 Detector Skeleton (Draft)

Status: **DRAFT skeleton** — interfaces/placeholders only, not hardware-validated.

## Scope

Implements the Phase 1 detector skeleton requested by `docs/paddle.md` §4/§5 and
`docs/plans/firmware-phase0-1-plan.md`:

- `firmware/detector/ring_buffer.h/.c` — fixed-capacity pre-trigger sample ring buffer.
- `firmware/detector/candidate_detector.h/.c` — threshold-crossing candidate detector
  interface/stub with explicit TODO/TBD state machine.
- `firmware/detector/feature_window.h/.c` — feature-window placeholder structs/API;
  extraction returns `PADDLE_FEATURE_STATUS_NOT_IMPLEMENTED`.
- Host `cc` tests in `firmware/tests/`.

## Intentional limits / TBD

- **No verified thresholds.** Config thresholds/windows must be set from Phase 0 bench
  measurements. Zero/invalid config is rejected by the stub.
- **No validated feature math.** Feature extraction is a placeholder; no raw audio storage.
- **No platformio.ini / src/main.cpp changes.** Skeleton is host-testable only.
- **Not protocol-final.** Sample/feature fields and units are draft placeholders until
  schema review and Phase 0 measurements.

## Host test commands

Run from repo root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I. \
  firmware/detector/ring_buffer.c \
  firmware/tests/test_detector_ring_buffer.c \
  -o /tmp/test_detector_ring_buffer && /tmp/test_detector_ring_buffer

cc -std=c11 -Wall -Wextra -Werror -I. \
  firmware/detector/candidate_detector.c \
  firmware/tests/test_candidate_detector.c \
  -o /tmp/test_candidate_detector && /tmp/test_candidate_detector

cc -std=c11 -Wall -Wextra -Werror -I. \
  firmware/detector/feature_window.c \
  firmware/tests/test_feature_window.c \
  -o /tmp/test_feature_window && /tmp/test_feature_window
```
