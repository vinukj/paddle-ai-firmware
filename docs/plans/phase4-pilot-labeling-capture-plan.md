# Phase 4 Pilot Labeling & Capture Plan (DRAFT)

**Status:** DRAFT / NOT FROZEN / NOT VALIDATED  
**Date:** 2026-12-04  
**Scope:** Labeled pilot and phone-model readiness for one sport, per [`docs/paddle.md`](../paddle.md) §11 Phase 4 and §8.  
**Primary protocol:** [`docs/ml/pilot-labeling-capture-protocol.md`](../ml/pilot-labeling-capture-protocol.md).

## Objective

Collect a consented, versioned pilot dataset that supports a first phone-side classifier with explicit `unknown`/`reject` behavior, player-held-out evaluation, and no privacy overclaims.

## Phase 4 Deliverables

| Deliverable | Minimum content | Exit signal |
|---|---|---|
| Pilot protocol package | Consent template, capture checklist, label taxonomy/version, labeling guide, adjudication rules. | Approved before first participant capture. |
| Debug capture path | Explicit opt-in, short raw IMU windows around selected events; audio off by default; no continuous raw audio in normal mode. | Capture/tooling verified; retention/delete path documented. |
| Labeled dataset | Pseudonymized candidate-event labels, setup metadata, quality flags, manifest/checksums. | Required fields complete; unresolved quality issues excluded or flagged. |
| Evaluation report | Player-held-out split; per-class precision/recall/F1, confusion matrix, calibration, unknown rate, false-candidate/missed-event analysis. | Agreed thresholds met on untouched players, or feature labeled experimental/withheld. |
| Model card + correction flow | Model/version, data scope, limitations, unknown/reject policy, user correction handling. | Ready for phone integration review. |

## Execution Checklist

### A. Consent & Privacy (gate before capture)

- [ ] Finalize consent template covering purpose, normal feature capture, separate debug raw-IMU opt-in, separate audio/video opt-in if used, training/evaluation use, retention, withdrawal/deletion.
- [ ] Record consent before capture; store consent/PII separately from pseudonymized training data.
- [ ] Enforce normal-mode rule: derived features only; no raw audio in ordinary sessions, BLE sync, logs, crash reports, or exports.
- [ ] Define retention and deletion for device copy, phone copy, and research/export copy.
- [ ] Confirm least-privilege access and audit trail for debug/raw data.

### B. Capture Protocol

- [ ] Select one pilot sport and small broad class set; defer sport-specific labels until evidence supports them.
- [ ] Define participant/setup matrix: players, handedness, skill levels, rackets, mount profiles, indoor/outdoor/noise contexts.
- [ ] Capture normal sessions as versioned session header/trailer + candidate event features + quality flags.
- [ ] For debug capture, record only short, scoped raw IMU windows linked to candidate events; obtain separate consent; mark session/artifact as debug.
- [ ] Store capture manifest per session: pseudonym, setup IDs, firmware/protocol/schema versions, capture mode, consent ID, checksums.

### C. Labeling Schema & Unknown/Reject

- [ ] Freeze label-set version before labeling; include `unknown` and explicit reject/non-swing handling.
- [ ] Label candidate events, not firmware truth; keep immutable source event bytes/digests.
- [ ] Require `reject_reason` for rejected events and `unknown_reason` for unknown events.
- [ ] Preserve contact uncertainty: `contact_likely` / `no_contact_likely` / `contact_uncertain` / `not_applicable`; no ball-outcome claims.
- [ ] Store corrections as new label/adjudication records; never convert low-confidence pseudo-labels into truth automatically.
- [ ] Route disagreements/low-confidence/high-impact boundaries to adjudication.

### D. Quality Gates

- [ ] Integrity gate: CRC/count/digest/sequence/schema valid; malformed/unknown versions excluded from training.
- [ ] Signal-quality gate: flag/exclude severe clipping, sample loss, truncation, invalid calibration/fusion, missing required channels.
- [ ] Metadata gate: device/setup/calibration/axis-map/sport/handedness present.
- [ ] Label-quality gate: required fields complete; unresolved `needs_review` excluded from training.
- [ ] Split gate: train/val/test by **player** (and ideally racket/session); no leakage.
- [ ] Coverage gate: enough examples per class, including hard negatives (taps, drops, handling, walking, nearby impacts, artifacts).
- [ ] Reporting gate: per-class precision/recall/F1, confusion matrix, calibration, unknown rate, and held-out-player results required before any accuracy claim.

## Risks / TBD

- [ ] Pilot sport, class definitions, and minimum examples per class - TBD.
- [ ] Acceptance thresholds for pilot model quality/coverage - set after pilot data and use-case risk review; do not invent now.
- [ ] Debug-capture tooling/storage location and secure deletion workflow - TBD.
- [ ] Inter-labeler agreement/adjudication target - TBD.
- [ ] Legal/privacy review of consent and retention - TBD.