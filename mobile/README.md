# Paddle Mobile (Flutter MVP scaffold)

Initial Flutter scaffold for the Paddle racket-sensor app, grounded in:

- `../docs/paddle.md` — product/firmware/protocol source of truth (esp. §§6, 7, 8, 10C, 11)
- `../docs/plans/flutter-mvp-plan.md` — mobile MVP planning doc

## Status

Scaffold only. This is **not** a validated MVP implementation. BLE, local DB, ML runtime, charting, and state-management packages are **not** locked as final dependencies; selection requires physical-device spikes per the plan.

## Tooling

- Flutter: 3.47.7 (stable, at scaffold time)
- Dart: 3.13.5
- Platforms scaffolded: Android, iOS

Verify locally:

```sh
cd mobile
flutter doctor -v
flutter pub get
flutter analyze
flutter test
```

## Architecture boundaries (`lib/`)

| Directory | Responsibility | Must not own |
|---|---|---|
| `core/` | Shared types, constants, result/error primitives, clock/ids abstractions | Feature-specific UI or BLE parsing |
| `protocol/` | Versioned binary protocol decoding/validation stubs (v0 draft concepts), golden-vector test hooks | UI, DB writes, BLE transport |
| `domain/` | Entities, value objects, repository interfaces, use-case boundaries | Flutter widgets, SQLite/BLE plugin types, model-runtime details |
| `data/` | Local persistence adapters, file/blob storage, mappers, repository implementations | BLE GATT logic, presentation state |
| `sync/` | BLE discovery/transfer/sync state machine, chunk verification, commit/ACK orchestration | Stroke classification, charts, direct widget state |
| `analysis/` | Quality gates, feature-vector adapter, classifier interface, deterministic metrics, baselines, rule-based insights | Raw BLE I/O, GenAI metric invention |
| `presentation/` | Screens/widgets, view models/state, user-facing confidence/coverage/denominators | Protocol parsing, direct GATT calls, unbounded payloads in UI state |

Rule from plan: **protocol/schema are shared contracts**. Firmware and Flutter decode independently only against the same versioned spec and golden tests.

## Planned MVP screens (stubs only)

1. Onboarding / Device Setup
2. Session Status
3. Sync Center
4. Session Report
5. History / Trends
6. Correction Flow
7. Privacy / Data Controls

## Package selection criteria (do not lock before spikes)

| Area | Criteria | Candidate direction (evaluate, do not assume final) | Reject if |
|---|---|---|---|
| BLE | Maintained; physical Android+iOS GATT read/write/notify; MTU/chunk handling; reconnect/resume semantics; clear permission/background limits; mockable | Evaluate `flutter_blue_plus` vs `flutter_reactive_ble` in hardware spike | Unreliable iOS, poor reconnect semantics, UI-coupled architecture |
| Local DB | Relational/SQLite; transactions; migrations; typed queries; append-heavy event/analysis support; file refs for debug windows | Evaluate `drift` + `sqlite3` after migration/test spike | Weak transactions/migrations, poor batch import, obscures SQL behavior |
| Charts | Simple deterministic charts; time series/distributions; accessible labels; offline; small footprint | Evaluate lightweight chart package (e.g. `fl_chart`) after chart/perf spike | Complex hacks for basic charts, heavy runtime cost |
| ML runtime | On-device Android+iOS inference; versioned model loading; numeric parity tests; compatible with feature-vector classifier; small footprint | Start feature-based; evaluate `tflite_flutter` or ONNX runtime only after labeled pilot/model exists | No parity, unstable plugin, premature deep-model pressure |
| State management | Explicit sync state machines; testable async flows; separates UI from BLE/DB; team familiarity | Evaluate simple/testable option (Riverpod/Bloc/Cubit) after spike | Magic-heavy, hard to test, encourages large payloads in global UI state |

Cross-cutting: null-safety, active maintenance, compatible license, clear permission/background behavior, no cloud dependency, easy fake/mock in tests.

## Protocol decoding stub (v0 draft concepts)

`lib/protocol/` contains draft-aligned stubs based on `docs/paddle.md` §5/§6:

- 64-byte candidate event record concept (versioned, fixed endianness, explicit offsets, CRC-16).
- Session header/trailer concepts (schema/firmware/protocol versions, sensor config, units/scales, calibration ID, counts, digest, complete/incomplete).
- BLE sync states: disconnected → ... → synced/deleted with resume/verify/commit/ACK gates.
- Immutable source bytes / recomputable analysis separation.

**Not frozen.** Freeze only after first device-to-app prototype, schema review, and shared golden vectors passing in firmware and Dart.

## Data model (planned minimum)

Entities stubbed in `lib/domain/entities/` per plan §3: Player, RacketDeviceSetup, Session, RawSyncArtifact, CandidateEvent, EventAnalysis, UserFeedback, SessionMetric.

## Known blockers / TODOs

- [ ] **Hardware/protocol not frozen:** exact GATT UUIDs, MTU/chunk behavior, CRC params, schema v0 fields, and end-to-end golden vectors need device-to-app prototype.
- [ ] **BLE package not selected:** requires physical Android+iOS spike; do not assume plugin behavior.
- [ ] **No real persistence:** DB schema/migrations not implemented; choose SQLite stack after spike.
- [ ] **No ML model/runtime:** classification deferred until labeled pilot data exists; keep unknown/low-confidence path.
- [ ] **No permission/platform config audit:** Android/iOS BLE permission strings/background behavior must be reviewed for target OS versions.
- [ ] **No protocol golden vectors:** add shared `protocol/`/`testdata/` fixtures and cross-validate firmware+Dart.
- [ ] **No CI/toolchain pin for mobile releases:** record Flutter/Dart/package versions and add clean-machine checks.

## Development notes

- Do not store large binary sensor windows in UI state.
- Do not delete device data before verified durable local commit + phone ACK.
- Every displayed metric needs unit, denominator/sample count, evidence class, and confidence/coverage where relevant.
- Raw audio is not stored/transmitted in normal mode; debug capture is explicit opt-in and separately scoped.
