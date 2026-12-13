# Coach dashboard schema (extension)

This folder contains the coach-side SQLite/Postgres-portable schema used by `backend/coach_dashboard`.

## Files

- `001_coach_dashboard.sql` — schema DDL (no seed/dummy data)

## Tables

- `coaches` — coach identity (real user-entered)
- `players` — roster/player profile (real user-entered). `body_weight_kg` is optional but required for nutrition computation.
- `groups` — training groups (real user-entered)
- `group_members` — roster-to-group assignment
- `player_notes` — coach notes (real user-entered)
- `coach_feedback` — coach feedback items (real user-entered)
- `sessions` — imported real session exports (from mobile `session_report_summary.json` / export bundle). Stores real metrics + raw report JSON for provenance.
- `injury_risk_snapshots` — computed snapshots with formula version, source session IDs, input/provenance JSON, and unavailable reason.
- `nutrition_targets` — computed snapshots with formula version, source session IDs, input/provenance JSON, and unavailable reason.

## Portability

The DDL is written to be portable:

- TEXT IDs/timestamps/JSON
- INTEGER/REAL numerics
- no SERIAL/IDENTITY
- no SQLite-only syntax in the SQL file (the app applies `PRAGMA foreign_keys = ON` for SQLite)

For Postgres, run the same DDL (or adapt JSON columns to JSONB if desired). The dashboard app currently uses Python `sqlite3`.

## Real-data policy

- No synthetic seed rows.
- Sessions are only created by importing real export JSON.
- Computed snapshots are stored only when computation is run over real inputs; missing inputs are recorded as unavailable with provenance.
