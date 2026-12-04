# Phase 0 Hardware Evidence Log Template

**Status:** TEMPLATE — copy/fill per spike run; do not guess values.  
**Scope:** Phase 0 spikes (IMU, PDM, QSPI, BLE, power, coexistence).  
**References:** [`docs/plans/firmware-phase0-1-plan.md`](../plans/firmware-phase0-1-plan.md), [`docs/paddle.md`](../paddle.md) §3/§10.B.

## How to use

- Create one log per run or copy this section into the relevant spike doc under `docs/hardware/`.
- Record measured values only. Mark unknowns as `TBD` and blocked items with reason.
- Attach raw artifacts (serial logs, CSV, screenshots, photos, power traces, build logs) and link them.

## Run metadata

| Field | Value |
|---|---|
| Log ID | `P0-<area>-<yyyy-mm-dd>-<nn>` |
| Date / operator |  |
| Spike area | IMU / PDM / QSPI / BLE / Power / Coexistence |
| Objective |  |
| Related matrix IDs |  |
| Board SKU / revision |  |
| Board ID / port / serial |  |
| Battery / USB power |  |
| Firmware commit | `git rev-parse --short HEAD` |
| PlatformIO env / command |  |
| Platform package ref / core |  |
| Lib deps / versions |  |
| Build artifact / flash log |  |
| Toolchain notes | Link `firmware/TOOLCHAIN.md` entry if updated |

## Setup

| Item | Details |
|---|---|
| Physical setup | Mount, orientation, antenna position, cable/power, distance to phone, etc. |
| Sensor/config under test | ODR, range, buffer size, sample rate, MTU, TX power, clock, etc. |
| Baseline/firmware flags | Debug flags, feature flags, logging mode, raw capture disabled/enabled |
| Preconditions | Battery level, storage erased/formatted?, bonded?, quiet room?, known load |
| Measurement tools | DMM/scope/power profiler, phone model/OS, logic analyzer, scripts |

## Procedure

1. 
2. 
3. 

## Measurements

| Metric | Target / gate | Measured | Pass/Fail | Evidence |
|---|---|---:|---|---|
|  |  |  |  |  |

## Observations / anomalies

- 

## Pass-fail summary

| Gate | Result | Notes / follow-up |
|---|---|---|
|  | PASS / FAIL / BLOCKED / TBD |  |

## Artifacts

| Artifact | Path / link | Notes |
|---|---|---|
| Serial log |  |  |
| CSV / trace |  |  |
| Photo / video |  |  |
| Build / flash log |  |  |

## Follow-up

- [ ] Update relevant spike doc (`docs/hardware/imu-spike.md`, `pdm-spike.md`, `flash-spike.md`, `ble-spike.md`, or new doc).
- [ ] Update `firmware/TOOLCHAIN.md` if environment changed.
- [ ] Promote candidate choices to selected only with evidence.
- [ ] File issues/TODOs for blockers or regressions.
