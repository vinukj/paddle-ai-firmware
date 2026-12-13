#!/usr/bin/env python3
"""Import real Paddle mobile session export JSON into the coach dashboard SQLite DB.

Usage:
  python3 backend/coach_dashboard/import_session_export.py path/to/session_report_summary.json [--player-id PLR_ID] [--db path/to.db]
  python3 backend/coach_dashboard/import_session_export.py path/to/export_dir [--player-id PLR_ID]
  python3 backend/coach_dashboard/import_session_export.py --scan /path/to/search

Accepts:
- session_report_summary.json (session-export-report-summary-v1) from mobile export
- export bundle directory containing session_report_summary.json
- JSON payloads with the same shape

No dummy/synthetic data is created.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# Allow running as: python3 backend/coach_dashboard/import_session_export.py ...
THIS_DIR = Path(__file__).resolve().parent
if str(THIS_DIR) not in sys.path:
    sys.path.insert(0, str(THIS_DIR))

from app import DEFAULT_DB, import_session_export_payload  # noqa: E402
from db import connect, init_db  # noqa: E402


def _load_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def _find_summary_files(root: Path) -> list[Path]:
    if root.is_file():
        return [root]
    files = []
    # common export layout
    for name in ("session_report_summary.json", "export_metadata.json"):
        p = root / name
        if p.is_file() and name == "session_report_summary.json":
            files.append(p)
    if files:
        return files
    # scan
    for p in sorted(root.rglob("session_report_summary.json")):
        files.append(p)
    # also accept standalone json files that look like export summaries
    if not files:
        for p in sorted(root.rglob("*.json")):
            try:
                data = _load_json(p)
            except Exception:
                continue
            if isinstance(data, dict) and isinstance(data.get("session"), dict) and isinstance(data.get("report"), dict):
                files.append(p)
    return files


def import_path(db_path: Path, target: Path, player_id: str | None) -> list[dict]:
    files = _find_summary_files(target)
    if not files:
        print(f"No session export JSON found under: {target}")
        return []
    imported = []
    with connect(db_path) as conn:
        init_db(conn)
        for f in files:
            try:
                payload = _load_json(f)
            except Exception as e:
                print(f"SKIP {f}: invalid JSON ({e})")
                continue
            # Skip metadata-only files
            if isinstance(payload, dict) and "session" not in payload and "report" not in payload and "payload" not in payload:
                print(f"SKIP {f}: not a session report summary")
                continue
            try:
                row = import_session_export_payload(conn, payload, source_file=str(f), player_id=player_id)
                imported.append(row)
                print(f"IMPORTED session={row['id']} player={row.get('player_id')} file={f}")
            except Exception as e:
                print(f"SKIP {f}: {e}")
    return imported


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("path", nargs="?", help="Export JSON file or directory. Omit with --scan.")
    ap.add_argument("--player-id", help="Assign imported session(s) to this player id")
    ap.add_argument("--db", default=str(DEFAULT_DB), help="SQLite DB path")
    ap.add_argument("--scan", help="Scan a directory for session_report_summary.json files")
    args = ap.parse_args()

    db_path = Path(args.db)
    targets = []
    if args.scan:
        targets.append(Path(args.scan))
    if args.path:
        targets.append(Path(args.path))
    if not targets:
        # Default: scan common local locations (real data only; no-op if none found)
        candidates = [
            Path.cwd() / "session_exports",
            Path.cwd() / "exports",
            Path.home() / "Downloads",
        ]
        found_any = False
        for c in candidates:
            if c.exists():
                found_any = True
                print(f"Scanning for real session exports in: {c}")
                import_path(db_path, c, args.player_id)
        if not found_any:
            print("No path given and no default export locations found. Nothing imported.")
        return

    total = 0
    for t in targets:
        if not t.exists():
            print(f"Not found: {t}")
            continue
        rows = import_path(db_path, t, args.player_id)
        total += len(rows)
    print(f"Done. Imported/updated {total} session(s). DB: {db_path}")


if __name__ == "__main__":
    main()
