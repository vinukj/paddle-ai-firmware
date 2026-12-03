# Firmware Phase 0/1 Plan — XIAO nRF52840 Sense (PlatformIO)

Source: synthesized from `docs/paddle.md` (source of truth), current repo baseline, and Seeed XIAO references.

## Baseline (current repo)

- **Toolchain/config**: `platformio.ini` pins `platform = https://github.com/Seeed-Studio/platform-seeedboards.git`, `board = seeed-xiao-afruitnrf52-nrf52840-sense`, `framework = arduino`, 115200 monitor, RTS/DTR off. No `lib_deps`, no pinned platform ref/commit.
- **Firmware**: `src/main.cpp` is a minimal USB-CDC/LED heartbeat baseline; it prints chip info and advertises LSM6DS3TR-C + PDM (`src/main.cpp:34-36`, `52-66`). No IMU/PDM/storage/BLE logic.
- **Board definition**: `boards/seeed_xiao_nrf52840_sense_usb.json` exists but is **not** referenced by `platformio.ini`; README calls it optional/unused (`README.md:48-50`). It declares nRF5 core, S140 7.3.0, TinyUSB flags, `nrfutil` upload, 811008B flash / 237568B RAM.
- **Spec/plan**: `docs/paddle.md` is the source of truth; Phase 0/1 are defined at `docs/paddle.md:387-392` with detailed requirements in `docs/paddle.md:79-118,135-206,308-346,399-412`. `docs/plans/implementation-plan.md` is a high-level checklist that this plan concretizes.

## Phase 0 — Hardware/Toolchain Spike (gate before feature work)

**Goal:** turn assumed board/framework capabilities into measured facts. Aligns with `paddle.md` §3 “Hardware qualification spike” (`:109-118`), §10.B (`:326-336`), Phase 0 exit (`:390`).

| Area | Exact choices to validate now | Validate / record | Pass gate | Evidence artifact |
|---|---|---|---|---|
| Toolchain | Keep **PlatformIO + Arduino framework** as candidate; pin Seeed platform to exact git ref/tag/commit, not floating `HEAD`. Confirm actual board ID resolved by installed package (`pio pkg list`, `pio boards seeed`, `pio project config`). | OS, PlatformIO Core, Python, platform package commit, Arduino core version, compiler, `board`, resolved FQBN-equivalent, upload protocol, SDK/SoftDevice, lib versions. | Clean-machine build+upload+serial works from pinned config; no guessed IDs. | `firmware/TOOLCHAIN.md`, `platformio.lock`/pin notes, build log. |
| Board definition | Decide: use package board `seeed-xiao-afruitnrf52-nrf52840-sense` **or** local custom board JSON. Do not keep both ambiguous. | Which definition PlatformIO actually uses; USB VID/PID, ldscript, SoftDevice, max flash/RAM, variant, bootloader. Reconcile `boards/seeed_xiao_nrf52840_sense_usb.json` vs package board. | One authoritative board config; USB CDC enumerates after flash (`README.md:220-224` risk). | Board-resolution note in `TOOLCHAIN.md`; remove or clearly document unused JSON. |
| IMU library | Candidates to bench on this exact core: **Seeed_Arduino_LSM6DS3** (XIAO common), **SparkFun LSM6DS3 Arduino Library**, or ST/Adafruit alternative only if compatible. Select one after SPI/I2C/API/timestamp/range checks. | WHO_AM_I (`0x6A` expected for LSM6DS3TR-C, verify on board), I2C address, accel/gyro ODR/range settings, raw-to-physical unit scaling, data-ready/timestamp behavior, saturation, axis mapping. | Stable reads at selected ODR; no saturation in representative swings or saturation flagged; axis map documented. | `docs/hardware/imu-spike.md`, CSV/log plots, axis photo/table. |
| PDM/audio | Use framework-provided PDM path compatible with selected core (**Adafruit nRF52 PDM / nRF PDM** via Seeed package) only after concurrency test; avoid duplicate TinyUSB/PDM libs. | PDM init, sample rate/buffer timing, CPU/RAM while IMU+BLE active, feature extraction only (RMS/envelope/band/transient), no raw audio stored in normal mode. | PDM can be disabled cleanly; no raw audio in normal logs/storage; timing stable under load or mic explicitly deferred. | `docs/hardware/pdm-spike.md`, feature dump samples. |
| Flash/journal | Validate **onboard 2MB QSPI** actual device/driver path exposed by chosen core. Candidates: Adafruit InternalFileSystem/LittleFS_QSPIFlash or core-equivalent; only if proven on Seeed package. | Flash ID/capacity, erase/page size, filesystem/API, usable bytes after firmware/bootloader/FS metadata, append+CRC+reboot recovery, power-loss during write. | Measured `usable_session_bytes`; append-only journal recovers without corrupting committed records. | `docs/hardware/storage-spike.md`, power-loss test log. |
| BLE stack | Candidates: **Adafruit Bluefruit nRF52** (if bundled/compatible with selected core) vs **ArduinoBLE**; pick based on GATT server control, MTU/chunk behavior, notify/indicate, coexistence with TinyUSB + IMU/PDM. | Advertise/connect on Android+iOS, MTU, throughput, connection params, memory/CPU under concurrent load. | Stable connection + basic GATT read/notify while IMU sampling/logging active. | `docs/hardware/ble-spike.md`. |
| Concurrency/power | Arduino loop + interrupt/DMA/timer strategy as needed; move to lower-level SDK only if measured inadequate (`paddle.md:117`). | IMU + optional PDM + event detection + flash append + BLE active; sample loss, jitter, current draw, battery runtime, thermal. | Selected config meets sample-loss/power budget; otherwise record required SDK/core change. | `docs/hardware/concurrency-power.md`. |

### Phase 0 implementation steps (concrete)

1. **Freeze baseline and capture environment** (`paddle.md:109,328-329`).
   - Keep `src/main.cpp` building as smoke test; tag it `baseline/usb-cdc`.
   - Add `firmware/TOOLCHAIN.md`: record `pio --version`, board package source/ref, resolved board, compiler, libs. Pin platform ref in `platformio.ini` (replace floating git URL with commit/tag once verified).
   - Reconcile board config: either delete/rename `boards/seeed_xiao_nrf52840_sense_usb.json` or wire it intentionally; document the decision in README.

2. **IMU bring-up (LSM6DS3TR-C)** (`paddle.md:90,112,332`).
   - Add `lib_deps` only after selection; start with one IMU probe sketch path under `firmware/` or a PlatformIO env `env:imu_probe`.
   - Implement probe: init I2C, read WHO_AM_I/device ID, configure accel/gyro range+ODR (start 104/208 Hz candidate per `paddle.md:147`), read raw samples, convert units, print timestamp (`micros()`/monotonic).
   - Add saturation counters: flag raw values at configured full-scale limits; log max abs per axis over window.
   - Axis mapping test: physical +X/+Y/+Z racket orientations, slow rotation, gravity vector at rest; produce a mount/orientation table. Store mapping as config, not hardcoded assumption.
   - Stationary bias check: compute gyro bias/gravity baseline over still period; record temperature if available.

3. **PDM bring-up, feature-only** (`paddle.md:84,114,141,301`).
   - Separate `env:pdm_probe`; verify mic init/start/stop and buffer callback timing.
   - Extract only compact features in RAM: RMS/envelope peak, simple band/transient energy, optional transient offset. **Do not write raw PCM to flash in normal mode**.
   - Stress with IMU active: measure dropped buffers, callback overrun, CPU impact. If unstable, mark audio optional/disabled for MVP and keep interface behind feature flag.

4. **Flash/journal qualification** (`paddle.md:82,115,201-206`).
   - Identify actual QSPI flash and FS available on selected core; record raw capacity and usable bytes.
   - Implement tiny append-only record test: fixed-size record + CRC16 + sequence + commit marker; power-cycle/pull-power during writes; verify previous committed records readable.
   - Measure write latency and erase behavior; define reserved margin (>=15-20% per `paddle.md:201`) and max event count formula.

5. **BLE/concurrency smoke** (`paddle.md:116,211-231,334`).
   - Minimal GATT service: device info + dummy session index + notify counter. No full sync yet.
   - Run IMU sampling + optional PDM feature + flash append dummy + BLE advertising/connection. Log sample gaps, overflows, reset reason.
   - Record current draw in advertising, connected idle, active logging.

6. **Phase 0 exit review** (`paddle.md:390`).
   - Produce a single decision log: selected board def, platform pin, IMU lib, PDM path, flash/FS API, BLE stack, selected ODR/ranges, measured usable bytes, known gaps. Block Phase 1 on unresolved concurrency/storage corruption.

## Phase 1 — Protocol & Deterministic Recorder

**Goal:** durable, versioned, compact candidate-event recording with recovery and golden vectors. Aligns with `paddle.md` §5 (`:135-206`), §10.A/D (`:310-325,374-385`), Phase 1 exit (`:391`).

| Workstream | Concrete implementation | Validation / exit |
|---|---|---|
| Versioned binary protocol | Create `protocol/` spec: schema v0 header, 64-byte event record (or reviewed successor), trailer/checkpoint, flags, units/scales, CRC params, endianness. No native struct dumps (`paddle.md:160`). | Golden vectors decode identically in firmware C/C++ tests and Dart tests. |
| Session journal | Append-only journal in flash: session header -> event records -> periodic checkpoint -> trailer/complete flag. Reserve capacity; never overwrite unsynced committed sessions (`paddle.md:205`). | Power interruption preserves previously committed records; incomplete final record marked/truncated safely. |
| Candidate detector + ring buffer | RAM pre-trigger/post-trigger ring buffer; recall-biased detector producing candidate events, not stroke truth (`paddle.md:141-144,416`). | Deterministic segmentation on synthetic/input fixtures; dropped-sample/clipping flags emitted. |
| Compact feature extraction | Per-event stats: peak/RMS accel+gyro by axis, jerk proxy, phase durations, relative attitude delta (optional, validity-flagged), audio features when enabled (`paddle.md:162-185,105-108`). | Feature values match golden fixtures; units/scales versioned in session header. |
| Debug/raw capture mode | Explicit opt-in, short windows, separate from normal mode; no continuous raw audio (`paddle.md:149-157,381`). | Normal mode writes only compact records; debug mode gated and clearly flagged. |

### Phase 1 implementation steps (concrete)

1. **Create protocol contract first** (`paddle.md:160-188,310-325`).
   - Add `protocol/schema/v0.md` (or `.yaml/.json` + md): byte offsets, types, endianness, units, flag bits, CRC-16 parameters, sentinel values, versioning/migration rules.
   - Add `protocol/golden/vectors/*.bin|.json`: header, valid event, clipped event, audio-unavailable event, truncated trailer, CRC-bad case.
   - Add `protocol/README.md` with compatibility rules and "no struct dump / no duplicated offsets" rule.

2. **Firmware module split** (see file structure below).
   - `config/`: board pins, axis map, sensor profile, build flags.
   - `drivers/imu_lsm6ds3`: init, configure, read FIFO/sample, unit conversion.
   - `drivers/pdm_mic`: optional; feature frames only.
   - `sensing/ring_buffer`: fixed-capacity pre-trigger buffer with timestamps/seq.
   - `sensing/candidate_detector`: threshold/windowing/state machine; emits candidate boundaries.
   - `features/event_features`: deterministic stats; versioned feature extractor.
   - `storage/journal`: append, checkpoint, CRC, recovery, session index, overflow flag.
   - `protocol/codec`: explicit encode/decode for header/event/trailer; shared with host tests where possible.

3. **Event record implementation** (`paddle.md:162-189`).
   - Start from the proposed 64-byte schema but treat as **v0 draft until reviewed**. Add schema version and feature-version fields/flags as needed.
   - Encode with explicit little-endian helpers; add static asserts/tests for offsets/sizes.
   - Session header must include firmware/protocol/schema versions, sensor profile, ranges/ODR/scales, axis map/calibration ID, monotonic clock origin metadata, and capability flags. No wall-clock dependency (`paddle.md:187`).

4. **Storage/journal behavior** (`paddle.md:190-206,375-379`).
   - Append-only segments or single journal with commit markers; CRC per record and session digest/trailer.
   - On boot: scan/validate journal, recover last good checkpoint, mark incomplete session if needed.
   - Capacity: compute max events from measured usable bytes minus reserve; expose remaining capacity; on low/full, stop safely, set overflow/truncation flag, never overwrite unsynced sessions.
   - Add wear-aware write pattern only if supported by chosen FS; at minimum avoid tight rewrite loops.

5. **Test harness** (`paddle.md:391,323-325`).
   - Host-side unit tests for codec/CRC/endianness using golden vectors (PlatformIO `native` env or small CMake/Dart-shared fixtures).
   - Firmware integration test mode: generate synthetic events, persist, reboot, verify recovery/count/digest.
   - Add CI jobs: `pio run` for device env + native protocol tests + Dart decode tests once `mobile/` exists.

## BLE/GATT constraints to design for (Phase 1 awareness, Phase 2 implementation)

Phase 0/1 should not paint BLE into a corner; full GATT is Phase 2 (`paddle.md:392`), but recorder/journal must support it.

- **Custom GATT, versioned**: freeze UUIDs, MTU/chunking, errors in protocol doc; BLE connect != sync (`paddle.md:213`).
- **Required capabilities**: device info, session index, transfer control/resume cursor, chunked data with session+offset/seq+CRC, status/errors (`paddle.md:215-222`).
- **Loss-safe sync**: idempotent resume; dedupe by `(device_id, session_id, event_sequence)`; phone commits before ACK; device deletes only after ACK; no UI-state streaming of unbounded data (`paddle.md:224-231`).
- **Firmware constraints**: journal records must be immutable/addressable by sequence/range; CRCs verifiable per chunk/record/session; BLE callbacks must not block sensor acquisition or flash commit path (`paddle.md:140,303`).
- **Security/privacy**: validate lengths/offsets/counts; no phone-supplied arbitrary flash offsets; CRC is not auth; evaluate pairing/bonding before destructive delete (`paddle.md:302-304`).

## Proposed file structure changes

Keep the root PlatformIO build working during spike; evolve toward the spec layout (`paddle.md:310-323`) without a big-bang move.

```text
/Users/vinayjagtap/Codes/paddle-device/
  platformio.ini                  # add pinned envs: base, imu_probe, pdm_probe, storage_probe, native_test
  boards/
    seeed_xiao_nrf52840_sense_usb.json   # keep only if authoritative; else remove/document
  src/
    main.cpp                      # baseline smoke; later thin app entry
  firmware/                       # Phase 0/1 code as it grows (or keep src/ + lib/; pick one)
    TOOLCHAIN.md
    app/
    config/
    drivers/
      imu_lsm6ds3/
      pdm_mic/
      qspi_flash/
    sensing/
      ring_buffer/
      candidate_detector/
    features/
    storage/
      journal/
    ble/                          # Phase 2 stub/interfaces only
  protocol/
    README.md
    schema/v0.md
    golden/
  test/
    native/                       # codec/CRC/golden vector tests
    embedded/                     # on-device smoke/integration
  docs/
    paddle.md
    plans/implementation-plan.md
    hardware/                     # spike reports: imu, pdm, flash, ble, power
```

**Pragmatic first move:** add `protocol/`, `docs/hardware/`, `firmware/TOOLCHAIN.md`, and PlatformIO `test/` + probe envs before reorganizing `src/`. Avoid premature split if it breaks the known-good build (`README` baseline intent).

## Specific risks / decisions to keep visible

| Risk | Why it matters | Mitigation / decision gate |
|---|---|---|
| Floating Seeed platform git URL (`platformio.ini:3`) | Builds drift; unreproducible spikes. | Pin exact commit/tag after Phase 0; record in `TOOLCHAIN.md` (`paddle.md:328,335`). |
| Ambiguous board definition (`platformio.ini` vs `boards/*.json`) | Wrong core/USB/flash settings can break upload or runtime. | Make one source authoritative; validate USB CDC and flash size at boot. |
| LSM6DS3TR-C library/core compatibility | Wrong driver gives bad units, no timestamps, or stalls I2C. | Bench at least one known-good lib; confirm WHO_AM_I, ODR, range, FIFO/timestamp behavior before detector work (`paddle.md:112`). |
| IMU saturation on real swings | Clipped peaks invalidate event features. | Log clipping flags; test representative swings; raise range or mark unusable (`paddle.md:103,113`). |
| No magnetometer / attitude overclaim | Yaw drifts; dynamic accel breaks gravity correction. | Event-local relative rotation only, validity-flagged; never absolute face angle (`paddle.md:105-108,402`). |
| PDM + IMU + BLE + flash concurrency | Audio callbacks or BLE can starve sampling/logging. | Measure sample loss/jitter under load; defer mic or change architecture if unstable (`paddle.md:114,116,140`). |
| QSPI flash/FS behavior on Seeed package | Nominal 2MB != usable; wrong FS causes corruption/wear. | Measure usable bytes, erase/write latency, power-loss recovery before Phase 1 journal (`paddle.md:82,115,201,409`). |
| Feature-only record insufficiency | Phone model may need info discarded by compact schema. | Keep schema versioned; add explicit debug raw-window mode; validate feature sufficiency early (`paddle.md:155-157,403`). |
| False candidates filling storage | Recall-biased detector can exhaust flash. | Measure event rate in field; capacity from measured usable bytes; safe stop + overflow flag, no overwrite (`paddle.md:201-206,404`). |
| Raw audio/privacy leakage | Mic can capture speech; easy to leak in logs/debug. | Normal mode: features only, no raw PCM/audio in flash/BLE/logs; debug capture explicit/consented (`paddle.md:301,381,405`). |

## Suggested immediate execution order (1-2 week spike)

1. Pin/record toolchain + resolve board-definition ambiguity; keep baseline build green.
2. IMU WHO_AM_I + raw stream + axis/saturation test (`env:imu_probe`).
3. QSPI/FS identify + append/CRC/power-loss mini-journal (`env:storage_probe`).
4. PDM feature-only probe under IMU load (`env:pdm_probe`).
5. BLE + IMU + storage concurrency smoke; capture current draw.
6. Write `protocol/schema/v0.md` + golden vectors; implement codec + native tests before full recorder. 

*This plan intentionally follows `docs/paddle.md`’s rule: do not hardcode unbench-tested rates, board IDs, libraries, flash capacity, or BLE stack choices; promote them from “candidate” to “selected” only after Phase 0 evidence (`paddle.md:94,109-118,147,201`).*
