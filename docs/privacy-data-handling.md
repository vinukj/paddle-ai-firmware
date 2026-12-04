# Privacy, Data Retention, Export, and Deletion Handling

**Status:** Draft (aligned with `docs/paddle.md` §9 and current mobile export stubs)  
**Scope:** MVP/local-first behavior. No cloud upload in MVP. This document describes required handling and the current implementation boundary; it is not a legal/privacy notice.

## 1. Principles (from `docs/paddle.md` §9)

- **Local-first:** Player/session data stays local by default. No cloud dependency in MVP.
- **Microphone privacy:** PDM samples are processed locally. Normal mode stores/transmits derived audio features only, never raw audio. Microphone use must be visible and consented. Minimize retention and provide a disable control.
- **No unauthenticated destructive actions:** BLE pairing/bonding and authenticated control commands must be evaluated before any destructive delete command is exposed. Do not use unauthenticated destructive delete commands.
- **Integrity is not authentication:** CRC detects accidental corruption, not authenticity. Any message-authentication design is TBD and must document key provisioning/recovery before claiming security.
- **Clear user controls:** Export/delete behavior must be clear. Provide an explicit **“delete device copy”** after sync and a separate **“delete phone copy”** action.
- **Future cloud (not MVP):** If cloud backup/sync is added later, define consent, encryption, retention, account deletion, and model-training opt-in separately before shipping.

## 2. Data Classes and Handling

| Data class | Normal MVP handling | Retention / deletion notes |
|---|---|---|
| Raw IMU/PDM samples | Processed on-device for event/feature extraction. Normal mode does not retain continuous raw audio. | Raw debug capture, if ever added, must be explicit opt-in, consented, limited-retention, and clearly labeled. |
| Derived audio features / candidate events | Stored/transferred as protocol-defined records/features. | Subject to session retention and user delete controls. |
| Session metadata / deterministic report | Stored locally on phone; may be included in local export/share-prep. | User can delete phone copy. Export is local-only/share-prep. |
| Raw sync artifact bytes (draft session file) | Local sync artifact; may be kept for verification/resume/debug as implemented. | Distinct from session/report records; delete behavior must be explicit. |
| Export bundle files | Local files prepared for user review/share-prep. | No cloud upload by export service. User controls external sharing. |

## 3. Current Mobile Export Stub Boundary

Current implementation is a local export/share-prep stub (no cloud upload, no sharing side effects):

- `mobile/lib/export/session_export_service.dart` — `SessionExportService` prepares a local export bundle under `<baseDirectory>/session_exports/<sessionUuid>/`.
- `mobile/lib/export/session_export_models.dart` — export metadata, privacy labels, report summary, and parsed draft session-file summary builders.

### Current behavior

- **Local-only:** Writes deterministic JSON files locally; performs no cloud upload and does not invoke platform sharing.
- **Files written:** `export_metadata.json`, `session_report_summary.json`, and optionally `parsed_draft_session_file_summary.json` when local raw artifact bytes are available.
- **No raw bytes copied:** `rawArtifactBytesIncluded` is `false`. Raw sync artifact bytes are not copied into the export bundle by the stub.
- **Parsed draft summary is metadata-only:** When raw bytes are present locally, the stub may include a parsed draft/TBD session-file summary (`SessionFileV0Draft`) containing structural metadata/counts and placeholder-CRC validity flags. It explicitly excludes raw artifact bytes and raw frame payloads.
- **Privacy labels:** Export metadata includes clear labels, currently:
  - `local_only_no_cloud_upload`
  - `contains_session_metadata`
  - `contains_raw_artifact_metadata` (when artifact metadata present)
  - `contains_parsed_draft_session_file_summary` (when parsed draft summary included)
  - `review_before_sharing`
  - `may_contain_raw_artifact_bytes` exists as a label for future cases; current stub does not set `rawArtifactBytesIncluded`.

### Not implemented by current stub

- Cloud upload, backup, sync, or external share sheet integration.
- Encryption-at-rest for export bundles (OS/app storage policies apply as implemented).
- Authenticated device-delete command flow.
- End-user delete UI/workflows for device copy vs phone copy (required by §9; implementation status TBD).
- Retention timers/auto-purge policies (TBD; must be explicit before adding).

## 4. Retention and Deletion Expectations

| Action | Required handling | Current status |
|---|---|---|
| Export session data | Local export/share-prep with clear privacy labels; user reviews before sharing externally. | Draft stub implemented for deterministic local metadata/summary export. |
| Delete phone copy | Separate explicit action; removes local session/report/artifact copies as defined by product. | Required by §9; app flow TBD. |
| Delete device copy | Separate explicit action after sync; only after authenticated/authorized control path is defined. | Required by §9; BLE/control design TBD. No unauthenticated destructive delete. |
| Delete export bundle | User-managed local files; app may provide convenience delete later. | TBD. |
| Raw audio/debug capture retention | Normal mode: no raw audio retained. Any debug capture requires consent, narrow scope, and explicit retention limit. | Policy required; debug capture implementation TBD/restricted. |

## 5. Security and Validation Notes

- Validate all BLE lengths, offsets, versions, and record counts before allocation/write; reject malformed/oversized transfers.
- Never trust phone-supplied arbitrary flash offsets.
- Treat export files as sensitive local artifacts: they may contain session metadata, device/session identifiers, and draft parsed summaries.
- Before adding any upload/share destination, re-evaluate data minimization, consent, encryption, retention, and access controls.

## 6. Open Items / TBD

- Finalize device-delete authentication/authorization and user confirmation UX.
- Define exact phone-side deletion scope (DB rows, raw artifacts, exports, caches).
- Define retention defaults and user-configurable retention where appropriate.
- Add user-facing privacy notice/microphone consent copy in app UI.
- Decide whether export bundles should support optional encryption/passphrase protection before external sharing.
- Keep export schema versions (`session-export-v1`, `session-export-report-summary-v1`, `parsed-draft-session-file-summary-v1`) reviewed when fields/labels change.
