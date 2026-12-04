# PDM Feature-Only Spike (Phase 0)

**Status:** draft plan — not hardware-validated  
**Related:** `docs/paddle.md` §3, §4, §10.A; `docs/plans/firmware-phase0-1-plan.md`

## Goal

Validate that the onboard PDM microphone can produce **low-rate feature-only** cues (RMS/envelope/transient band energy/ringdown) suitable for impact confirmation, **without** raw audio storage/streaming by default.

## Constraints (non-negotiable)

- No raw audio stored or uploaded by default.
- Only derived numeric features in event records.
- Feature extraction must not starve IMU sampling/journal commits.
- Privacy-safe defaults; explicit debug-only gating for any raw capture.

## What to measure on hardware

- [ ] PDM library/API choice on Seeed nRF52 core (PDM.h / nRF PDM driver compatibility).
- [ ] Sample rate/buffer size for stable feature extraction.
- [ ] CPU/RAM cost of RMS + envelope + simple band-energy/transient detector.
- [ ] Impact detection false positives/negatives in quiet/noisy environments.
- [ ] Coexistence with 400-1000Hz IMU sampling and flash writes.
- [ ] Power impact of microphone enabled continuously vs event-gated.

## Proposed feature-only outputs (draft, TBD)

- `audio_envelope_peak_raw` (u16)
- `audio_transient_band_energy_raw` (u16)
- `audio_imu_transient_offset_ms` (i16)
- `post_transient_ringdown_raw` (u16)
- `pre_event_noise_energy_raw` (u16)

All scaling/normalization TBD; record as raw/normalized placeholders until validated.

## Minimal probe sketch plan

1. Init PDM, capture short buffers.
2. Compute RMS/envelope per window (e.g. 10-20ms).
3. Print feature line over serial at low rate.
4. Add synthetic tap/clap test and log detection timing relative to IMU transient.
5. Verify no raw buffer persistence.

## Exit criteria

- Feature-only path runs without destabilizing IMU sampling.
- No raw audio persisted by default.
- Timing offset between audio transient and IMU peak characterized on bench.

## Draft spike firmware (repo)

- Source: `src/pdm_spike.cpp` (DRAFT/TBD, feature-only RMS/peak window output; no raw audio print/storage).
- PlatformIO env: `seeed_xiao_nrf52840_sense_pdm_spike` (default env remains IMU probe).
- Build: `export PATH="$HOME/.platformio/penv/bin:$PATH" && pio run -e seeed_xiao_nrf52840_sense_pdm_spike`
- Flash: `pio run -e seeed_xiao_nrf52840_sense_pdm_spike -t upload`
- Monitor: `pio device monitor -b 115200`
- Expected serial fields: `PDM,ms,samples=...,callbacks=...,overruns=...,rms=...,peak=...` (no raw samples).

## Hardware evidence (DRAFT, 2026-12-04)

- Board: XIAO nRF52840 Sense (`seeed_xiao_nrf52840_sense_pdm_spike`) flashed over `/dev/cu.usbmodem2101`.
- Serial capture (6s, 115200): feature-only output observed, no raw samples printed.
  - Example lines: `PDM,7003,samples=7936,callbacks=31,overruns=0,rms=37.69,peak=75` ... `PDM,13003,samples=7936,callbacks=31,overruns=0,rms=63.07,peak=123`
  - Observed window: ~500ms reporting, ~7936-8192 samples/window at 16kHz config, 0 overruns in captured window.
- Result: **PASS (basic PDM feature-only probe)**. RMS/peak features produced; no raw audio stored/printed.
- Not validated: calibration/noise floor, gain tuning, impact-vs-noise discrimination, coexistence with IMU sampling/journal/BLE, power impact, event-gated mic.
- After capture, default IMU probe was reflashed to restore known state.
