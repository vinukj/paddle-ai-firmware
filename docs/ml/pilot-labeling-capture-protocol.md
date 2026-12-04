# Pilot Data Labeling & Capture Protocol (DRAFT)

**Status:** DRAFT / NOT FROZEN / NOT VALIDATED  
**Date:** 2026-12-04  
**Scope:** Phase 4 labeled pilot for one sport, broad stroke classes, held-out-player evaluation, and phone-model readiness.  
**Source of truth:** [`docs/paddle.md`](../paddle.md), especially §2-§9 and §11 Phase 4. This skeleton does not override protocol/schema/privacy rules in `docs/paddle.md`.

## Purpose

Define the minimum consent, capture, labeling, quality, and privacy rules for collecting pilot data used to train and evaluate the first phone-side classifier. The pilot produces **versioned, auditable labels over candidate events/features**; it does not create firmware ground truth or ball-outcome labels.

## 1. Study Scope & Capture Modes

| Item | MVP pilot rule |
|---|---|
| Sport / class scope | One sport first; small broad class set + `unknown`/`reject`. Add sport-specific labels only after enough labeled examples and held-out-player evaluation (§2, §8). |
| Participants | Range of players, handedness, skill levels, rackets, mount/orientation profiles, and court/noise contexts. Record setup metadata; do not require gender; age/height/weight only if needed and explicitly consented (§7). |
| Normal capture | Default mode. Session header/trailer + candidate event feature records + quality flags only. No continuous raw IMU/audio stored or synced (§5). |
| Debug capture | Explicit opt-in, session-scoped, narrowly scoped short raw IMU windows around selected events for model development/diagnosis. Audio remains off by default; any raw audio clip requires separate explicit consent, narrow scope, visible indicator, and short retention. Prefer direct BLE-to-phone or separately qualified external logger; do not assume normal flash budget (§5, §8, §9). |
| Ground-truth aids | Optional video/court notes allowed only under separate consent and retention policy. Video/audio are labeling aids, not normal app data. |

## 2. Consent & Participant Controls

Consent must be recorded before any pilot capture or labeling session. No raw-data/debug capture without explicit opt-in.

| Consent item | Required | Notes |
|---|---|---|
| Study purpose & scope | Yes | What is collected, why, which sport/classes, how model will be evaluated. |
| Normal feature capture | Yes | Candidate event features, metadata, quality flags; no raw audio in normal mode. |
| Debug raw IMU windows | Separate opt-in | Duration/scope, storage location, retention, who can access, delete-on-request path. |
| Audio/microphone features | Separate opt-in | Normal mode stores/transmits derived audio features only, never raw audio. Raw audio clips are exceptional, separately consented, narrowly scoped. |
| Video/auxiliary labels | Separate opt-in | Optional; define camera scope, retention, and redaction/deletion. |
| Training/evaluation use | Yes | Whether data may be used for model training, validation, QA, and model-card reporting. |
| Withdrawal / deletion | Yes | Participant can stop capture and request deletion of local/device/study copies; distinguish device copy, phone copy, and research/export copy. |

Minimum consent record: participant pseudonym/ID, date/time, protocol/schema versions, capture modes consented, collector identity, device/setup IDs, retention period, and withdrawal contact/process.

## 3. Labeling Schema

Labels attach to **candidate events** (or debug windows linked to candidate events), never as silent firmware truth. Every label record is versioned and auditable.

### 3.1 Label Record (minimum fields)

| Field | Type / rule |
|---|---|
| `label_id` | Unique immutable ID. |
| `device_id`, `session_id`, `event_seq` | Candidate event key; dedupe-safe. |
| `capture_mode` | `normal_features` or `debug_raw_window`. |
| `sport` | Pilot sport; fixed per session unless explicitly documented. |
| `label_set_version` | Versioned class taxonomy. |
| `stroke_label` | One primary class from active label set. |
| `contact_label` | `contact_likely`, `no_contact_likely`, `contact_uncertain`, or `not_applicable`. Evidence/proxy only; not ball outcome. |
| `confidence` | Labeler confidence: `high`, `medium`, `low`. |
| `decision` | `accept`, `reject`, `unknown`. |
| `reject_reason` | Required when `decision=reject` (see §4). |
| `unknown_reason` | Required when `decision=unknown`. |
| `label_source` | `human`, `corrected_prediction`, `adjudicated`; keep original prediction when corrected. |
| `labeler_id`, `labeled_at` | Auditor identity/timestamp. |
| `review_status` | `single`, `adjudicated`, `needs_review`. |
| `notes` | Optional short note; no PII, no raw audio transcript. |

### 3.2 Initial Broad Label Set (example, one sport)

Finalize per pilot sport before data collection. Keep small and mutually understandable.

| Label | Meaning | Use when |
|---|---|---|
| `forehand` | Broad forehand-family swing | Clear forehand-like motion for selected sport. |
| `backhand` | Broad backhand-family swing | Clear backhand-like motion, including one/two-hand per taxonomy note. |
| `serve_overhead` | Serve/overhead family | Sport-appropriate overhead action. |
| `volley_block` | Short volley/block family | Compact intercept/block-like action. |
| `other_swing` | Real swing not in broad classes | Swing-like, but outside target families. |
| `unknown` | Ambiguous/insufficient evidence | Cannot confidently assign class. |
| `non_swing` | Candidate is not a swing | Walking, tap, drop, handling, artifact; usually `reject`. |

Sport-specific labels (e.g., dink, bandeja, net shot) are deferred until enough labeled examples and held-out-player evaluation exist.

## 4. Unknown / Reject / Correction Rules

- **Unknown is preserved.** Do not force ambiguous events into a stroke class to improve apparent completeness.
- **Reject is explicit.** Use `non_swing`/reject for taps, drops, handling, walking, floor/table impacts, nearby-player artifacts, or recording artifacts; capture `reject_reason`.
- **Low-confidence is not truth.** Low-confidence model outputs and pseudo-labels are never automatic training truth (§8).
- **Corrections are labels.** User/labeler corrections create new label records or adjudication records; they do not overwrite immutable device observations or raw synced bytes.
- **Adjudication.** Disagreements, low-confidence labels, and high-impact class boundaries get secondary review; record final `review_status`.
- **Contact uncertainty.** `contact_likely` is supporting evidence only. If audio/IMU evidence conflicts or is absent, use `contact_uncertain`.

## 5. Quality Gates

Data enters training/eval only if it passes required gates. Rejected data is retained only as allowed by consent/retention for audit/debug, with reason.

| Gate | Minimum check | Fail action |
|---|---|---|
| Consent | Valid consent record for capture mode and use | Exclude; delete/segregate per policy. |
| Integrity | Session/event CRC/count/digest/sequence valid; schema/protocol versions known | Exclude corrupted/unknown-format data from model training. |
| Calibration/setup | Device ID, mount/calibration profile, axis map, sport, handedness/setup metadata present | Exclude from comparable training/eval or mark unusable. |
| Signal quality | No severe clipping, sample loss, truncation, invalid fusion, or missing required channels beyond threshold | Exclude event or mark quality-excluded; keep denominator. |
| Label quality | Required fields present; reject/unknown reason present; labeler confidence recorded; adjudication resolved for flagged items | Send to `needs_review`; exclude unresolved from training. |
| Class coverage | Minimum examples per class before training/release claims; include hard negatives | Defer class/model claim; keep `unknown`/experimental. |
| Split hygiene | Train/val/test split by **player** (and ideally racket/session); no same-player/session leakage | Block evaluation; rebuild splits. |
| Evaluation readiness | Per-class precision/recall/F1, confusion matrix, calibration, unknown rate, false-candidate rate/missed-event rate reported on held-out players | Do not claim accuracy; withhold/label experimental if thresholds unmet (§11). |

Pilot acceptance thresholds are TBD after pilot-data and use-case risk review. Do not invent a promised accuracy number.

## 6. Privacy & Data Handling Constraints

- **Local-first, minimal collection.** Collect only data needed for the stated pilot purpose. No cloud dependency for MVP.
- **No raw audio by default.** Normal mode processes PDM locally and stores/transmits derived audio features only. No raw audio in ordinary sessions, BLE sync, app logs, crash reports, or analytics exports (§9, §10D).
- **Debug capture is exceptional.** Raw IMU windows and any raw audio clips are explicit opt-in, narrowly scoped, time-bounded, visible, access-controlled, and excluded from diagnostics/logging.
- **PII separation.** Store participant identity/contact/consent separately from pseudonymized training records. Do not put names, emails, or free-form PII in labels or feature files.
- **Access control.** Least-privilege access to consented raw/debug data. Audit exports and deletions.
- **Retention/deletion.** Define retention per capture mode before collection. Support deletion of device copy, phone copy, and research/export copy as applicable. Delete or anonymize on withdrawal when required by consent/policy.
- **No silent reuse.** New use (cloud backup, external sharing, additional model training scope) requires separate consent/design.

## 7. Artifacts & Versioning

| Artifact | Location / rule |
|---|---|
| Protocol doc | `docs/ml/pilot-labeling-capture-protocol.md` (this file). |
| Label set/taxonomy | Versioned file in `ml/` or `docs/ml/` before pilot starts; include class definitions and examples. |
| Consent template/records | Stored outside repo or in secure approved system; repo keeps templates only, no filled PII. |
| Capture manifest | Per session: participant pseudonym, setup IDs, firmware/protocol/schema versions, capture mode, consent IDs, files/checksums. |
| Label exports | Versioned, pseudonymized, immutable raw export + derived training views; preserve original labels/corrections. |
| Model card | Required before model use: data scope, splits, metrics, unknown/reject behavior, limitations, intended use. |

## 8. Open TBDs

- [ ] Final pilot sport and broad class definitions/examples.
- [ ] Consent template/legal review and retention periods.
- [ ] Debug-capture storage path/tooling and secure deletion workflow.
- [ ] Minimum examples per class and pilot acceptance thresholds.
- [ ] Adjudication workflow and inter-labeler agreement target.
- [ ] Video/auxiliary-label policy, if used.
- [ ] Anonymization/pseudonymization implementation details for exports.
