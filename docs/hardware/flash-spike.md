# Flash / QSPI Persistence Spike — XIAO nRF52840 Sense

**Date:** (TBD — to be filled during Phase 0 execution)  
**Status:** DRAFT plan (read-only JEDEC probe attempted on hardware; no usable QSPI evidence captured yet)  
**Board target:** Seeed Studio XIAO nRF52840 Sense (exact SKU/revision to be confirmed per `docs/paddle.md` §3)  
**Scope:** Phase 0 qualification for durable event journaling (per `docs/plans/firmware-phase0-1-plan.md` §Phase 0, “Flash/journal”). Work limited to planning + draft interfaces/skeletons in this repo state.

> **DRAFT / NOT VERIFIED.** No unverified claims are made here. Any numbers, IDs, driver names, or capacities marked “TBD” must be measured on the actual board/toolchain before being treated as facts.

## 1) Goals (from spec)

- Determine the **actual onboard QSPI flash device** present (manufacturer/JEDEC ID if readable), **raw capacity**, and geometry (page size, erase sector/block sizes) on the chosen firmware/toolchain path.
- Determine **usable bytes** available to session journaling after firmware, bootloader/SoftDevice (if any), filesystem/metadata overhead, and a **reserved safety margin (≥15–20%)** per `docs/paddle.md` §5.
- Validate a **durable append + CRC + power-loss recovery** path using the exact storage API selected.
- Inform selection of a **flash backend strategy** for `firmware/storage/journal.*` (current RAM-backed draft) without overwriting unsynced committed sessions.

References (source of truth): `docs/paddle.md` §3 (Hardware qualification spike, flash item), §5 (Storage sizing/overflow), §10.B; `docs/plans/firmware-phase0-1-plan.md` Phase 0 “Flash/journal”.

## 1b) Repo spike status (2026-12-04, DRAFT)

- Added `src/qspi_spike.cpp` (READ-ONLY: JEDEC/RDSR/read 16B at addr 0, no erase/write) and PlatformIO env `seeed_xiao_nrf52840_sense_qspi_spike`.
- Added `src/qspi_spike_adafruit.cpp` (READ-ONLY: Adafruit_SPIFlash begin/JEDEC/size/read 16B, no erase/write) and env `seeed_xiao_nrf52840_sense_qspi_spike_adafruit`.
- Build: SUCCESS for both envs.
- Hardware attempts (XIAO nRF52840 Sense, `/dev/cu.usbmodem2101`):
  - `nrfx_qspi` probe: flashed, no serial output captured; USB CDC port present but no probe output. Suspected hang in `nrfx_qspi_init()` (or before visible output).
  - `Adafruit_SPIFlash` probe: flashed, no serial output captured; same symptom (USB CDC port present, no output). Probe now has staged serial markers (`SETUP:QSPI_SPIKE_READY`, `flash_begin: calling...`) for next debug pass.
- Default IMU probe restored after each attempt. No flash erase/write performed.
- Likely issue/TBD: USB CDC serial capture timing, or flash init blocking before prints are observed; also possible board/core/QSPI transport conflict. Next iteration: capture from boot with reset-timed serial, use SWD/RTT, or test with UF2 mass-storage/LED heartbeat + minimal serial. Do **not** claim flash identity/capacity until JEDEC output is captured.

## 2) Validation plan (what to do)

### 2.1 Identify toolchain + storage driver path (prerequisite)

- Record the **exact** PlatformIO environment, board definition in use, platform package/git ref, Arduino core version, and any filesystem/QSPI libraries enabled (from `firmware/TOOLCHAIN.md` once created/updated).
- Decide and document which **authoritative path** will be tested first (examples only; must be verified):
  - Adafruit/Seeed nRF52 core QSPI flash API / `InternalFileSystem` + LittleFS on QSPI (name/path **TBD** on this repo’s pinned core), OR
  - A lower-level QSPI driver provided by the selected SDK/core (**TBD**).
- **Do not** assume TinyUSB, BLE, or IMU libraries are compatible with a given QSPI FS until tested concurrently.

### 2.2 QSPI device identification (measure)

Capture (serial logs or test harness output):

- **JEDEC ID / chip ID** read via the chosen driver/API (TBD command sequence).
- **Declared/raw capacity** from driver (bytes). Record whether this matches expected 2 MB class for XIAO nRF52840 Sense board family claims **only after measurement** (do not treat wiki/board notes as guaranteed without verification).
- **Geometry**: page program size, erase sector size(s), erase block size(s) if exposed, **sector count**.
- **Protection/state notes**: any write protection, quad mode enable behavior, power-up timing constraints (TBD from datasheet/driver).

### 2.3 Usable bytes measurement (measure)

On the **finalized firmware image layout** for this spike:

- Measure or compute:
  - Flash regions reserved by bootloader/SoftDevice (if present in this build).
  - Application code/data footprint impact (approximate).
  - Filesystem/formatting overhead (metadata, wear-leveling structures) if using a FS (**TBD**).
  - Any reserved “scratch”/OTA area if applicable (**TBD** — may be none).
- Define **`usable_session_bytes`** = bytes available to the journal partition/region after the above, then apply **≥15–20% safety margin** (per `docs/paddle.md` §5). Record the formula and the final number.
- Produce a short table in this doc (filled later): `raw_capacity`, `reserved_boot/stack?`, `fs_overhead_est/actual`, `margin_pct`, `usable_session_bytes`.

### 2.4 Filesystem / storage API options (evaluate, then pick)

Evaluate candidates **only as applicable to the chosen core** (all TBD until tested):

- **Option A:** Raw/linear flash region access (custom append journal, explicit erase policy). Pros/cons TBD after API review.
- **Option B:** LittleFS (or other FS) on QSPI via core library. Pros/cons TBD (wear leveling, crash behavior, overhead).
- **Option C:** Other core-provided block device. TBD.

For the chosen option, document: API calls used, alignment/erase rules, maximum single write, and whether random writes are allowed (journal should be append-oriented).

### 2.5 Append / CRC / checkpoint behavior tests (measure)

Using a **small test program** (probe env or integration test) that mimics `firmware/storage/journal` semantics:

- Write a sequence of fixed-size framed records (length-prefixed + CRC) to the chosen backend.
- After each N records, perform a **checkpoint** marker write (format TBD; must align with eventual protocol/journal design).
- Verify:
  - **Append-only** behavior in practice (no silent overwrite of committed region).
  - **CRC coverage** matches the agreed scheme (note: current RAM draft uses a placeholder CRC; final CRC parameters are TBD per protocol).
  - Read-back of committed records matches written payloads (bit-exact for test data).
- Record measured **write throughput/latency** (approximate) and any blocking behavior relevant to BLE/IMU concurrency (qualitative + timing notes).

### 2.6 Power-loss / recovery test plan (execute on hardware)

Test matrix (minimum; expand as needed):

1. **Clean power cycle** after checkpoint: reboot → scan/recover → expected record count and checkpoint state.
2. **Power loss during record append** (interrupt write mid-way): reboot → recovery must **not** corrupt previously committed records; incomplete tail must be detected and handled per journal rules (truncate/discard uncommitted tail as designed).
3. **Power loss during checkpoint write**: reboot → recovery behavior documented (committed up to previous checkpoint or defined state).
4. **Repeated stress** (optional): many cycles to surface wear/corruption patterns (note endurance limits are TBD from datasheet).

For each case record: procedure, number of iterations, pass/fail, logs/hexdump summary (if available), and any anomalies.

### 2.7 Concurrency notes (plan)

- Re-test flash writes while **IMU sampling** and **BLE** are active (overlap with `docs/plans/firmware-phase0-1-plan.md` concurrency smoke). Record whether flash operations block, cause missed samples, or require a queue.
- Confirm no conflict with **TinyUSB**/PDM if enabled simultaneously (TBD).

## 3) Measurements to record (checklist)

Fill this section during execution (no guessed values):

- [ ] Board SKU/revision (exact): __________
- [ ] PlatformIO env + platform/git ref + Arduino core version: __________
- [ ] QSPI JEDEC/chip ID: __________
- [ ] Raw capacity (bytes, measured): __________
- [ ] Geometry (page/erase sizes): __________
- [ ] FS/backend chosen: __________ (and why, short)
- [ ] `usable_session_bytes` (measured/derived): __________ (with margin % used: __________)
- [ ] Max safe event count estimate (method + inputs): __________ (cross-check with `docs/paddle.md` §5 sizing tables conceptually; use measured bytes)
- [ ] Append+CRC+checkpoint test summary: __________
- [ ] Power-loss recovery results (cases 1–4): __________
- [ ] Concurrency observations (IMU/BLE/PDM): __________
- [ ] Open risks / blockers: __________

## 4) Expected deliverables from this spike (artifacts)

- This file updated with **measured** results (replace TBDs) or a clear “incomplete” note.
- Optional logs/captures stored under `docs/hardware/` (e.g., `flash-spike-log.txt`) if added later — **not required** for this draft task.
- Decisions fed back into: `firmware/TOOLCHAIN.md` (when created), `docs/plans/firmware-phase0-1-plan.md` Phase 0 exit notes, and implementation of a real flash backend behind the journal interface.

## 5) Relationship to code skeletons (this repo)

Draft interfaces/skeletons created alongside this plan (see repo paths):

- `firmware/drivers/qspi_flash/qspi_flash.h` — low-level QSPI/flash driver abstraction stub (API sketch only; **no hardware calls implemented/verified**).
- `firmware/storage/flash_journal_backend.h` — flash-backed journal backend interface stub intended to align with `firmware/storage/journal.h` semantics (append-only, CRC/checkpoint TBD, overflow, never overwrite committed region in design).

These files are **placeholders** with TODOs. They must not be described as working until validated on hardware.