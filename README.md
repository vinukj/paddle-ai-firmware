# Paddle AI (XIAO nRF52840 Sense + Mobile + Backend)

End-to-end paddle-sports sensor project for **Seeed Studio XIAO nRF52840 Sense**.

The system is designed around **offline-first store-and-forward**:
- NRF records real IMU + mic-derived features on-device during a session.
- Phone connects over BLE, starts/stops a device session, syncs recorded session bytes, processes analytics on-phone, then (optionally) uploads to backend.
- Live BLE stream is a debug/bonus path; **offline capture + sync is the main flow**.

> Status: Real end-to-end path validated on hardware (record offline → power-loss recovery → BLE sync → report). Wire formats/CRC placeholders are still v0-draft (see Limitations).

## What Works Now (Code)

- **Firmware (NRF52840 Sense / PlatformIO)**
  - Real IMU sampling (LSM6DS3) + PDM mic RMS/peak features (no raw audio stored/streamed).
  - Deterministic on-device candidate event detection (IMU threshold + debounce/cooldown).
  - **IMU + Sound gating** (default ON): event is counted only when IMU impact and mic transient are both present.
  - BLE GATT demo service (Bluefruit) with live stream + transfer/control chars.
  - Store-and-forward session commands over BLE: `START_SESSION (0x10)` / `STOP_SESSION (0x11)`.
  - Session bytes exposed for BLE sync; commit ACK + delete-after-sync supported.
  - **Persistent on-device storage**: session frames stream to onboard QSPI flash (P25Q16H 2 MB, raw `nrfx_qspi`, 1536 KB region) through a 4 KB sector cache; recovered on boot after reset/power loss; invalidated only after phone commit+delete. See *Storage, Capacity & Overflow* below.
- **Mobile app (Flutter, `mobile/`)**
  - One-button session flow: **Connect & Sync** (disconnected) / **Start Session** (connected) → play (can disconnect) → **End Session & Sync**. The tap always syncs any pending device session first.
  - **Storage warning**: at ≥80% of device storage the Session screen shows *“Paddle storage N% full — connect & sync soon so data is not lost when it fills.”* (checked at sync and every 30 s while recording).
  - Syncs pending session bytes from device, decodes session file v0, saves session/events locally, computes deterministic analytics on-phone, shows report.
  - Session duration setting (default 120 min) and IMU+Sound toggle in **Profile**.
  - Performance view shows user-friendly metrics with **live/synced** indicators (no raw IMU packet dump).
  - Local file-backed repository for sessions/events/artifacts.
  - Best-effort backend upload after local save (real data only).
- **Backend (`backend/`, Python stdlib + SQLite)**
  - Idempotent ingest API for sessions/events (`POST /v1/ingest/session`).
  - Feedback endpoint (`POST /v1/sessions/{device}/{session}/feedback`).
  - Session list/get endpoints for debug/coach.
- **Coach dashboard (`backend/coach_dashboard/`)**
  - Reads SQLite DB / real exported data (no synthetic seed data).

## Architecture (Offline-first)

1. **Phone connects** to `PaddleLive` over BLE.
2. Phone taps **Connect & Sync** / **Start Session**.
   - App syncs any pending on-device session first (if present).
   - App sends `START_SESSION` to NRF.
3. **NRF records locally** (IMU+mic features + candidate events streamed as framed records to QSPI flash — survives reset/power loss until synced+deleted). The START command also carries the phone wall-clock, stored in the session header as its real start timestamp.
4. Phone may disconnect / BLE can be off (out of range). NRF keeps running the session.
5. User returns and taps **Connect & Sync** / **End Session & Sync** (same one-tap action).
   - App reconnects, sends `STOP_SESSION` (best effort), pulls session bytes via BLE transfer chars, commits locally.
   - App decodes session file v0 and computes deterministic metrics on-phone.
   - App requests delete-after-commit on NRF (after local commit).
   - UI updates and opens session report.

## BLE Contract (Current Draft)

Service UUID: `00000001-5044-4c45-8000-000000000000`

| Characteristic | UUID | Purpose |
|---|---|---|
| Device Info | `00000002-...` | Device info (draft) |
| Session Index | `00000003-...` | Recorded session index for sync |
| Transfer Control | `00000004-...` | Start/Stop session + transfer commands |
| Data Chunk | `00000005-...` | Session-file chunk reads (store-and-forward sync) |
| Status/Error | `00000006-...` | Status/error (draft) |
| Live Stream | `00000007-...` | Live telemetry notifications (debug/bonus) |

Notes:
- **Live stream UUID was split from Data Chunk** to avoid collision (`00000007` = live, `00000005` = sync chunks).
- Transfer protocol is a minimal draft for real-device testing; may need hardware-specific tuning.

## Repository Layout

```text
.
├── src/                         # Firmware app entrypoints (Arduino/PlatformIO)
│   ├── main.cpp                 # Default IMU probe
│   └── ble_gatt_demo.cpp        # BLE demo (live + store-and-forward commands/sync)
├── firmware/                    # Firmware modules (BLE, detector, recorder, protocol, storage)
├── mobile/                      # Flutter mobile app
│   ├── lib/presentation/        # UI screens (Session/Dashboard, Profile, Sync, Report)
│   ├── lib/sync/                # BLE GATT sync client + orchestrator
│   ├── lib/analysis/            # Deterministic metrics/report builder
│   ├── lib/api/                 # Backend upload client
│   └── lib/data/                # Local repositories
├── backend/                     # Python stdlib ingest API + SQLite schema
│   └── coach_dashboard/         # Coach dashboard (real data / DB)
├── docs/                        # Protocol/contracts/notes
├── scripts/                     # Host tests / helpers
└── platformio.ini
```

## Prerequisites

### Firmware
- VS Code + PlatformIO IDE
- Python 3
- USB data cable
- Seeed XIAO nRF52840 Sense

### Mobile
- Flutter SDK (stable)
- Android/iOS device with BLE (real device recommended)

### Backend
- Python 3 (stdlib only; no pip install required for basic API)

## Firmware: Build / Flash

Run from repo root (not `mobile/`):

```bash
cd /Users/vinayjagtap/Codes/paddle-device
export PATH="$HOME/.platformio/penv/bin:$PATH"

# Flash BLE demo (recommended for mobile store-and-forward flow)
pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload

# Serial monitor
pio device monitor -b 115200
```

Other useful envs:

```bash
pio run -e seeed_xiao_nrf52840_sense -t upload          # default IMU probe
pio run -e seeed_xiao_nrf52840_sense_pdm_spike -t upload # PDM spike
pio run -e seeed_xiao_nrf52840_sense_qspi_spike_adafruit -t upload
```

## Mobile App: Run

```bash
cd /Users/vinayjagtap/Codes/paddle-device/mobile
flutter pub get
flutter run
```

### Mobile flow (main)
1. Open **Session** tab.
2. Tap **Connect & Sync** (then **Start Session** once connected/anew).
3. Play (you can turn phone BLE off / move away).
4. Return and tap **End Session & Sync** (or **Connect & Sync**).
5. Wait for sync + analytics processing; report opens from real synced data.

Settings (in **Profile** tab):
- **IMU+Sound** gating (default ON) — count hits only when IMU impact + mic sound trigger
- **Session duration** (default 120 min, auto-stop)

UI notes:
- Session screen shows **Performance** cards (Hits, Swing rate, Intensity, Performance score) with **live/synced** indicators.
- Offline store-and-forward is the primary path; live BLE is only a connection/debug signal.
- Raw IMU packet details are intentionally not shown in the main user flow.

## Backend: Run

```bash
cd /Users/vinayjagtap/Codes/paddle-device
python3 backend/run.py
```

Default: `http://127.0.0.1:8000`

Endpoints:
- `GET /health`
- `POST /v1/ingest/session`
- `POST /v1/sessions/{device_id}/{session_id}/feedback`
- `GET /v1/sessions`
- `GET /v1/sessions/{device_id}/{session_id}`

## Coach Dashboard: Run

```bash
cd /Users/vinayjagtap/Codes/paddle-device
python3 backend/coach_dashboard/app.py
```

Uses backend SQLite DB / real exported data (no synthetic seed data).

## Tests

### Firmware host tests
```bash
cd /Users/vinayjagtap/Codes/paddle-device
./scripts/test_host_cc.sh
```

### Mobile
```bash
cd /Users/vinayjagtap/Codes/paddle-device/mobile
flutter analyze
flutter test
```

### Backend
```bash
cd /Users/vinayjagtap/Codes/paddle-device
python -m unittest discover -s backend/tests -v
```

## Data / Detection Notes (Current)

- **Shot/event detection is deterministic** (threshold + debounce/cooldown), not ML.
- **IMU+Sound required by default**:
  - IMU detects impact candidate.
  - Mic RMS/peak confirms sound/transient.
  - If sound is missing (and setting is ON), candidate is suppressed.
- Metrics are deterministic computations from real recorded/synced data (see *Detection & Metrics*).
- No HR, no UWB, no stroke-class ML, no ball-outcome truth is fabricated.

## Storage, Capacity & Overflow

### Where the data lives
- **Device (QSPI flash)**: session frames stream to a **1536 KB region** of the onboard
  P25Q16H (2 MB) QSPI flash at address `0x000000`, through a single 4 KB sector cache.
  Framing is the session-file v0 format: `[u16 type][u16 payload_len][u32 seq][payload][u16 payload_crc][u16 frame_crc]`
  (CRC-16/CCITT-FALSE placeholders). Sectors are erased+programmed wholesale on flush
  (sector-full, every 2 s while recording, and on STOP) with full-sector read-back verify + retry.
  QSPI transfers are word-based, so reads/writes are rounded to 4-byte multiples.
- **Recovery**: on boot the firmware scans frames from address 0 (CRC-validating each),
  restoring header/events/committed checkpoint (or trailer). A torn/unflushed tail sector
  is discarded by the scan; everything up to the last valid checkpoint/trailer survives
  reset, power loss, and even firmware reflash (DFU does not touch QSPI).
- **Deletion**: the flash image is invalidated (sector 0 erased) **only** after the phone
  has downloaded, decoded, committed locally, sent commit-ACK, and requested delete
  (BLE op `6`). Until then it is never overwritten.

### Bytes per record
| Record | Payload | Frame size |
|---|---|---|
| Session header | 128 B | 140 B |
| Candidate event | 64 B | **76 B** |
| Checkpoint (commit boundary) | 18 B | 30 B |
| Session trailer | 64 B | 76 B |

Checkpoints are written when the event count changes (checked on the 2 s refresh) and
explicitly on STOP — typically ≪1 checkpoint per event in bursts, up to 1 per event worst-case.
BLE sync adds a transient 12 B header per ≤180 B chunk (not stored).

### Capacity
- Region: **1536 KB** → `(1572864 − 140 − 76) / (76…106 B/event)` ≈ **15,000–20,000 candidate events**.
- At a continuous candidate every ~3 s (including air swings): **~12+ hours**.
  At rally pace (~1 hit / 2 s): **~8 hours**. Normal practice with breaks: well over a day.
- The phone estimates usage from the session-index `byte_length` (committed bytes) vs the
  1536 KB region and warns at **≥80%**: *“Paddle storage N% full — connect & sync soon so
  data is not lost when it fills.”*

### When storage fills
Recording **stops advancing** (`overflowed`): the committed prefix up to the last
checkpoint/trailer is preserved and remains fully syncable. It is **never FIFO** —
unsynced data is never overwritten. Space frees only after phone sync + delete-after-commit
(or an explicit new START, which discards the previous unsynced session; the app syncs
pending data before starting, so this is normally safe).

## Detection & Metrics

### On-device detection (deterministic, no ML)
- IMU at ~50 Hz (LSM6DS3 accel mg + gyro mdps, int32) + PDM mic features over 100 ms windows
  (peak + RMS; no raw audio stored/streamed).
- A candidate is emitted when any axis crosses **accel ≥2500 mg** or **gyro ≥250 dps**
  on 2 consecutive samples, then a **150-sample (~3 s) cooldown** applies.
  (Configured pre/post windows of 40/80 samples are not yet used to extend the window — the
  emitted window is the threshold-crossing segment; feature extraction runs over the ring buffer.)
- **IMU+sound gate (default ON, Profile setting)**: a candidate counts as a hit only if the
  recent mic peak (in-progress or last completed 100 ms window) is **≥2500** (raw PDM units —
  air-swing whoosh observed <~1900, ball/tap transients ≫2500). Unconfirmed candidates are
  still recorded with their mic features; the phone filters them out of hit counts.
  With the gate OFF, every candidate counts.
- Known saturation: the frozen v0 event record stores gyro peaks as int16 mdps (±32.7 dps)
  and live packets clamp gyro magnitude at 65535 mdps — gyro-derived intensity saturates on
  hard swings; accel carries the intensity signal. Detector/features internally use int32.

### Phone analytics (`mobile/lib/analysis/deterministic_metrics.dart`)
Computed on-phone from confirmed events, deterministically, from real features only.
Live and synced use the **same** computation (live from device type-2 packets, synced from
decoded session frames), so numbers converge at sync. Per-event `intensity_proxy` uses
peak-accel/gyro **magnitudes**; aggregate peak stats use per-axis maxima.

- `intensity_proxy = (0.6·(peakAccel/1000) + 0.4·(peakGyro/1000)) · (0.5 + clamp(duration_s, 0.05, 2))`
- `eventsPerMinute = count / ((last.start − first.start) / 60s)` (hit-span based)
- `performanceScore = 0.30·volume + 0.20·cadence + 0.25·intensity + 0.25·consistency`, where
  volume saturates at 60 hits, cadence at 60/min, intensity at proxy 10
- `consistencyScore = 100·(1 − (0.6·timingCV + 0.4·intensityCV)/2)`, CVs clamped to [0, 2]
- `smoothnessIndex = 100 / (1 + (avgJerk/avgPeakAccel)/5)`
- `workloadProxy = Σ intensity_proxy` over accepted (CRC-ok) events
- Session **duration** shown on the Last Session card = last confirmed event end − first
  confirmed event start (device monotonic timestamps). **Started** = header wall-clock
  start timestamp sent by the phone at START (real date/time; older sessions recorded
  before this show `unknown`).

### Data retained on the phone (for ML/export)
Every sync saves, per session: the **raw session bytes** (`<sessionUuid>.bin` + `.json`
metadata in the local artifact repository) and the **decoded candidate events** in the
session repository. Export models live in `mobile/lib/export/`. No synthetic data is ever
generated; unavailable signals (HR, UWB, ball outcome, stroke class) remain unavailable.

## Limitations / Known Gaps

- **Physical validation still required** (real device + phone BLE range/power-cycle behavior).
- **Gyro saturation in stored records**: v0 event records clamp gyro peaks to int16 mdps and live packets clamp gyro magnitude to 65535 mdps; intensity therefore saturates on hard swings (accel still discriminates). A v1 record format should widen gyro fields.
- **Detector window**: pre/post-trigger extension is configured but not yet applied by the stub detector; windows are threshold-crossing segments only. Thresholds/cooldown are demo-tuned, not validated on rally footage.
- BLE transfer/sync is **draft/minimal** (simple command/chunk format). May need hardware-specific tuning.
- Auto background sync on reconnect is not fully implemented (current flow is one-tap reconnect/sync).
- No on-device LLM is required for metrics correctness. A small on-device LLM (e.g. Cactus) may be used later only for coaching text summaries from computed metrics (must not invent data).

## Troubleshooting

- **`pio` command run from wrong folder** (`NotPlatformIOProjectError`)
  - Run PlatformIO commands from repo root: `/Users/vinayjagtap/Codes/paddle-device`
- **No sessions found after sync**
  - Ensure the latest firmware is flashed and you used **Connect & Sync** / **Start Session** (not just live connect).
  - Ensure session was started/stopped on device, and IMU+Sound events actually occurred.
  - Try a firmer impact with audible sound; or temporarily disable IMU+Sound in Profile for debug.
- **Android BLE `GATT_ERROR (133)`**
  - Usually transient; app retries reads. Keep phone close, toggle BLE/reconnect and retry sync.
- **No analytics after sync**
  - Ensure you rebuilt/reflashed both firmware and mobile after latest changes.
  - Confirm the session had detected hits (IMU+sound gate may suppress events).

## Safety / Integrity

- No synthetic/dummy data is used in the real ingestion/analytics path.
- Unavailable signals remain unavailable (not guessed).
- Raw audio is not stored or streamed; only derived mic features are used.
