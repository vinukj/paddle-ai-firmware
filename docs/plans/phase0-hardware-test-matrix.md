# Phase 0 Hardware Test Matrix (IMU, PDM, QSPI, BLE, Power, Coexistence)

**Status:** DRAFT working matrix — update with measured evidence before promoting candidates to selected.  
**Scope:** Phase 0 hardware/toolchain spikes only. No production feature claims.  
**References:** [`firmware-phase0-1-plan.md`](./firmware-phase0-1-plan.md), [`../paddle.md`](../paddle.md) §3/§4/§5/§6/§10.B, [`../hardware/phase0-evidence-log-template.md`](../hardware/phase0-evidence-log-template.md), [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md).

## Rules

- Record real measurements; do not guess IDs, ODR, capacity, throughput, or current draw.
- Every `PASS` needs evidence: log/CSV/trace/photo/build output with commit, env, and setup.
- Status: `TBD` | `BLOCKED` | `IN-PROGRESS` | `PASS` | `FAIL`.
- Promote a library/stack/config from candidate to selected only after its gate row passes.

## IMU (LSM6DS3TR-C)

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| IMU-01 | Device identity / bus bring-up | I2C/SPI candidate, pinned env, probe FW | Read WHO_AM_I/device ID at boot; log bus address and init result. | Expected device ID read reliably across cold boot/reflash; init stable. | Serial log, boot STATUS line | TBD |
| IMU-02 | ODR/range configuration | Candidate ODR/range profiles (record exact values) | Configure accel/gyro ODR+FS; read back registers/config; sample fixed window. | Readback matches configured ODR/FS; units/scaling documented. | Register dump, config log | TBD |
| IMU-03 | Raw stream sanity | Stationary board, known mount | Capture accel/gyro/temp for >=60s; compute mean/noise; check gravity axis. | Stable samples, no stuck axes, gravity magnitude plausible, no unexpected drops. | CSV/log, summary stats | TBD |
| IMU-04 | Axis mapping | Physical +X/+Y/+Z racket orientations | Rotate/move along known axes; record mapping from sensor frame to racket frame. | Documented axis map and sign table; stored as config, not assumption. | Photo/video, mapping table | TBD |
| IMU-05 | Saturation / clipping | Representative swings/impacts, selected FS | Capture max abs/raw values; flag saturation at FS limits during impacts. | No silent clipping in representative swings, or clipping explicitly flagged and FS/risk recorded. | CSV, max/min report | TBD |
| IMU-06 | Bias / baseline | Stationary, post-warmup | Measure gyro bias and gravity baseline over still window; note temp. | Bias/baseline recorded for calibration; drift/noise acceptable for Phase 1 detector input. | CSV, calibration note | TBD |
| IMU-07 | Sample timing / loss | Target ODR, timestamped reads | Run timed capture; measure effective rate, jitter, missed samples/overruns. | Measured rate/jitter/loss documented; acceptable for selected ODR or gap flagged. | Timing log, counter stats | TBD |

## PDM / Audio

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| PDM-01 | Mic init/start/stop | Selected PDM path, feature-only FW | Init, start, capture windows, stop; repeat cycles. | Clean init/stop, no hang/leak; can be disabled cleanly. | Serial log | TBD |
| PDM-02 | Feature-only extraction | RMS/envelope/band/transient config | Generate quiet/tap/clap/impact-like audio; log only derived features. | Features produced at target cadence; no raw PCM persisted/uploaded in normal mode. | Feature log, storage audit | TBD |
| PDM-03 | Timing vs IMU transient | IMU+PDM active | Tap/impact test; compare audio transient time to IMU peak. | Audio-IMU offset characterized; jitter/latency documented. | Synchronized log/plot | TBD |
| PDM-04 | False positive/noise check | Quiet room, handling noise, noisy env | Run feature detector with no intended impacts and with impacts. | FP/FN behavior recorded; thresholds/config TBD before enabling in MVP. | Labeled capture notes | TBD |
| PDM-05 | CPU/RAM/load impact | PDM enabled with IMU active | Measure callback overruns, buffer drops, heap/RAM, CPU symptoms. | No unacceptable starvation of IMU/logging; otherwise mark mic deferred behind flag. | Counters, build/map, log | TBD |

## QSPI / Flash / Journal

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| QSPI-01 | Flash identification | Selected core/driver, probe FW | Read JEDEC/chip ID, capacity, geometry if exposed. | Actual device/capacity/geometry recorded on target board/core. | Serial log, chip ID | TBD |
| QSPI-02 | Usable bytes / overhead | Finalized layout candidate | Measure/derive bootloader/app/FS/metadata/reserve overhead. | `usable_session_bytes` computed with >=15-20% reserve; formula recorded. | Size report, calculation | TBD |
| QSPI-03 | Append + CRC readback | Fixed-size framed records | Write N records, read back, verify CRC and payload equality. | Bit-exact readback for committed records; no silent corruption. | Test log, CRC report | TBD |
| QSPI-04 | Power-loss during write | Append loop with controlled power pull/reset | Cut power during record append/checkpoint/trailer cases; reboot and scan. | Previously committed records recover; incomplete tail detected/truncated safely. | Recovery log, run matrix | TBD |
| QSPI-05 | Erase/write latency | Representative record/checkpoint sizes | Measure write/erase/blocking time under normal operation. | Latency/jitter recorded; impact acceptable for IMU/BLE concurrency or mitigation noted. | Timing log | TBD |
| QSPI-06 | Wear/retention constraints | Datasheet + observed behavior | Record erase/program limits, alignment rules, write pattern constraints. | Journal strategy compatible with constraints; no tight rewrite loops. | Notes, doc update | TBD |

## BLE

Detailed Android/iOS physical qualification: [`../hardware/ble-physical-qualification-checklist.md`](../hardware/ble-physical-qualification-checklist.md).

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| BLE-01 | Advertise/discover/connect | Candidate stack, Android+iOS phones | Advertise, scan, connect, disconnect, reconnect. | Stable connect/reconnect on target phones; stack/config recorded. | Phone screenshots/logs | TBD |
| BLE-02 | GATT basic service | Device info + dummy session/index + notify | Read characteristics and receive notify counter/packets. | Required basic GATT ops work without blocking main loop. | GATT log, serial log | TBD |
| BLE-03 | MTU / chunk behavior | Negotiated MTU, representative payloads | Exchange varying chunk sizes; record effective MTU and errors. | Effective MTU/chunk limits measured; bounds checks behave safely. | BLE trace/log | TBD |
| BLE-04 | Throughput / latency | Connection params recorded | Transfer dummy session payload; measure bytes/s, time, retries. | Baseline throughput/latency recorded for Phase 2 sync design. | Timing log, trace | TBD |
| BLE-05 | Connection params / stability | Phone OS variants, idle/active | Observe interval/latency/supervision behavior and disconnects over soak. | No unexplained disconnects in soak window; params/issues documented. | Soak log | TBD |

## Power

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| PWR-01 | Baseline current by mode | USB/battery as applicable, measurement tool | Measure idle, advertising, connected idle, active logging, IMU+PDM, sync. | Current draw recorded per mode; measurement setup documented. | Power trace, meter log | TBD |
| PWR-02 | Battery runtime estimate | Selected battery/capacity assumption | Derive runtime from measured modes and duty cycle assumptions. | Runtime estimate documented with assumptions; risks called out. | Calculation note | TBD |
| PWR-03 | Thermal/supply sanity | Active logging/sync soak | Observe board temp/supply behavior during sustained run. | No reset/brownout/thermal issue in tested window, or issue recorded. | Thermal notes, log | TBD |
| PWR-04 | Low-battery/stop behavior | Low-voltage or simulated threshold (if safe) | Verify logging stops safely; no corrupt committed records. | Safe-stop behavior documented; no unsynced data overwrite/corruption. | Log, recovery check | TBD |

## Coexistence / End-to-End Stress

| ID | Test | Setup / config | Procedure & measurement | Pass criteria | Evidence | Status |
|---|---|---|---|---|---|---|
| COEX-01 | IMU + flash append | Target IMU ODR, dummy journal writes | Run concurrent sampling and append; count drops/overruns/write errors. | No unacceptable sample loss or journal commit failure; limits recorded. | Counters, serial log | TBD |
| COEX-02 | IMU + PDM + flash | PDM enabled, feature-only path | Run combined load; monitor IMU gaps, PDM overruns, write latency. | All enabled streams within measured limits, or feature flagged/deferred. | Counters, timing log | TBD |
| COEX-03 | IMU + BLE active | Connected BLE + notify/transfer activity | Measure sample jitter/loss and BLE stability during sensor activity. | BLE does not starve IMU; disconnects/errors documented. | BLE + serial logs | TBD |
| COEX-04 | Full Phase 0 smoke | IMU + optional PDM + journal + BLE connected | Soak test representative session window; record resets, gaps, CRC errors, current. | End-to-end stable for tested window; all blockers/gates captured. | Soak report, artifacts | TBD |
| COEX-05 | Fault injection / recovery | Reset/power pull during COEX-04 | Force reset/power loss; reboot; verify recovery and committed data. | Recovery invariants hold under concurrent load. | Recovery log | TBD |

## Evidence package checklist

- [ ] Evidence log(s) created from [`phase0-evidence-log-template.md`](../hardware/phase0-evidence-log-template.md).
- [ ] Raw artifacts stored/linked (logs, CSV, traces, photos).
- [ ] `firmware/TOOLCHAIN.md` updated with pinned env and board decision.
- [ ] Spike docs updated: `imu-spike.md`, `pdm-spike.md`, `flash-spike.md`, and BLE/power/concurrency notes as applicable.
- [ ] Phase 0 exit decision recorded in [`firmware-phase0-1-plan.md`](./firmware-phase0-1-plan.md) or linked decision log.
