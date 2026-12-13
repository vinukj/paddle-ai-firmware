# Coach Dashboard (real-data scaffold)

Minimal coach-side dashboard scaffold for CourtAxis/Paddle. It reads/writes a local SQLite DB and shows **real data only** (no dummy seed data).

## What this includes

- `app.py` — stdlib Python server (API + static UI)
- `db.py` — SQLite connection + schema init
- `import_session_export.py` — imports real mobile session export JSON
- `static/` — minimal dashboard UI (roster/groups, player detail, trends, feedback, injury risk, nutrition)
- Schema: `../schema/coach/001_coach_dashboard.sql`

## Run

From the repo root:

```bash
python3 backend/coach_dashboard/app.py
```

Then open:

- http://127.0.0.1:8787

Optional environment variables:

- `PORT=8787`
- `COACH_DB_PATH=/path/to/coach_dashboard.db` (default: `backend/coach_dashboard/coach_dashboard.db`)

The DB is created automatically and the schema is applied on startup. No dummy data is inserted.

## Import real session exports

The mobile app export flow produces `session_report_summary.json` (and optionally an export bundle directory). Import it with:

```bash
# Import one file
python3 backend/coach_dashboard/import_session_export.py /path/to/session_report_summary.json --player-id <PLAYER_ID>

# Import an export bundle directory
python3 backend/coach_dashboard/import_session_export.py /path/to/session_exports/<session-uuid> --player-id <PLAYER_ID>

# Scan a directory for session_report_summary.json files
python3 backend/coach_dashboard/import_session_export.py --scan /path/to/exports --player-id <PLAYER_ID>

# Use a specific DB
python3 backend/coach_dashboard/import_session_export.py /path/to/export.json --player-id <PLAYER_ID> --db /tmp/coach.db
```

If no path is given, the script scans common local locations (`./session_exports`, `./exports`, `~/Downloads`) and imports only real export files it finds.

You can also paste a `session_report_summary.json` payload into the Player Detail page import box.

## API (minimal)

- `GET /api/health`
- `GET /api/roster`
- `POST /api/players`
- `PUT /api/players/<id>`
- `GET /api/groups`
- `POST /api/groups`
- `POST /api/groups/<id>/members`
- `DELETE /api/groups/<id>/members/<player_id>`
- `GET /api/sessions?player_id=...`
- `POST /api/import-session` (JSON: `{ "payload": <export json>, "player_id": "...", "source_file": "..." }`)
- `GET /api/players/<id>/dashboard`
- `GET/POST /api/feedback`
- `PATCH /api/feedback/<id>`
- `GET/POST /api/notes`

## Real vs unavailable

### Real (shown/computed from real data)

- **Roster/groups/feedback/notes**: real coach-entered records stored in SQLite.
- **Session summaries**: imported from real mobile export JSON (`session_report_summary-v1` shape). Displayed fields come from real export metrics:
  - session UUID, sport, integrity/sync status
  - event/candidate/usable counts
  - CRC ok/failed counts and CRC coverage
  - quality-flagged event count
  - pending-validation flag/label
  - duration (only when real `startMonoMs`/`endMonoMs` are present in export)
- **Trends**: plotted from real imported session metrics (usable events, quality-flagged events, CRC coverage) in session order.
- **Injury-risk snapshot**: computed and stored with provenance when real sessions exist. Uses real available signals only:
  - usable/candidate event volume as load proxy
  - acute/chronic load ratio across imported sessions (ACWR-like)
  - quality-flag rate and CRC coverage from latest session
  Missing inputs are recorded as unavailable (see below).
- **Nutrition targets**: computed and stored with provenance only when real inputs exist:
  - real `body_weight_kg` (coach-entered)
  - real average session duration derived from imported session mono timestamps
  Uses conservative defaults for hydration/sodium and a moderate MET energy estimate; assumptions are stored in `input_summary_json`.

### Unavailable (explicitly shown as unavailable)

- **HR / UWB telemetry**: not present in real mobile exports; not fabricated.
- **ML stroke classification / overhead-share model**: not present in real exports; no labels fabricated.
- **Timing drift / phase timing model**: not present in real exports.
- **Late-match fade / workload model**: not present in real exports.
- **Nutrition sweat-rate/HR intensity**: unavailable without telemetry; defaults/assumptions are labeled.

## Notes

- This is a coach-side scaffold, not the production mobile app.
- The reference `courtaxis (1).zip` UI was used for information architecture (overview/groups/health/feedback/player detail), but this implementation uses real backend data and empty states instead of mock data.
- For Postgres deployment, port the SQL schema and replace `sqlite3` in `db.py` with a Postgres driver; the schema is intentionally portable.
