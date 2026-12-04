# Phase 1 On-Device Integration Runbook (DRAFT)

**Status:** DRAFT / NOT FROZEN / NOT HARDWARE-VALIDATED  
**Date:** 2026-12-04  
**Scope:** Concise operator/dev runbook for Phase 1 on-device integration: build/flash, IMU readback, recorder/session_file, mock-to-flash migration, recovery checks, and serial capture.  
**Source of truth:** [`docs/paddle.md`](../paddle.md). This runbook is grounded in current repo state and does not override protocol/schema/field definitions in `docs/paddle.md` or protocol docs.

## Current Repo State (grounding)

- **Toolchain baseline:** `platformio.ini` env `seeed_xiao_nrf52840_sense`; `platform = https://github.com/Seeed-Studio/platform-seeedboards.git` (floating, pin after Phase 0 validation); `board = seeed-xiao-afruitnrf52-nrf52840-sense`; Arduino; 115200 monitor; RTS/DTR off. See [`firmware/TOOLCHAIN.md`](../../firmware/TOOLCHAIN.md).
- **Current firmware entry:** [`src/main.cpp`](../../src/main.cpp) is an IMU probe (LSM6DS3TR-C I2C `0x6A`), not the integrated recorder pipeline. It prints chip info, WHO_AM_I/config readback, CSV samples, and periodic `STATUS` lines.
- **Host-tested draft modules:** `firmware/detector/*`, `firmware/recorder/*`, `firmware/protocol/*`, `firmware/storage/session_file.*`, `firmware/storage/journal.*`, `firmware/storage/flash_journal_backend.*` (mock-backed), `firmware/ble/*`. Host tests live in `firmware/tests/` and `scripts/test_host_cc.sh`.
- **Not yet on-device validated:** concurrent IMU+recorder+flash+BLE, real QSPI geometry/usable bytes, power-loss on hardware, BLE physical qualification, normal-mode no-raw-audio audit, and final protocol freeze. See [`phase1-2-on-device-integration-checklist.md`](./phase1-2-on-device-integration-checklist.md).

## Preconditions

- Hardware: Seeed Studio XIAO nRF52840 Sense (confirm exact SKU/revision), data-capable USB cable.
- Software: PlatformIO Core / VS Code PlatformIO, `cc` for host tests, serial terminal.
- Evidence discipline: record board SKU/revision, firmware commit, command, result, and artifacts per [`docs/hardware/phase0-evidence-log-template.md`](../hardware/phase0-evidence-log-template.md). Do not promote TBD values to selected facts without measurements (`docs/paddle.md` §3, §10, §11).

## 1. Build & Flash

### Host preflight (before device work)

Run from repo root:

```sh
./scripts/test_host_cc.sh
```

For focused checks, build/run individual host tests with `cc -std=c11 -Wall -Wextra -Wpedantic -I.` (see `scripts/test_host_cc.sh` for canonical source lists). Minimum Phase 1 host gates: `test_recorder`, `test_session_recorder_manager`, `test_session_file_v0`, `test_journal`, `test_flash_journal_backend`, `test_recorder_flash_persistence`, `test_session_recorder_reboot_recover_ble`, `test_ble_sync_e2e`.

### Device build/flash

```sh
# From repo root
~/.platformio/penv/bin/pio run -e seeed_xiao_nrf52840_sense
~/.platformio/penv/bin/pio run -e seeed_xiao_nrf52840_sense -t upload
```

If upload fails: double-tap RESET to enter UF2 bootloader; confirm a data cable and board port with `~/.platformio/penv/bin/pio device list`. Do not guess FQBN/board IDs in scripts; record the resolved board/package in `firmware/TOOLCHAIN.md` (`docs/paddle.md` §10.B, §3).

### Flash safety

- Keep normal firmware raw-audio-off by design; debug capture is explicit opt-in and separate (`docs/paddle.md` §5, §9).
- Never erase/overwrite committed unsynced session data during integration experiments (`docs/paddle.md` §5, §6).

## 2. IMU Readback

**Purpose:** confirm sensor identity, config readback, axis/sign sanity, saturation visibility, and basic sample flow before recorder integration.

### Procedure

1. Flash current `src/main.cpp` IMU probe.
2. Open serial monitor (see §6). Press RESET once after monitor opens to capture boot banner.
3. Confirm boot lines include:
   - `IMU: INIT OK, WHO_AM_I=0x...` (expected 0x69/0x6A per datasheet; hardware has observed `0x6A`, verify exact variant).
   - `CTRL1_XL`/`CTRL2_G` readback and decoded `accel_cfg`/`gyro_cfg`.
4. Confirm CSV stream: `ms,count,ax,ay,az,gx,gy,gz,tempC`.
5. Confirm periodic `STATUS` includes `window_hz`, `maxAbsA/G`, `satA/satG`, `satThrA/G`, `ctrl1xl/ctrl2g`.
6. Physical checks (record in evidence log): stationary board gravity axis; deliberate +X/+Y/+Z rotations/moves; representative swings for saturation; do not claim axis mapping until physical validation is complete. See [`docs/hardware/imu-spike.md`](../hardware/imu-spike.md) and [`docs/hardware/axis-mapping.md`](../hardware/axis-mapping.md).

### Pass criteria (Phase 0/1 gate input)

- IMU initializes reliably after power cycle/reset.
- WHO_AM_I and config readback are captured in artifact logs.
- No unexplained sample stalls; `window_hz` reported and stable for configured print rate.
- Any saturation during representative motion is visible and recorded; do not hardcode ranges/rates as final until Phase 0 evidence exists (`docs/paddle.md` §3, §11).

## 3. Recorder / Session File

**Purpose:** validate the draft candidate-event pipeline and framed session file before/alongside on-device flash integration.

### Host validation (current state)

Use canonical commands from `scripts/test_host_cc.sh`. Key suites:

| Suite | Covers | Command source |
|---|---|---|
| `test_recorder` | ring buffer -> detector -> feature placeholder -> draft `candidate_event_v0` -> `session_file` append | `scripts/test_host_cc.sh` |
| `test_session_file` / `test_session_file_v0` | header/event/checkpoint/trailer framing, CRC, recovery boundaries | `scripts/test_host_cc.sh` |
| `test_session_recorder_manager` | start/header, feed, checkpoint, stop/trailer, recover | `scripts/test_host_cc.sh` |
| `test_recorder_ram_integration` | recorder + session_file RAM integration | `scripts/test_host_cc.sh` |

### On-device integration steps (TBD implementation work)

> `src/main.cpp` currently does not wire `session_recorder_manager`. Treat these as integration steps, not already-available firmware behavior.

1. **Define input contract:** IMU sample timestamp/source, units/scaling, axis map, and detector config from measured Phase 0 evidence. Reject unverified/invalid detector config (`docs/paddle.md` §5).
2. **Wire pipeline:** IMU sample ISR/timer-safe acquisition path -> ring buffer -> candidate detector -> feature window placeholder/versioned features -> `session_recorder_manager`/`session_file` append. Keep acquisition non-blocking; flash/BLE must not stall sampling (`docs/paddle.md` §5).
3. **Session lifecycle:** start writes draft header; periodic/explicit checkpoint; stop writes trailer with counts/digest placeholders as defined; recovery restores committed state after reboot.
4. **Feature/flag honesty:** until features are validated, keep placeholder/sentinel behavior explicit and quality-flagged; do not label candidate events as true strokes/contacts (`docs/paddle.md` §2, §5).
5. **Artifacts:** capture serial log showing session start, appended event count, checkpoint/stop, and recovery status. Store raw logs under `logs/` or `docs/hardware/` evidence folder.

## 4. Mock-to-Flash Migration

**Purpose:** move persistence from RAM/mock-flash test doubles to real QSPI-backed journal/session storage without changing recorder semantics.

### Current mock boundary

- Host tests use `firmware/tests/mock_qspi_flash.*` and RAM/session-file buffers.
- `firmware/storage/flash_journal_backend.*` and `firmware/drivers/qspi_flash/*` are DRAFT stubs; `docs/hardware/flash-spike.md` and `docs/hardware/on-flash-journal-format.md` define validation/TBDs.

### Migration checklist

1. **Select authoritative boundary (TBD):** raw flash region/journal vs filesystem-backed file; document decision with evidence. Avoid duplicate incompatible formats.
2. **Implement real QSPI driver:** satisfy `paddle_qspi_flash_t` read/program/erase/sync/is_erased semantics with measured geometry/alignment. Record JEDEC ID, capacity, erase/program sizes, and `usable_session_bytes` minus >=15-20% reserve (`docs/paddle.md` §5).
3. **Bind backend:** point `flash_journal_backend` (or equivalent session-file persistence path) at real QSPI; keep append-only/checkpoint/recovery invariants identical to mock tests.
4. **Parity tests first:** run mock-backed host tests unchanged, then add/execute hardware-in-loop equivalents for append, checkpoint, recovery, overflow, and idempotent scan.
5. **Capacity/overflow:** compute max safe event count from measured usable bytes and observed candidate rate; on full, stop safely, set overflow/truncation flag if possible, never overwrite unsynced committed data (`docs/paddle.md` §5).
6. **Concurrency:** measure flash write/erase effects on IMU sampling, detector deadlines, and BLE responsiveness before enabling normal sessions.

## 5. Recovery Checks

**Purpose:** prove power-loss/reset behavior preserves committed data and never exposes corrupt tails as committed.

### Minimum recovery matrix

| Check | Expected result | Current evidence path |
|---|---|---|
| Host session_file recovery | recovers committed header/events/checkpoint; torn tail not committed | `test_session_file`, `test_session_recorder_manager` |
| Host flash-journal backend recovery (mock) | last good committed boundary restored; idempotent | `test_flash_journal_backend`, `test_journal` |
| Host recorder persistence/reboot | RAM/mock-flash persistence and reboot/recover flows pass | `test_recorder_flash_persistence`, `test_session_recorder_reboot_recover_ble` |
| Hardware power-loss during header/event/crc/checkpoint/trailer | previously committed records readable; incomplete tail flagged/discarded; no corruption | **TBD** - execute per `docs/hardware/flash-spike.md` and `docs/hardware/on-flash-journal-format.md` |
| Overflow/full storage | append fails safely; prior committed sessions readable; no wrap-overwrite | **TBD** hardware measurement + host/mock tests |

### Hardware recovery procedure (draft)

1. Start a session and append known synthetic/real candidate events.
2. Force reset/power pull at each matrix point (header, event payload, frame CRC, checkpoint, trailer/final commit).
3. Reboot, run recovery, dump committed record count/sequence/checkpoint state over serial.
4. Repeat scan/reboot to confirm idempotency.
5. Record pass/fail, artifact logs, and anomalies. A failure that loses/corrupts previously committed data blocks Phase 1 exit (`docs/paddle.md` §5, §11).

## 6. Serial Capture

**Purpose:** capture reproducible evidence for bring-up, integration, and recovery debugging.

### Commands

```sh
# List ports
~/.platformio/penv/bin/pio device list

# Interactive monitor (configured: 115200, default+log2file filters, RTS/DTR off)
~/.platformio/penv/bin/pio device monitor -b 115200

# Explicit port example (replace with detected port)
~/.platformio/penv/bin/pio device monitor -p /dev/cu.usbmodem* -b 115200
```

Notes:
- `monitor_filters = default, log2file` is configured in `platformio.ini`; PlatformIO writes monitor logs under `logs/` (confirm local behavior before relying on it).
- If boot banner is missed, open monitor first, then single-tap RESET.
- For raw capture, `screen /dev/cu.usbmodemXXXX 115200` or `python3 -m serial.tools.miniterm /dev/cu.usbmodemXXXX 115200` can be used; record tool/version in evidence.
- Do not log raw audio or sensitive debug payloads in normal mode. Keep captures scoped to required diagnostics (`docs/paddle.md` §9).

### What to capture

- Build/flash command output and firmware commit.
- Boot banner, WHO_AM_I/config readback, first N CSV rows, periodic STATUS lines.
- For recorder integration: session start/stop/checkpoint/recover messages, event counts, overflow/recovery flags.
- For failures: reset reason if available, last good sequence/checkpoint, and exact reproduction steps.

## Evidence & Exit Gates

Before calling on-device integration "ready", collect evidence for:

- [ ] Pinned toolchain/board resolution recorded in `firmware/TOOLCHAIN.md`.
- [ ] IMU readback artifact (WHO_AM_I, config, CSV, STATUS) with board/SKU/revision and commit.
- [ ] Host Phase 1 tests pass from clean workspace; commands/results recorded.
- [ ] Mock-to-flash migration decision documented (raw region vs FS) with measured QSPI geometry.
- [ ] Hardware recovery matrix executed with artifacts; no committed-data corruption.
- [ ] Serial capture artifacts stored and linked from relevant `docs/hardware/*` spike/report.
- [ ] No raw audio in normal-mode storage/BLE/log paths; debug capture remains opt-in.

## References

- [`docs/paddle.md`](../paddle.md) — especially §3 hardware qualification, §4 architecture, §5 firmware/storage, §6 BLE sync, §10 build/runbook, §11 phased exit criteria.
- [`docs/plans/phase1-2-on-device-integration-checklist.md`](./phase1-2-on-device-integration-checklist.md)
- [`docs/plans/firmware-phase0-1-plan.md`](./firmware-phase0-1-plan.md)
- [`docs/plans/firmware-phase1-recorder-skeleton.md`](./firmware-phase1-recorder-skeleton.md)
- [`docs/plans/firmware-phase1-session-recorder-manager.md`](./firmware-phase1-session-recorder-manager.md)
- [`docs/hardware/imu-spike.md`](../hardware/imu-spike.md), [`docs/hardware/axis-mapping.md`](../hardware/axis-mapping.md)
- [`docs/hardware/flash-spike.md`](../hardware/flash-spike.md), [`docs/hardware/on-flash-journal-format.md`](../hardware/on-flash-journal-format.md)
- [`docs/hardware/ble-gatt-stub.md`](../hardware/ble-gatt-stub.md), [`docs/hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md)
- [`docs/hardware/phase0-evidence-log-template.md`](../hardware/phase0-evidence-log-template.md)
- [`scripts/test_host_cc.sh`](../../scripts/test_host_cc.sh), [`firmware/TOOLCHAIN.md`](../../firmware/TOOLCHAIN.md)
