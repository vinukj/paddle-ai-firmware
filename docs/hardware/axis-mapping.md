# Axis Mapping & Mount Calibration (Phase 0)

**Status:** procedure draft — requires physical bench validation on mounted board  
**Related:** `docs/paddle.md` §3 (mounting/calibration), §5 (session header axis map)

## Purpose

Establish a repeatable coordinate convention for the XIAO nRF52840 Sense when rigidly mounted at the racket butt/handle base. Record the mapping in session metadata/calibration profile.

## Coordinate convention (define before data collection)

Choose and document a racket frame:

- **Xr:** toward racket face normal / or lateral (pick one, document)
- **Yr:** toward top of racket head / along shaft
- **Zr:** toward butt / perpendicular as defined

> Do not assume silkscreen orientation. Confirm by physical test.

## Physical test procedure

1. **Static gravity test**
   - Place racket in a known orientation at rest.
   - Record accel vector (ax,ay,az) for ~10s.
   - Gravity should align with expected axis (~±1g on one axis, near 0 on others).
   - Repeat for each racket axis aligned with gravity.

2. **Slow rotation test**
   - Rotate slowly around each racket axis.
   - Observe gyro axis/sign response.
   - Confirm right-hand rule/sign convention.

3. **Tap/impact direction test (optional)**
   - Light tap along known axis; observe accel transient direction.

4. **Mount repeatability**
   - Remove/remount device; repeat static gravity test.
   - If vector changes beyond threshold, mark calibration invalid and require recalibration.

## Record format (session header / calibration profile)

Capture at minimum:
- `board_orientation_id` / `mounting_profile_id`
- axis map: sensor x/y/z -> racket frame axis + sign
- calibration timestamp, firmware version
- static gravity vector, gyro bias estimate
- calibration quality flags (stillness variance, mount confidence)

## Current probe evidence (2026-12-03, desk, unmounted)

From `src/main.cpp` IMU probe STATUS:
- `whoami=0x6A`
- resting accel approx `ax~-0.03g, ay~+0.01g, az~+1.06g` (board flat on desk; Z sensor axis roughly aligned with gravity)
- gyro bias approx `gx~+2.0 dps, gy~-2.9 dps, gz~+0.7 dps` (uncalibrated, room temp)
- observed sampling window ~20Hz in current serial-print probe (not acquisition ODR benchmark)

**Not yet a racket-frame mapping.** Perform physical mount tests before using for event features.