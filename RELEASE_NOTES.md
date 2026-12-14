# Paddle Release Notes — Firmware `659c663` + App (Dec 14, 2026)

Tag: `v0.2.0-hw-validated` · Branch: `main` @ `d405690`

## What’s in this release
First fully validated end-to-end build: **record offline on the paddle → survive power loss → BLE sync → report on phone**, with honest IMU+sound hit counting.

**Artifacts**
- Firmware: `.pio/build/seeed_xiao_nrf52840_sense_ble_gatt_demo/firmware.zip` (DFU) / `firmware.hex` — commit `659c663`
- App: `mobile/build/app/outputs/flutter-apk/app-debug.apk`
- Source: `main` @ `d405690` (includes this release’s README)

## Highlights
- **Offline-first flow (main path):** Connect & Sync / Start Session → play with phone BLE off or out of range → End Session & Sync. Phone syncs any pending session before starting a new one.
- **Persistent QSPI storage:** session frames stream to onboard flash (1536 KB region, ~15,000–20,000 events ≈ **8+ hours** of rally play). Data survives reset, battery loss, and even firmware reflash. Erased **only** after phone commit + delete request.
- **Overflow behavior:** recording stops-preserving (never FIFO-overwrites unsynced data). App warns at ≥80% storage: *“Paddle storage N% full — connect & sync soon so data is not lost when it fills.”*
- **Honest hit counting:** hits require IMU impact + mic transient (peak ≥2500). Air swings are recorded as candidates but not counted. Live and synced metrics now use the same device features/formulas, so they converge at sync.
- **Last Session card** now shows real **Started** date/time (phone clock stored in device header at START) and **Duration** (first→last confirmed hit).
- **Crash fixes:** 12 KB stack allocation in swing detection (was overflowing the 4 KB loop stack and locking the device), gyro int32 widening (was saturating at 32 dps), word-aligned QSPI transfers (tail-byte corruption), BLE chunk serving with live-flood pause during transfers.
- **Reconnect robustness:** stale-state cleanup after BLE toggle, 3× connect retry, GATT 133 read retries.

## Metrics (deterministic, from real data)
Hits, Swing rate, Intensity, Performance score, plus duration/avg-interval/consistency in the report. Formulas are documented in `README.md` → *Detection & Metrics*. No ML/stroke/HR/UWB claims; unavailable signals stay unavailable.

## Data for ML
Every sync retained on-phone: raw session bytes (`<uuid>.bin` + metadata) and decoded candidate events.

## Known limitations
- v0 record format clamps gyro peaks (int16) — gyro intensity saturates on hard swings; accel still discriminates.
- Detector thresholds/cooldown are demo-tuned; pre/post window extension not yet applied.
- BLE transfer is a minimal draft protocol; no auto background sync (one-tap reconnect/sync).
- Session duration auto-stop is phone-side (120 min default, Profile-configurable).

## Install / upgrade
```bash
# Firmware (from repo root)
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload

# App
cd mobile && flutter run -d <device-id>
```
**Important:** stop any serial monitor / `pio device monitor` before uploading — a held-open serial port blocks DFU (“No data received”) while PlatformIO still prints SUCCESS. Verify the log shows `Activating new firmware / Device programmed`. Unsynced sessions in QSPI flash survive the upgrade.

## Fresh Windows machine setup
1. Install **Python 3.11/3.12** (python.org, “Add to PATH”) and **Git**.
2. Install **VS Code + PlatformIO IDE extension**, or standalone: `pip install platformio`.
3. Clone: `git clone https://github.com/vinukj/paddle-ai-firmware.git`
4. Firmware build/flash (first run downloads the Seeed platform + libraries — needs internet):
   ```powershell
   cd paddle-ai-firmware
   pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload
   ```
   The XIAO uses native USB CDC — Windows 10/11 needs no extra USB driver.
   If DFU fails with “No data received”: close all serial monitors, replug USB, or double-tap
   the reset button (XIAO-SENSE drive appears = bootloader) and retry.
   UF2 alternative: convert `firmware.hex` with the framework’s `tools/uf2conv/uf2conv.py`
   and copy the `.uf2` onto the `XIAO-SENSE` drive.
5. Verify boot log: `pio device monitor -b 115200` → expect `BOOT:… PERSIST_OK … ADV_STARTED name=PaddleLive`.
6. App: install **Flutter stable SDK** (add `bin` to PATH), **Android SDK** (via Android Studio),
   run `flutter doctor` and accept licenses (`flutter doctor --android-licenses`).
7. Enable USB debugging on a real Android phone (BLE needs real hardware), connect via USB, then:
   ```powershell
   cd mobile
   flutter pub get
   flutter run -d <device-id>   # list with: flutter devices
   ```
