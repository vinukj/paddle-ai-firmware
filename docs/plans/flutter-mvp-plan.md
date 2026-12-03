# Flutter Mobile App MVP Planning Doc (Paddle)

Grounded in `docs/paddle.md` (esp. §§6, 7, 8, 10C, 11). Pragmatic, local-first, Android+iOS physical-device BLE.

## 1. App Architecture Boundaries

| Boundary | Owns | Must not own |
|---|---|---|
| **Firmware/device** (§5,6) | IMU/PDM acquisition, candidate detection, compact feature extraction, session journal, CRC, BLE GATT source of truth for unsynced bytes | Stroke truth labels, analytics, GenAI, UI decisions |
| **Mobile sync/ingest** (§6,7) | BLE scan/connect, protocol negotiation, resumable chunk transfer, per-chunk + whole-session verification, durable commit, ACK/delete state | Parsing directly in UI widgets; deleting device data before verified commit |
| **Mobile domain/data** (§7) | Local DB, immutable device observations, recomputable analysis results, user corrections, exports/deletes | Overwriting raw/decoded source event records with model output |
| **Mobile analysis/ML** (§8) | Schema validation, quality gates, feature-vector adapter, on-device classifier, deterministic metrics, baselines, rule-based insights | Inventing missing data; reporting steps/calories/ball outcomes; hidden GenAI metric computation |
| **Presentation** (§7) | Glanceable setup/sync/report screens, confidence/coverage/denominators, correction flow, privacy controls | Raw BLE/protocol logic; unbounded sensor data in UI state |

**Rule:** protocol/schema are shared contracts (`protocol/` golden vectors). Firmware and Flutter decode independently only against the same versioned spec and tests.

## 2. Package Selection Criteria (choose after spike)

Do not lock packages from docs/assumptions (§10C). Pin exact versions in `pubspec.lock`; validate on physical Android+iOS.

| Area | Selection criteria | MVP default direction | Defer/reject if |
|---|---|---|---|
| **BLE** | Maintained; Android+iOS physical-device support; GATT discover/read/write/notify; MTU/chunk handling; connection state; permission model clarity; background limits documented; supports resumable protocol logic above it | Evaluate `flutter_blue_plus` and `flutter_reactive_ble` in a hardware spike; pick the one with cleaner GATT control/error handling for custom protocol | No reliable iOS behavior, poor reconnect semantics, or forces UI-coupled stream architecture |
| **Local DB** | SQLite/relational; transactions; migrations; typed queries; good for append-heavy event/analysis tables; file/blob refs for debug windows | `drift` + `sqlite3`/`flutter_sqlite3` (or equivalent SQLite stack) after migration/test spike | ORM obscures transactions, weak migration story, or poor large-batch import performance |
| **Charts** | Simple deterministic charts; handles time series/distributions; accessible labels; no heavy runtime dependency; works offline | Lightweight chart package (e.g., `fl_chart`) only after verifying needed chart types and performance | Requires complex canvas hacks for basic bars/lines/histograms or inflates app size/complexity |
| **ML runtime** | On-device inference; Android+iOS support; model format compatible with feature-vector classifier; versioned model loading; numeric parity tests; small footprint | Start with feature-based model; evaluate `tflite_flutter` or ONNX runtime only if model format/perf requires it. Do not add runtime before labeled pilot/model exists | No iOS/Android parity, unstable plugin, or pushes team toward premature deep model |
| **State management** | Explicit state machines for sync; testable; minimal boilerplate; separates UI from async BLE/DB work; team familiarity | Use a simple, testable approach (e.g., Riverpod or Bloc/Cubit) chosen by team spike; sync state should be an explicit persisted domain state, not ad-hoc widget state | Heavy magic, hard-to-test async flows, or encourages storing large payloads in global UI state |

**Cross-cutting criteria:** null-safety, active maintenance, license compatible, clear permission/background behavior, no cloud dependency, easy mock/fake in tests.

## 3. Data Model / Entities

Use local relational DB for metadata/features/analysis; files only for optional debug windows (§7). Keep device observations immutable; analysis recomputable.

| Entity | Key fields (minimum) | Notes |
|---|---|---|
| **Player** | `id`, `display_name?`, `dominant_hand`, `sports[]`, `skill_level_or_goal?`, `unit_pref`; optional consented `age/height/weight` | Gender optional; not required for racket analytics |
| **RacketDeviceSetup** | `id`, `player_id`, `racket_id?`, `sport?`, `racket_type?`, `device_id`, `mounting_profile`, `calibration_profile_id`, `axis_map`, `calibration_at`, `firmware_version` | Comparable trends require same/similar setup |
| **Session** | `session_uuid`, `device_id`, `player_id`, `setup_id`, `sport`, `start_mono_ms`, `end_mono_ms?`, `wall_clock_anchor?`, `fw/protocol/schema versions`, `sensor_config_json`, `event_count`, `expected_bytes`, `digest`, `integrity_status`, `overflow_incomplete_flags`, `sync_state`, `quality_summary_json` | Distinguish transferred/verified/committed/deleted (§6) |
| **RawSyncArtifact** | `session_uuid`, `path_or_blob_ref`, `byte_length`, `chunk_bitmap`, `content_digest`, `verified_at?`, `committed_at?` | Temp/final immutable bytes or verified digest for reprocessing |
| **CandidateEvent** | `device_id`, `session_uuid`, `event_seq`, `start_ms`, `duration_ms`, `prep/fwd/follow_ms`, `peak_gyro_xyz`, `peak_accel_xyz`, `rms_gyro_xyz`, `rms_accel_xyz`, `jerk`, `attitude_delta_xyz`, `audio_peak`, `audio_band`, `audio_offset`, `ringdown`, `pre_noise`, `quality_flags`, `crc_ok`, `schema_version` | Immutable decoded device observation; no firmware truth label |
| **EventAnalysis** | `candidate_event_key`, `analysis_version`, `model_version`, `feature_schema_version`, `class_probs_json`, `predicted_class`, `contact_prob`, `accept_status` (`accepted/rejected/unknown/low_confidence`), `quality_gate_reason?` | Recomputable; never overwrites CandidateEvent |
| **UserFeedback** | `candidate_event_key`, `original_prediction`, `corrected_label`, `reason?`, `created_at` | Training/quality feedback, separate from truth |
| **SessionMetric** | `session_uuid`, `metric_name`, `value`, `unit`, `evidence_class` (`measured/proxy/model`), `formula_or_model_version`, `sample_count`, `denominator`, `confidence_or_coverage`, `comparison_window?` | Every displayed metric must be traceable |

## 4. Screens (MVP)

| Screen | Primary job | Key UI/data requirements |
|---|---|---|
| **Onboarding / Device Setup** | Sport, handedness, mount/calibration profile, BLE permission explanation, device pairing | Explain required permissions in plain language; store setup/profile; no unnecessary permissions (§7,9) |
| **Session Status** | Glanceable recording/sync readiness: connection, battery, elapsed/candidate count if available | Not required during play; large readable status; no distracting live coaching |
| **Sync Center** | List device sessions, transfer progress, resume/cancel, verify/commit state, safe delete | States: transferred/verified/committed/deleted; show errors/retry; delete only after commit/ACK (§6) |
| **Session Report** | Post-session insights | Counts (candidate/accepted/unknown), coverage denominators, stroke-family mix, intensity/timing distributions, contact-evidence distribution, consistency vs baseline, data-quality caveats, evidence-backed insights (§7,8) |
| **History / Trends** | Compare sessions over time | Like-for-like sport/class/setup only; minimum sample count; show confidence; recompute on model/formula version change |
| **Correction Flow** | Quick user correction | Correct stroke class or mark “not a swing/contact uncertain”; store as feedback, not automatic ground truth (§7,8) |
| **Privacy / Data Controls** | User control | Export, delete local data, delete synced device data separately, microphone/debug mode consent, AI opt-in/off later (§9) |

## 5. BLE Sync State Machine

Implement as explicit persisted domain state per device/session transfer; UI observes state, does not drive GATT ad hoc (§6).

```text
disconnected
  -> connecting
  -> discovering
  -> negotiating          # protocol/schema/MTU/capabilities check
  -> indexing             # read session index
  -> ready                # session selected or idle
  -> transferring         # request range/chunk; write to temp file/txn
  -> verifying_chunk      # per-chunk CRC/length/offset
  -> verifying_session    # full digest, count, sequence continuity
  -> committing_local     # durable DB/file transaction
  -> awaiting_device_ack  # phone ACK commit sent
  -> synced               # device marked synced; eligible for user-authorized delete
  -> deleting_device_copy # explicit user action only
  -> deleted | synced

Any active state -> paused_recoverable on disconnect/timeout/app background limit
paused_recoverable -> connecting (resume from first missing chunk/record)

Any active state -> failed_terminal on unrecoverable error (schema mismatch, integrity fail, storage full, invalid offsets)
failed_terminal -> ready (after user action / cleanup)
```

**Required behaviors:**
- **Idempotent resume:** request first missing chunk/record; dedupe by `(device_id, session_id, event_sequence)`.
- **No early delete:** device copy removed only after verified + durably committed + phone ACK.
- **Bounded retries/backoff:** transient BLE failures retry; corruption/schema mismatch surfaces actionable error.
- **Memory discipline:** stream chunks to temp file/DB transaction; atomically finalize; never unbounded UI-state payloads.
- **UI labels:** show `transferred`, `verified`, `committed`, `deleted` distinctly.

## 6. Protocol Decoding / Testing Strategy

Treat protocol as versioned contract (§5,6,10A,11). Freeze only after first device-to-app prototype + schema review.

### Decoding strategy
- **Versioned decoder registry:** `schema_version`/`protocol_version` -> decoder. Reject unsupported versions with clear error; preserve raw bytes for future migration.
- **Explicit byte parsing:** fixed endianness, no native struct casts. Parse by offset/length from spec table (§5). Validate lengths before allocation.
- **Integrity checks:** CRC-16 per record/chunk as specified; whole-session digest/count/sequence range from trailer/index. CRC = corruption detection, not auth.
- **Quality-aware decode:** preserve flags/sentinels (audio unavailable, clipping, invalid fusion, etc.); do not coerce invalid fields into normal numbers.
- **Immutable source:** store verified raw session bytes or digest + decoded CandidateEvents; EventAnalysis is separate.
- **Compatibility:** backward-compatible readers where possible; explicit migration for breaking changes; original bytes retained.

### Testing strategy
- **Golden vectors:** shared fixture set in `protocol/`/`testdata/` for valid record, all flags set, CRC failure, truncation, unknown version, endian/offset edge cases. Same vectors must pass firmware and Dart tests.
- **Property/boundary tests:** fuzz/randomized malformed lengths, offsets, counts, sequence wraps, oversized payloads; decoder must fail safely.
- **Sync integration tests (physical devices):** disconnect/reconnect at every boundary, duplicate chunk, corrupted chunk/record, app killed mid-transfer, device reset, full phone disk, schema mismatch (§6).
- **DB transaction tests:** commit atomicity; no partial session marked committed; resume dedupe correctness.
- **Reprocessing tests:** same raw session yields identical metrics given same model/formula version; new model version creates new EventAnalysis rows.

## 7. Initial Milestone Plan

| Milestone | Scope | Deliverables | Exit criteria | Owner signal |
|---|---|---|---|---|
| **M0 - Mobile spike** (1-2 wks) | Flutter toolchain, physical-device BLE feasibility (§10C) | `flutter doctor` clean Android+iOS; BLE plugin spike on real phones; minimal GATT connect/read/notify prototype; package decision record | Can connect to board, discover service, read/write/notify reliably on physical Android+iOS; selected packages pinned with rationale |
| **M1 - Protocol & local ingest** | Shared contract, decoder, local DB | Protocol spec + golden vectors; Dart decoder/validator; Drift schema/migrations; synthetic session import | Golden vectors pass; malformed input rejected safely; synthetic session renders in DB/report skeleton |
| **M2 - BLE sync MVP** | Real device session transfer (§6) | Session index UI, resumable chunk transfer, temp-file commit, ACK/delete flow, sync state machine | Disconnect/duplicate/corruption/app-kill tests pass on physical Android+iOS; no delete before verified commit; states visible in UI |
| **M3 - Session report MVP** | Deterministic analytics, no ML claims (§7,8) | Setup/onboarding, session report, history basics, quality/coverage denominators, export/delete local data | Report recomputes from synced events; metrics labeled measured/proxy/model; like-for-like comparisons enforced; offline works |
| **M4 - Classification pilot hook** | Model-ready pipeline, not premature accuracy claims | Feature-vector adapter, EventAnalysis schema, correction flow, model versioning slot; optional debug capture path behind explicit consent | Can load/evaluate a small feature model on-device or stub behind interface; corrections stored separately; no hard-coded stroke truth |

**MVP cut line:** M0-M3 required for usable sensor-to-report loop. M4 starts only after labeled pilot data and feature sufficiency validation (§8,11). GenAI excluded from MVP.
