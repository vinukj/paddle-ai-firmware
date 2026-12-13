# Paddle Protocol v0 (Draft)

Shared contract for firmware, mobile, and tooling. This directory is the **source of truth** for binary/session sync formats; firmware and Flutter must not independently reimplement field offsets without cross-validation against golden vectors.

**Status:** Draft until reviewed. Derived from `docs/paddle.md` §5, §6, §10A, §11 and `docs/plans/firmware-phase0-1-plan.md` Phase 1.

## Real data path vs mock/demo scaffolding (must read)

- **Real device data path (real ingestion/analytics source):** device-persisted `session_file_v0` bytes (`session_header_v0` + `candidate_event_v0` records + checkpoint + `session_trailer_v0`) with explicit LE encoding and CRC/digest verification. Only real device-captured records may flow through this path.
- **Mock/demo transport scaffolding:** debug/demo paths (e.g. mobile `FakeBleGattClient` using draft session-file golden bytes; live BLE demo type1/type2 notify packets in `src/ble_gatt_demo.cpp`) are for UI/bring-up only. They are not the real ingestion path and must not be treated as analytics truth.
- **No synthetic/dummy data in real ingestion path.** Synthetic fixtures in `protocol/golden/` are parity/test vectors only and are not real user sessions.

See `docs/protocol/data-contracts-v0.md` for the full audit/byte-layout contract map and known mismatches.

## Contract rules

- **No native struct dumps.** Do not write C/C++ structs directly for wire/storage formats. Padding, alignment, ABI, and compiler differences can silently break compatibility.
- **Explicit serialization.** All multi-byte fields use explicit byte encoding/decoding with fixed endianness and versioned units.
- **Little-endian.** Multi-byte integer fields are little-endian unless a future schema version explicitly states otherwise.
- **Versioned schema.** Every record/session format includes schema/version information. Decoders must reject or explicitly migrate unsupported versions; never guess.
- **No duplicated offsets.** Field offsets/sizes live in `schema/v0.md` and golden vectors. Firmware/mobile tests must validate against the same vectors.
- **Immutable source observations.** Device event bytes/records are source observations. Phone-side classification is stored separately and may be recomputed under later model versions; do not treat firmware labels as truth.
- **Integrity is not authentication.** CRC detects accidental corruption only. Any authentication/MAC design is a separate threat-model decision.

## Versioning and compatibility

| Artifact | Version field | Rule |
|---|---|---|
| Event record | `schema version` (`u8`, byte 0) | Bump on incompatible layout/semantic change. Keep backward-compatible decoders where possible. |
| Session header | `schema_version` / protocol fields | Must identify schema, firmware, protocol, and feature/algorithm versions used to produce records. |
| BLE protocol | Protocol version in device info / negotiation | Frozen UUIDs, chunking, MTU behavior, and errors documented before Phase 2 implementation. |

Compatibility rules (draft):

- **Patch/additive within v0 draft:** only before freeze/review; after freeze, additive changes require explicit compatibility rules.
- **Incompatible change:** new schema major/version; preserve original session bytes for reprocessing/migration.
- **Unknown flags:** readers must preserve/ignore unknown flag bits unless a flag is defined as critical for safe interpretation.

## Endianness and primitive encoding

- Unsigned/signed integers: two's complement, little-endian.
- `u8`/`i8`: single byte.
- Timestamps/durations in event record: integer milliseconds as defined in schema.
- Sentinel/invalid values: defined per field in schema; do not overload arbitrary zero unless explicitly stated.

## CRC

- **Event record CRC:** CRC-16 over bytes 0–61, stored at bytes 62–63 (`u16` LE), per `docs/paddle.md` §5.
- **CRC parameters:** **TBD — must be fixed before implementation/release.** The protocol spec must pin polynomial, init, refin/refout, xorout, and check value; golden vectors will include the canonical check.
- **Session/trailer digest:** CRC/digest algorithm and coverage **TBD**; must be fixed in schema before Phase 1 exit.
- **Chunk CRC (BLE, Phase 2):** per-chunk CRC required by `docs/paddle.md` §6; algorithm/coverage TBD in BLE protocol doc.

## Units and scaling

- Physical unit scales/ranges are **declared in the session header/sensor profile**, not hardcoded in record parsers.
- Do not invent unmeasured sensor scales. Where the hardware/toolchain spike has not measured a value, schema marks it `TBD / declared in session header`.
- Axis mapping, calibration ID, filter/version, and algorithm versions are part of session metadata.

## Layout

```text
protocol/
  README.md                                      # this file: contract rules
  schema/
    v0.md                                        # draft record/session/header/trailer layout, flags, units
  golden/
    README.md                                    # golden vectors and validation intent
    candidate-event-v0-example.{json,bin}        # draft candidate event example
    session-header-v0-example.{json,bin}         # draft session header example (NOT FINAL)
    session-trailer-v0-example.{json,bin}        # draft session trailer/checkpoint example (NOT FINAL)
    generate_v0_candidate_event.py               # draft candidate event generator/check
    generate_v0_session_header_trailer.py        # draft header/trailer generator/check
  tests/
    test_candidate_event_v0.py                   # Python draft candidate event tests
    test_candidate_event_v0.c                    # C draft candidate event tests
    test_session_header_trailer_v0.py            # Python draft header/trailer tests
```

## References

- `docs/paddle.md` §5 Firmware requirements
- `docs/paddle.md` §6 BLE protocol and loss-safe sync
- `docs/paddle.md` §10A Repository layout
- `docs/paddle.md` §11 Phased execution plan and exit criteria
- `docs/plans/firmware-phase0-1-plan.md` Phase 1
