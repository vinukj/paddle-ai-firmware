# Racket-sports sensor and Flutter app: implementation requirements

**Status:** implementation plan and acceptance specification  
**Date:** 29 November 2026  
**Initial hardware:** Seeed Studio XIAO nRF52840 Sense, rigidly mounted at the racket butt/handle base  
**Initial transport:** BLE; device logs a session and syncs it to a Flutter phone app after play  
**Initial computation split:** device does acquisition, candidate-event detection, compact feature extraction and durable logging; phone does classification, analytics, visualizations and reports.

This document is the working source of truth for an end-to-end MVP. It combines the supplied technical notes with the product decisions in the conversation. Where exact board revision, framework, library, sampling-rate or phone-runtime compatibility has not been bench-tested, the plan deliberately requires a qualification step rather than assuming it.

## 1. Product goal and boundaries

Build a local-first training product that attaches a small sensor to a racket, records racket-motion events during play, and later turns them into understandable, confidence-labelled player insights in a Flutter app. The same data pipeline should be reusable for tennis, badminton, padel, pickleball and related racket sports, but the first classifier should target one sport and a small set of classes.

### MVP includes

- XIAO nRF52840 Sense firmware for IMU acquisition, optional local microphone features, candidate swing detection, compact event records, session metadata, storage integrity and BLE sync.
- A Flutter Android/iOS app for player/racket setup, session download, local persistence, event classification, session metrics, confidence and data-quality display, history and a shareable report.
- A feature-based phone model, introduced only after a labeled pilot dataset exists. The device stores candidate features, not a hard-coded claim that a specific stroke or contact occurred.
- Deterministic analytics and rules-based coaching first; optional GenAI later to explain already-computed findings.
- A development/debug capture route for gathering short raw IMU/audio windows. It is separate from normal-session storage and must be explicitly enabled.

### Explicitly out of scope for this sensor-only MVP

- Ball speed, spin, trajectory, landing position, shot placement, court heatmaps, winners, unforced errors, faults, point outcome and rally length inferred from the ball.
- Absolute court position, whole-body court coverage, footwork, reliable steps, heart rate, oxygen use, physiological fatigue, medical conclusions or precise calories.
- Camera, computer vision, court infrastructure, cloud requirement, live coaching that distracts the player, and population rankings.
- Claims of exact racket-face angle or impact/sweet-spot location.

These exclusions are intentional: a racket-handle IMU observes the racket, not the ball, court or whole body.

## 2. What the system can report

Use three evidence labels in all screens, exports and GenAI context:

1. **Measured / calculated:** directly represented in sensor records or computed by a defined formula (e.g., event count, duration, sensor peak, timing variability).
2. **Estimated / proxy:** useful derived signal with a stated limitation (e.g., relative event-local rotation, contact evidence score, workload proxy).
3. **Model prediction:** class/confidence from a versioned model (e.g., forehand probability); never silently turn this into ground truth.

Do not publish an accuracy percentage until the model has been evaluated on representative players held out from training. Report coverage, class-wise precision/recall, confusion matrix and calibration, not just one overall score.

### Candidate-event metrics and feasibility

| Metric, per candidate event | Device data/phone calculation | Type | MVP treatment and limitation |
|---|---|---|---|
| Event timestamp, duration, sequence | Monotonic device clock and detector boundaries | Deterministic | Store relative monotonic time; phone maps to wall-clock session time. Preserve gaps and clock-reset flags. |
| Candidate swing count | Event detector plus deduplication/debounce | Deterministic after detector | This is a count of candidates; phone may reject non-swings. Keep rejected/unknown events available for quality analysis. |
| Peak signed acceleration and angular velocity by axis | IMU window extrema, with units/range encoded in session header | Deterministic | Sensor-axis values, not racket-head speed. Detect clipping/saturation. |
| RMS acceleration and angular velocity by axis | Window statistics | Deterministic | Define whether gravity is retained/removed and version the calculation. |
| Jerk / angular jerk proxy | Finite differences after filtering | Deterministic calculation | Noise-sensitive; only use after filter/version are fixed and validate against sample loss. |
| Preparation, forward-motion and follow-through duration | Motion onset/peak/settling rules | Deterministic segmentation, thresholds require tuning | Report phase boundaries as algorithmic estimates, not anatomical phases. |
| Peak-to-peak/relative rotation over event | Integrate gyro; optionally six-axis fusion | Estimated | Short-window relative attitude only. No magnetometer means yaw/heading drifts; dynamic acceleration weakens gravity correction. |
| Smoothness / deceleration / timing repeatability | Derived from filtered signals and repeated events | Calculated proxy | Compare like-for-like events from the same player, sport, racket and mounting calibration. |
| Motion intensity / high-intensity count | Versioned formula using peaks, RMS and duration; player baseline optional | Calculated score | Label as racket-motion workload proxy, not exertion or physiological load. Establish formula and thresholds with pilot data. |
| Audio envelope, band energy, transient timing | Local PDM capture and on-device feature extraction | Deterministic features | Record features only in normal mode. Acoustic access and enclosure effects require physical testing. No raw speech/audio retained by default. |
| IMU impact transient / vibration ring-down features | High-rate event window features | Deterministic features | Detects a transient, not necessarily ball contact. Racket taps, floor/table contact and nearby impacts are negatives. |
| Likely contact / shadow swing | Feature model on phone, optionally aided by deterministic impact evidence | Model prediction | Show confidence and “uncertain”; do not state contact as certain without validation. Audio is supporting evidence, not sole detector. |
| Broad stroke family: forehand, backhand, serve/overhead, volley/block, other/unknown | Phone model over the event feature vector plus player setup | Model prediction | Begin with a small class set for one sport. Must include unknown and user correction. |
| Sport-specific labels: e.g., dink, bandeja, badminton net shot | Phone model, sport and player context | Model prediction | Add only after enough labeled examples per class and held-out-player evaluation. |
| Big vs small swing | Phone thresholds/model using duration, energy, rotation and player baseline | Model-assisted category | Name it “swing amplitude/intensity category,” not shot power or ball speed. Personalize thresholds. |
| Mounting stability / sensor quality | Stillness/noise checks, clipping and sample continuity | Calculated/model-assisted | Detect suspicious changes; cannot guarantee enclosure has not shifted. Ask for recalibration when evidence indicates it. |

### Session and player metrics supported by these events

| Metric | Source | Confidence/interpretation |
|---|---|---|
| Session elapsed time, candidate-event count, accepted-event count and analyzed-event coverage | Session metadata and phone classification | Deterministic; distinguish candidates from accepted strokes. |
| Stroke-family counts and distribution | Phone model, confidence threshold | Predicted; show unknown/low-confidence share. |
| Swing frequency and inter-event timing distribution | Event timestamps | Deterministic; does not establish rally or point boundaries. |
| Average/median/percentile event intensity and high-intensity event count | Versioned event formula | Racket workload proxy, not calories or whole-body workload. |
| Preparation/forward/follow-through timing and consistency | Event segmentation | Algorithmic estimates; compare same class and conditions. |
| Repetition consistency and personal-baseline change | Phone statistics across comparable events/sessions | Useful if minimum event count and sensor-quality gates are met. |
| Forehand/backhand balance, serve/overhead share | Classifier outputs | Model-derived, not tactical direction or success rate. |
| Contact-evidence distribution | IMU/audio event features and model | Estimated; must retain uncertain bucket. |
| Movement quality proxies: jerk, smoothness and follow-through timing | Derived features | Coaching prompts only after evidence and personal baseline; not clinical biomechanics. |
| Steps, court coverage, calories, energy expenditure | Not observable reliably from a butt-mounted racket sensor | Do not include as measured metrics. A separate phone/watch body-worn sensor would be needed for steps; calorie estimates would still be coarse. |

## 3. Hardware and physical design requirements

### Board identity and preflight

Use the exact **XIAO nRF52840 Sense** SKU, not the non-Sense variant. Confirm the board revision and sensor marking against the official Seeed documentation before locking the BOM. The Sense documentation identifies the six-axis LSM6DS3TR-C IMU and onboard PDM microphone; do not copy older notes that call the IMU a BMI270. Verify the actual board, accessible flash and selected library in a bench test. The board's nominal memory specifications are not a guarantee of application-usable logging space after bootloader, firmware, filesystem, indexes and reserved safety margin.

The onboard PDM device is a microphone input, not a speaker output. Audio feedback during play would need a separately selected buzzer/speaker and driver and is outside this MVP.

Official references to check when implementing:

- [Seeed XIAO nRF52840 / Sense wiki](https://wiki.seeedstudio.com/XIAO_BLE/)
- [Nordic nRF52840 product page](https://www.nordicsemi.com/Products/nRF52840)
- [ST LSM6DS3TR-C datasheet](https://www.st.com/resource/en/datasheet/lsm6ds3tr-c.pdf)
- [Flutter install and setup](https://docs.flutter.dev/get-started/install)
- [Flutter platform integration](https://docs.flutter.dev/platform-integration)

The exact Arduino core, FQBN, IMU library, PDM library, BLE library, filesystem, flash partition and Flutter BLE plugin are **unresolved until the hardware/toolchain spike passes**. Record exact versions/commits in the project lock notes and CI build environment. Do not copy a guessed board ID into scripts.

### Mounting and calibration

- Mount at the handle butt/base, securely and without rattle. Keep mass low and mounting orientation fixed. The sensor changes racket balance and can affect play; measure/record mass and do player comfort testing.
- Use a rigid, vibration-coupled mount for IMU features. Do not add soft foam between board and racket if vibration features are needed. Protect the PCB and battery from sweat, impact, and accidental button presses.
- Keep a deliberate acoustic path to the microphone if using it. An enclosed microphone port, wind, grip/hand occlusion and court noise can change audio features substantially. Compare IMU-only vs IMU+audio in testing.
- Define and record a coordinate convention relative to the racket (e.g., shaft direction, face-normal direction, butt direction) and mounting orientation/profile ID. Confirm with physical axis tests rather than relying on silkscreen assumptions.
- On each new mount, run stationary calibration to estimate gyro bias and gravity direction, then a short prompted set of slow and normal practice swings. Store calibration ID and sensor configuration with session.
- Detect sensor saturation. Select accelerometer/gyro full-scale and output data rate after testing real swings; if clipped, raise range or mark the event unusable. Higher range can reduce sensitivity to small actions, so compare both.

### Attitude filtering (Mahony/complementary)

An optional Mahony or complementary filter may fuse gyro and accelerometer for short event-local relative attitude. Use quaternion integration internally if practical. It is not a source of absolute court heading: this board configuration is six-axis (no magnetometer), so yaw drifts. Accelerometer gravity correction is unreliable while the racket is accelerating strongly. Store relative event-local rotation only with filter/version and validity flags; never label it absolute face angle or court direction. Compare filtered outputs to a known orientation fixture and reference measurements before exposing them to coaching.

### Hardware qualification spike (complete before feature work)

1. Record board SKU/revision, sensor IDs, Arduino core/package/version, FQBN, compiler, libraries and build flags.
2. Confirm stable IMU reads with data-ready/timestamps, chosen output rate, ranges, actual sample loss and axis orientation. Capture stillness and slow/fast swings.
3. Verify accelerometer and gyro do not saturate on representative tennis, badminton and compact strokes; log saturation flags.
4. Verify PDM initialization, sample timing and CPU/RAM load while IMU sampling and BLE are active. Test microphone feature extraction and recording privacy behavior.
5. Determine which flash device is present and its capacity, page/erase behavior, endurance guidance, filesystem/API and usable bytes after firmware. Write/read/CRC test and power-loss recovery test the exact storage path.
6. Run IMU + optional PDM + event detector + flash append + BLE advertising/connection concurrently. Measure battery current and runtime with the intended cell and enclosure.
7. Decide whether Arduino is adequate or the project needs a lower-level SDK. Freeze the choice and pin toolchain only after all tests pass.

## 4. End-to-end architecture

```text
Racket-mounted XIAO
  IMU/PDM acquisition → filters/quality checks → candidate segmentation
  → compact per-event features + session journal in flash
  → BLE GATT sync after play
                         ↓
Flutter phone app
  BLE transfer/CRC/commit → local database + event file
  → signal-feature analysis → phone model/classifier → deterministic analytics
  → personal baselines/rules → charts, session report, optional grounded GenAI
```

The device is a recorder and feature extractor, not the report engine. The mobile app is authoritative for classification and user-facing metrics. A session can be recorded without a phone connection. Cloud services are not required.

## 5. Firmware requirements

### Acquisition and event pipeline

1. Configure IMU and microphone modes from a versioned sensor profile. Store actual range, output rate, axis mapping, filter and firmware versions in the session header.
2. Use a monotonic microsecond or millisecond clock and sequence every sample/event. Keep acquisition non-blocking; BLE, PDM processing and flash writes must not stall sensor reads.
3. Maintain a short RAM pre-trigger ring buffer so event features include preparation and follow-through. Normal mode does not flush continuous raw streams to flash.
4. Detect **candidate motion events** with a tuned threshold/segmentation algorithm. Prefer recall at this stage; preserve false candidates as labeled candidates so the phone can classify/reject them.
5. For each candidate, extract versioned statistics and timing features. Compute local audio envelope/transient/band-energy features only when microphone mode is enabled. Keep raw audio in volatile memory only and discard promptly.
6. Emit data-quality flags for dropped samples, clipping, PDM unavailable/clipped, detector truncation, filter warmup, storage fault and uncertain calibration.
7. Append event + CRC to a journal. Periodically commit/checkpoint session metadata. Recover incomplete final records after power loss without corrupting earlier records.

Start qualification around a 200 Hz IMU target, then benchmark 100/200/400 Hz (or supported neighboring settings). The selected rate must be supported simultaneously with microphone, event processing, flash and BLE. Do not hardcode an assumed achievable rate until measured. Use higher-rate event capture only if device timing, power and storage are proven; it is not required for ordinary compact feature records.

### Normal mode vs debug mode

| Mode | Stored/transferred content | Purpose |
|---|---|---|
| Normal session | Session header/trailer, candidate event feature records, quality flags and sync journal | Compact durable logging; no continuous raw IMU/audio. |
| Debug capture (explicit opt-in) | Short synchronized raw IMU windows around selected events; audio should remain off or use narrowly scoped, consented clips | Model development and sensor diagnosis. Prefer direct BLE-to-phone capture or a separately qualified external logger because raw windows consume flash rapidly. Delete by user-controlled retention policy. |

The phone model must be trained to work with the feature representation synced in normal mode. If validation shows feature records are insufficient for classification, redesign the feature schema or require a specific development capture workflow; do not assume the phone can reconstruct discarded raw waveforms.

### Proposed versioned binary record

Use explicit byte serialization, fixed endianness and versioned units. Do not write native C/C++ structs directly because padding and ABI changes can silently break compatibility. The following 64-byte event record is a starting schema, not a frozen ABI; freeze it only after the first device-to-app prototype and schema review.

| Offset | Bytes | Field | Suggested encoding |
|---:|---:|---|---|
| 0 | 1 | schema version | `u8` |
| 1 | 1 | event flags | `u8` |
| 2 | 4 | event sequence | `u32` little-endian, unique within session |
| 6 | 4 | event start time | `u32` milliseconds since session start; wrap policy documented |
| 10 | 2 | total event duration | `u16` milliseconds |
| 12 | 2 | preparation duration | `u16` milliseconds; algorithm-defined |
| 14 | 2 | forward phase duration | `u16` milliseconds; algorithm-defined |
| 16 | 2 | follow-through duration | `u16` milliseconds; algorithm-defined |
| 18 | 6 | signed peak gyro x/y/z | 3 × `i16`, scale declared in session header |
| 24 | 6 | signed peak accel x/y/z | 3 × `i16`, scale declared in session header |
| 30 | 6 | gyro RMS x/y/z | 3 × `u16`, scale declared in session header |
| 36 | 6 | accel RMS x/y/z | 3 × `u16`, scale declared in session header |
| 42 | 2 | peak jerk proxy | `u16`, scale/filter declared |
| 44 | 6 | event-local relative attitude delta | 3 × `i16` roll/pitch/yaw delta; invalid flag if fusion unreliable; yaw is drift-prone |
| 50 | 2 | audio envelope peak | `u16`; reserved/zero with flag if unavailable |
| 52 | 2 | audio transient-band energy | `u16`; band and scale in schema docs |
| 54 | 2 | audio/IMU transient offset | `i16` ms relative to event start; sentinel if unavailable |
| 56 | 2 | post-transient ring-down feature | `u16`; optional audio/vibration proxy, exact algorithm versioned |
| 58 | 2 | pre-event noise/energy feature | `u16`; optional, exact algorithm versioned |
| 60 | 2 | quality flags | `u16` bitset (clipping, sample gap, audio unavailable, etc.) |
| 62 | 2 | record CRC-16 | `u16` over bytes 0–61; CRC parameters fixed in protocol spec |

The session header must include schema and firmware versions, sensor/profile configuration, units/scales, calibration ID, sport selected by user (if available), session start metadata, event count/record size and supported flags. A trailer/checkpoint includes final count, sequence range, session CRC/digest and complete/incomplete status. Use a short device/session UUID plus a monotonically increasing event sequence; do not depend on wall-clock time being set on the device.

Do not store a firmware-assigned forehand/backhand label as truth. The phone should be able to reclassify the same features under later model versions.

### Storage sizing and overflow behavior

At 64 bytes/event, event payload alone is:

| Candidate events per minute | Events in 3 hours | Event bytes (decimal) | Approx. MiB |
|---:|---:|---:|---:|
| 50 | 9,000 | 576,000 | 0.55 MiB |
| 100 | 18,000 | 1,152,000 | 1.10 MiB |
| 150 | 27,000 | 1,728,000 | 1.65 MiB |
| 200 | 36,000 | 2,304,000 | 2.20 MiB |

This excludes headers, indexes, filesystem overhead, wear-leveling reserve and safety margin. Measure real candidate rates in varied sessions. Determine `usable_session_bytes` on the actual board/software image and reserve at least 15–20% for filesystem behavior, session metadata and recovery; then calculate the maximum safe event count from measured usable bytes. Nominal external-flash capacity must not be treated as all available to sessions.

For comparison, uncompressed six-axis `int16` IMU samples at 100 Hz for three hours are about 12.96 MB (12 bytes × 100 × 10,800 seconds). Mono 16 kHz, 16-bit PCM audio for three hours is about 345.6 MB (excluding file metadata). Continuous raw logging is therefore not the normal storage format; the device stores compact computed event records. Raw windows are a limited, explicit development/debug path.

Required behavior when space is low/full: expose remaining capacity; stop accepting new event records safely; persist an overflow/truncated-session flag if possible; never silently overwrite unsynced sessions; never corrupt previously committed sessions. Device may ask the player to sync/delete only after the phone has verified and committed the data. Define a user-visible retention policy for already-synced sessions.

### Steps and calories decision

Do not report steps or calories as measured outputs from the racket-butt sensor. The device follows racket movement, not footfall or whole-body activity. Age, gender, height and weight do not make calories identifiable from this sensor. Provide session duration, candidate swings and a clearly named racket-motion workload proxy. If steps/calories become a product requirement, integrate an independently worn phone/watch sensor and label energy estimates as estimates with a validated method.

## 6. BLE protocol and loss-safe sync

Use a documented custom GATT service (or a chosen standard profile where it genuinely fits). Freeze UUIDs, characteristic properties, MTU/chunk behavior and errors in a protocol version document. BLE connection alone is not proof of a successful sync.

### Required GATT capabilities

- Device information: hardware/firmware/protocol/schema versions, battery and capabilities.
- Session index: session ID, start/end status, record count, byte length, completion/overflow flags and content digest.
- Transfer control: request session/range, chunk size, resume cursor, pause/cancel and phone-commit acknowledgement.
- Data characteristic(s): chunked immutable session bytes or explicit records, with session ID, chunk index/offset, payload length and per-chunk CRC.
- Status/errors: busy, unsupported version, out-of-range cursor, CRC failure, storage read failure, low battery and session incomplete.

### Sync state machine

`disconnected → connect → discover → negotiate protocol → list sessions → select/resume → transfer chunks → verify per-chunk and whole-session integrity → commit transaction to phone database/file → phone ACK commit → mark synced on device → optional user-authorized delete`.

Implement idempotent resume: if app closes or radio drops, request the first missing chunk/record. Phone deduplicates by `(device_id, session_id, event_sequence)`. App must not acknowledge or device must not delete until the phone has durably stored and verified all expected bytes and event counts. Keep source data on the device until explicit delete/retention action. Add retries with bounded backoff and progress state. Do not stream unbounded session data into UI state/memory; write chunks to a temporary local file/database transaction, then atomically finalize.

Test disconnect/reconnect at every transfer boundary, duplicate chunks, corrupted chunk, corrupted record, phone process death, device reset, full phone disk and schema mismatch. The UI must distinguish “transferred,” “verified,” “committed” and “deleted.”

## 7. Flutter app requirements

### Mobile responsibilities

- BLE scan/connect, permissions, firmware/protocol negotiation, session listing, resumable sync and integrity verification.
- Local-first profile, racket/calibration configuration, session/event database and optional raw debug-file store.
- On-phone event classification and contact-confidence model; keep model files/version/feature-schema version with each analysis result.
- Deterministic/statistical analytics, confidence thresholds, personal baselines, correction capture, charts, session summaries and PDF/share cards.
- Optional GenAI report narration over a strict structured metrics payload. GenAI is not allowed to compute raw metrics or invent missing data.

### Suggested domain entities

| Entity | Minimum fields |
|---|---|
| Player | ID, optional display name, dominant hand, sports, skill level/goal, unit preference; age/height/weight only if needed and consented. Gender is optional and not required for racket analytics. |
| Racket/device setup | Racket ID/sport/type (optional), device ID, mounting/calibration profile, axis map, calibration date and firmware. |
| Session | UUID, player/racket IDs, sport, monotonic start/end mapping, firmware/protocol/schema versions, sample configuration, event count, integrity status, quality summary, sync state. |
| Candidate event | Session ID, sequence/time, decoded feature values, quality flags, event detector version. Immutable device observation. |
| Event analysis | Candidate event key, model/version, predicted class probabilities, contact probability, accepted/rejected/unknown status, phone feature/analytics version. Recomputable, not overwrite of source event. |
| User feedback | Event key, original prediction, corrected label, optional reason/time. Store separately as training/quality feedback. |
| Session metric | Session ID, metric name/value/unit, evidence class (measured/proxy/model), formula/model version, sample count and confidence/coverage. |

Use a local relational database (SQLite/Drift or equivalent) for profiles, sessions, event features and analysis metadata. Store optional raw debug windows as files referenced from the database. Do not store large binary sensor windows as chart/UI state. Preserve original device event bytes or a verified digest for reproducible reprocessing.

### Screens for MVP

1. **Onboarding/device setup:** sport, handedness, mount orientation, calibration, connection and permission explanation.
2. **Session start/status:** recording state, battery, session elapsed time, candidate count if useful; screen is glanceable and not necessary during play.
3. **Sync center:** sessions on device, transfer progress, verification/commit status, resume/cancel and safe delete controls.
4. **Session report:** counts, accepted/unknown coverage, stroke-family mix, intensity and timing distributions, contact-evidence distribution, consistency vs personal baseline, data-quality caveats and a few evidence-backed insights.
5. **History/trends:** compare only like-for-like sport/stroke/device profile; require minimum sample count and show confidence.
6. **Correction flow:** allow quick correction of stroke class and “not a swing/contact uncertain.” Corrections are labels, not immediate ground truth for every similar event.
7. **Privacy/data controls:** export, delete local data, delete synced device data, microphone mode/consent and AI enable/disable.

### Platform setup and permissions

Build/test both Android and iOS from the same Flutter app, but qualify BLE separately on real devices. Review current OS/plugin permission requirements at implementation time; Android Bluetooth scan/connect behavior and iOS Bluetooth usage descriptions differ by OS version. Ask only for permissions required by the selected BLE workflow; explain them in user language. Do not assume background BLE transfer works identically on both platforms.

## 8. Phone-side signal analysis, ML and insights

### Analysis pipeline

1. Validate session schema, event CRCs, sequence continuity, units and sensor configuration.
2. Apply versioned quality gates: clipping, missing samples, invalid calibration, incomplete event, microphone availability and storage/transfer integrity.
3. Convert compact feature record to a normalized feature vector using a schema-versioned adapter. Keep transformations deterministic and tested.
4. Run candidate classifier: non-swing/background vs swing; then broad stroke family and likely-contact model. Preserve probabilities and unknown/low-confidence outputs.
5. Compute deterministic session metrics only from events meeting their stated quality/classification threshold. Keep denominators visible (e.g., 42 of 58 candidates classified with high confidence).
6. Compare with the player's baseline only within comparable sport, class, device mount and sensor configuration. Reprocess history when model/formula changes, preserving prior analysis versions.
7. Generate rule-based observations and drills from a curated, versioned rule set. Store evidence references for every insight.

### Training and validation requirements

- Collect synchronized IMU/PDM-derived event features and trustworthy labels from a range of players, rackets, mounting angles, handedness, skill levels, indoor/outdoor noise and sport contexts.
- Include hard negatives: shadow swings, warm-ups, taps, dropped/placed racket, walking with racket, other nearby players, ball bounce without racket contact, racket impacts on floor/table, pauses and recording artifacts.
- For development, obtain short labeled raw windows through a separate explicit debug capture process. Do not store continuous raw audio in normal sessions. Obtain consent for any audio/raw-data study and limit retention/access.
- Split train/validation/test by **player** (and ideally racket/session where needed), not random events from the same player. Prevent leakage of the same rally/session into both train and test.
- Report per-class precision, recall, F1, confusion matrix, calibration, unknown rate and performance by sport/player group. Set product acceptance thresholds after pilot data and use-case risk review; do not invent a promised accuracy now.
- Run field testing with repeated mounts, battery levels, BLE disconnects and realistic court noise. Evaluate false candidate count per hour and event-level missed-event rate.
- Keep manual correction available and version all labels/model artifacts. Do not automatically treat low-confidence pseudo-labels as training truth.

### Player, coach and self-insight outputs

**Player/self:** session volume, event mix, high-intensity action count, swing timing/smoothness proxies, repeatability, accepted/uncertain coverage, changes from personal baseline, progress trends and suggested focus. Use plain language and explain measurement confidence.

**Coach:** comparable stroke-family summaries, sample counts, timing/intensity distributions, consistency changes, selected event examples (feature-only or opt-in debug replay), explicit limitations and suggested drills. Allow coach and player to see the same evidence and correct labels.

**GenAI layer:** optional and later. Pass structured computed metrics and evidence snippets only (metric value, unit, denominator, confidence, comparison window, formula/model version, known limitation). Constrain output to observations/recommendations tied to supplied evidence. If data is insufficient, say so. Do not use GenAI to fabricate shot outcomes, diagnose injuries, assert professional technique, or transform a proxy into a measured fact. The deterministic report must work offline without any LLM.

## 9. Privacy, security and reliability

- Process PDM samples locally; normal mode stores/transmits derived audio features only, never raw audio. Microphone use must be visible and consented. A microphone feature can capture speech indirectly; minimize retention and provide disable control.
- Keep player/session data local by default. Use OS-protected storage for secrets if any are added later. BLE pairing/bonding and authenticated control commands should be evaluated; do not use unauthenticated destructive delete commands.
- Validate all BLE lengths, offsets, versions and record counts before allocation/write; reject malformed/oversized transfers and never trust phone-supplied arbitrary flash offsets.
- CRC is for accidental corruption, not authentication. Add a message authentication design only if the threat model requires it; document key provisioning and recovery before claiming security.
- Make export/delete behavior clear. Provide an explicit “delete device copy” after sync and a separate “delete phone copy” action.
- No cloud dependency in MVP; if cloud backup is later added, define consent, encryption, retention, account deletion and model-training opt-in separately.

## 10. Development setup, build and flash runbook

### A. Repository layout

Create and keep firmware and app in one repository or coordinated repositories with a shared protocol specification. Suggested minimal layout:

```text
project/
  firmware/                 # XIAO acquisition, feature extraction, storage, BLE
  mobile/                   # Flutter app
  protocol/                 # binary schema, BLE GATT and versioning
  ml/                       # feature definitions, training/evaluation, model artifacts
  testdata/                 # synthetic records and consented anonymized fixtures
  docs/                     # hardware notes, calibration, releases
```

The protocol document and golden test vectors are shared contract; never independently reimplement field offsets in firmware and Flutter without cross-validation.

### B. Firmware development machine and first flash

1. Install the official Arduino IDE or Arduino CLI and the Seeed-supported nRF52 board package per the [Seeed XIAO guide](https://wiki.seeedstudio.com/XIAO_BLE/). Install a supported USB data cable and identify the serial port.
2. Record versions: OS, Arduino IDE/CLI, board core, compiler, selected libraries and bootloader/board revision. Save them in `firmware/TOOLCHAIN.md` and CI configuration.
3. Discover the board identifier instead of guessing it. With Arduino CLI, use `arduino-cli core update-index`, `arduino-cli core search nrf52`, `arduino-cli board listall`, then inspect the matching board details. Install the selected package at an exact version and record the resulting FQBN. If the supported workflow is IDE-only, record the exact Boards Manager package/version and displayed board name.
4. Flash a minimal serial/LED sample using the officially documented board selection. Confirm USB enumeration, upload, reset and serial output. This is the board/bootloader baseline before sensor code.
5. Flash an IMU identity/read test; verify axes, units, rate, saturation and timestamps. Then a PDM feature-only test; then a concurrent IMU+PDM stress test. Retain logs/plots in the project test report.
6. Add flash journal and run power interruption/reboot recovery tests. Establish usable bytes and event-rate capacity from measurements.
7. Add BLE advertisement/GATT and test session list/read on both Android and iOS before implementing the full UI.
8. Freeze source and toolchain, then build/upload through the pinned procedure. Release notes must include firmware version, protocol/schema compatibility and rollback/recovery steps.

Arduino CLI command shapes (fill only with values discovered and pinned in step 3):

```sh
arduino-cli version
arduino-cli board list
arduino-cli board details -b <VERIFIED_FQBN>
arduino-cli compile -b <VERIFIED_FQBN> firmware/<SKETCH_DIRECTORY>
arduino-cli upload -b <VERIFIED_FQBN> -p <VERIFIED_PORT> firmware/<SKETCH_DIRECTORY>
```

Do not place angle-bracket placeholders in a production script. Once verified, commit a toolchain file or build script using the exact FQBN/core/library versions and add a clean-machine build check.

### C. Flutter development machine and first app build

1. Install Flutter using the official [Flutter installation guide](https://docs.flutter.dev/get-started/install). Install Android Studio/Android SDK for Android. For iOS builds, use macOS with Xcode and required signing setup.
2. Run `flutter doctor -v`; resolve the Android/iOS toolchain issues for the target platforms. Record Flutter/Dart versions and lock dependencies (`pubspec.lock`).
3. Create the app shell, selecting a stable organization identifier and the required platforms:

```sh
flutter create --org <YOUR_REVERSE_DOMAIN> --platforms=android,ios mobile
cd mobile
flutter doctor -v
flutter pub get
flutter analyze
flutter test
```

4. Select the BLE plugin only after checking current Android/iOS support, maintenance, permissions, MTU/write/notify behavior and background limitations. Pin it. Implement the protocol client behind a repository boundary so UI code does not talk directly to GATT characteristics.
5. Add local persistence and import a synthetic golden session before connecting real hardware. Test schema decoding, CRC failure, partial sync and reprocessing.
6. Connect the real board, sync one session, verify counts/digest and display a basic report. Then test long sessions and interrupted transfers.
7. Build/debug to a physical Android phone with `flutter run -d <DEVICE_ID>`. Build an Android release with `flutter build apk --release` (or app bundle for store delivery after signing is configured). On macOS, build iOS with `flutter build ios --release` after Xcode signing/provisioning is configured.
8. Verify Android and iOS Bluetooth permission prompts, denial/recovery, screen lock, app termination, reconnection, battery use and offline report generation on real devices. Emulator BLE results alone are not acceptance evidence.

Do not select a particular state-management, chart, database, BLE, ML or GenAI package solely because an attachment suggested it. Keep the architecture boundaries above and choose the smallest maintained package set that passes the platform spike. Store exact package/runtime versions in the app release record.

### D. Release and field-test checklist

- Reproducible firmware and app builds from pinned toolchains.
- Correct board/SKU and firmware/protocol/schema version shown in app.
- Session survives device reset/power interruption with explicit incomplete status.
- BLE sync resumes after disconnect and never deletes uncommitted source data.
- CRC/sequence/count validation catches corruption and duplicates.
- Three-hour soak test at measured high candidate rate with storage margin, sample-loss accounting and battery result.
- Field test includes multiple players, handedness, racket types, sports intended for release and varied court noise.
- No raw audio in ordinary sessions, ordinary BLE sync, app logs or crash reports. Any separately enabled debug capture must be consented, narrowly scoped, clearly surfaced and excluded from diagnostics/logging.
- All report metrics show units, definitions, denominators, evidence class and confidence/coverage where relevant.
- Model results evaluated on held-out players, with unknown/reject path and correction flow.
- User can inspect, export and delete session data; device and phone deletion are distinct.

## 11. Phased execution plan and exit criteria

| Phase | Deliverables | Exit criteria |
|---|---|---|
| 0. Define and bench-qualify hardware | Board/revision record, sensor identity, axis/range/rate tests, PDM test, flash and power budget, mounting prototype | IMU+PDM+BLE+flash operate concurrently at selected configuration; exact usable bytes and power measured; no guessed toolchain fields remain. |
| 1. Protocol and deterministic recorder | Versioned 64-byte candidate schema (or reviewed successor), session journal, CRC, overflow and recovery behavior | Golden event vectors decode identically in firmware tests and Dart tests; interrupted write preserves prior committed data; capacity test passes. |
| 2. BLE transfer and Flutter shell | Device info, session index, resumable chunks, phone transaction/commit/ACK, local storage | Repeated disconnect/corruption/duplicate tests pass on physical Android and iOS; source retained until verified commit. |
| 3. Sensor features and first report | Candidate segmentation, data-quality metrics, swing count/intensity/timing proxies and simple session report | Three-hour field recording stays within safe storage budget; quality flags and denominators visible; report recomputes from synced event data. |
| 4. Labeled pilot and phone model | One sport, broad classes, held-out-player dataset, model card and user correction | Agreed per-class quality/coverage thresholds met on untouched players or feature is labeled experimental/withheld. |
| 5. Trends and coach tools | Player baseline, comparable trends, rule-based insights, coach/share report | Insights cite source metrics/sample counts and abstain when data is insufficient. |
| 6. Optional GenAI | Structured-input explanation with constrained output and privacy controls | No invented metrics in adversarial tests; factual claims map to supplied evidence; deterministic report remains available without model. |
| 7. Expand sports and production hardware | Sport-specific data/model, enclosure/PCB, durability and support | Each sport separately validated; mount, battery, flash endurance, sweat/impact and BLE reliability pass defined product tests. |

## 12. Risks and decisions to keep visible

| Risk/decision | Why it matters | Required mitigation/decision |
|---|---|---|
| Butt-end vibration varies by racket, grip and mount | Contact features and classifiers can fail across hardware setups | Rigid repeatable enclosure, racket/device profile, per-mount checks, diverse validation. |
| No magnetometer | Yaw/heading drifts; no court-frame orientation | Use event-local relative rotation only; omit absolute direction claims. |
| Feature-only records may not retain enough stroke information | A later phone model cannot recover discarded waveform detail | Validate feature sufficiency early; use explicit debug capture for training; version schema before deployment. |
| False candidate events fill flash | A permissive detector improves recall but raises event rate | Measure event-rate distribution; expose capacity; fail safe without overwrite; tune only after field data. |
| Microphone privacy and noise | Captures ambient sound and may be unreliable | Feature-only local processing, disabled mode, consent, no normal raw audio retention, acoustic testing. |
| Steps/calories overclaim | Racket movement does not represent whole-body movement or energy expenditure | Exclude steps/calories; call session load a racket-motion proxy. |
| Model leakage | Random event split inflates apparent quality | Split by player/session; publish per-class/held-out metrics and unknown rate. |
| Platform BLE differences | iOS/Android permissions, reconnect and background rules vary | Physical-device platform spike; explicit foreground sync UX; test OS-version matrix. |
| Flash endurance/power loss | Logging can fail or wear storage | Append journal, CRC/checkpoint, recovery test, wear policy, no overwrite of unsynced data. |
| GenAI hallucination | Fluent explanations can exceed evidence | Generate from structured facts only, validate output schema, evidence-link claims, allow no-LLM operation. |

## 13. Definitions and source-of-truth rules

- **Candidate event:** device-segmented motion window. It is not necessarily a swing, stroke, or contact.
- **Accepted event:** phone-side result that meets a documented quality/confidence policy for a named analysis.
- **Contact evidence:** IMU/audio transient features or model probability; not proof of ball contact.
- **Racket-motion workload:** product-defined summary of racket events; not physiological workload or calories.
- **Personal baseline:** comparable prior data from the same player under the same sport/class and sufficiently similar sensor setup.
- **Unknown:** preserve when evidence is ambiguous; do not force a class to make dashboards look complete.

When software behavior, board revision or OS requirements change, update this document and the shared protocol/schema artifacts. Keep the binary format backwards-compatible where possible; otherwise use an explicit migration/decoder version and preserve original session bytes for reprocessing.

