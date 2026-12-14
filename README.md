# Paddle AI (XIAO nRF52840 Sense + Mobile + Backend)

End-to-end paddle-sports sensor project for **Seeed Studio XIAO nRF52840 Sense**.

The system is designed around **offline-first store-and-forward**:
- NRF records real IMU + mic-derived features on-device during a session.
- Phone connects over BLE, starts/stops a device session, syncs recorded session bytes, processes analytics on-phone, then (optionally) uploads to backend.
- Live BLE stream is a debug/bonus path; **offline capture + sync is the main flow**.

> Status: DRAFT / actively wired. Real sensor data path is implemented; some protocol/storage pieces are still draft (see Limitations).

## What Works Now (Code)

- **Firmware (NRF52840 Sense / PlatformIO)**
  - Real IMU sampling (LSM6DS3) + PDM mic RMS/peak features (no raw audio stored/streamed).
  - Deterministic on-device candidate event detection (IMU threshold + debounce/cooldown).
  - **IMU + Sound gating** (default ON): event is counted only when IMU impact and mic transient are both present.
  - BLE GATT demo service (Bluefruit) with live stream + transfer/control chars.
  - Store-and-forward session commands over BLE: `START_SESSION (0x10)` / `STOP_SESSION (0x11)`.
  - Session bytes exposed for BLE sync; commit ACK + delete-after-sync supported.
  - **Persistent on-device storage**: session image mirrored to onboard QSPI flash (P25Q16H, raw `nrfx_qspi`, 512 KB region) as frames append; recovered on boot after reset/power loss; erased only after phone commit+delete. See *Storage capacity* below.
- **Mobile app (Flutter, `mobile/`)**
  - One-button session flow: **Connect & Start Session** → play (can disconnect) → **End Session & Sync** / **Connect & Sync**.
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
2. Phone taps **Connect & Start Session**.
   - App syncs any pending on-device session first (if present).
   - App sends `START_SESSION` to NRF.
3. **NRF records locally** (IMU+mic features + candidate events into the session file, mirrored to QSPI flash as frames append — survives reset/power loss until synced+deleted).
4. Phone may disconnect / BLE can be off (out of range). NRF keeps running the session.
5. User returns and taps **Connect & Sync** / **End Session & Sync**.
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
2. Tap **Connect & Start Session**.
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
- Metrics/insights are computed from real recorded/synced data and labeled as draft/proxy where appropriate.
- No HR, no UWB, no stroke-class ML, no ball-outcome truth is fabricated.

## Limitations / Known Gaps

- **Physical validation still required** (real device + phone BLE range/power-cycle behavior).
- **Storage capacity (current demo)**: RAM session image is 128 KB (binding limit today) → roughly **1,400 candidate events** (76 B/event frame + gated checkpoints). At continuous candidate pace (~1 per 3 s incl. air swings) that is about **1 hour**; the QSPI mirror region is 512 KB (~5,600 events) and is not yet the binding limit because frames are built in the RAM image first. Streaming frames directly to a QSPI journal (RAM ring only) is the next step for multi-hour sessions.
- **When storage fills**: recording stops advancing (`overflowed`); everything up to the last checkpoint/trailer is preserved and still syncs. It is **not FIFO** — unsynced data is never overwritten. Space frees only after phone sync + delete-after-commit (or an explicit new START, which discards the previous unsynced session).
- BLE transfer/sync is **draft/minimal** (simple command/chunk format). May need hardware-specific tuning.
- Auto background sync on reconnect is not fully implemented (current flow is one-tap reconnect/sync).
- No on-device LLM is required for metrics correctness. A small on-device LLM (e.g. Cactus) may be used later only for coaching text summaries from computed metrics (must not invent data).

## Troubleshooting

- **`pio` command run from wrong folder** (`NotPlatformIOProjectError`)
  - Run PlatformIO commands from repo root: `/Users/vinayjagtap/Codes/paddle-device`
- **No sessions found after sync**
  - Ensure the latest firmware is flashed and you used **Connect & Start Session** (not just live connect).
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
