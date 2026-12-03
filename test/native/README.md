# Native protocol integration tests (Track D)

Draft/native C tests that exercise `firmware/protocol/candidate_event_v0.c`
against the v0 golden fixtures in `protocol/golden/`.

Status: **DRAFT / NOT FROZEN**. CRC parameters are placeholders
(`CRC-16/CCITT-FALSE`) until protocol/schema/v0.md freezes them.

## Layout

- `test/native/test_candidate_event_v0.c` - cc-runnable integration test for
  the firmware candidate-event v0 codec. Reads
  `protocol/golden/candidate-event-v0-example.bin`, decodes via
  `firmware/protocol/candidate_event_v0.h`, checks fields against the golden
  JSON expectations, verifies placeholder CRC, checks encode round-trip, and
  verifies corruption detection / null guards.

## Run with cc (now)

From the repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I. \
  test/native/test_candidate_event_v0.c \
  firmware/protocol/candidate_event_v0.c \
  -o /tmp/test_candidate_event_v0_native

/tmp/test_candidate_event_v0_native
```

Optional golden path override:

```sh
/tmp/test_candidate_event_v0_native protocol/golden/candidate-event-v0-example.bin
```

## PlatformIO native env snippet (add later)

Do **not** apply this yet in this track; add it to `platformio.ini` when the
native test environment is wired up. The test is currently a standalone C
program with `main()` (cc-runnable). Before using PlatformIO's Unity test
runner, either adapt the test to Unity or configure a custom test runner.

```ini
[env:native]
platform = native
build_flags =
    -std=c11
    -Wall
    -Wextra
    -Werror
    -I.
; Native tests exercise firmware protocol codecs directly; do not build MCU src/.
build_src_filter =
    -<*>
    +<../firmware/protocol/candidate_event_v0.c>
test_filter = native/*
```

Notes:

- `platform = native` requires PlatformIO's native platform/toolchain installed.
- `build_src_filter` compiles only the selected firmware protocol sources for
  native tests; MCU `src/main.cpp` is excluded.
- `test_filter = native/*` limits PlatformIO test discovery to this directory.
- If you switch to Unity, add `test_framework = unity` and convert/guard the
  test entrypoint accordingly. Until then, prefer the `cc` command above.
- Golden fixtures are read from `protocol/golden/`; run tests from repo root so
  relative paths resolve.
