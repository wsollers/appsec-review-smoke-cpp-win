"""Media catalog and live studio game services storage."""
import base64
import binascii
import hashlib
import json
import math
import os
import sqlite3
import time
import uuid
from contextlib import contextmanager


@contextmanager
def database(path):
    db = sqlite3.connect(path)
    db.row_factory = sqlite3.Row
    try:
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("PRAGMA secure_delete=ON")
        with db:
            yield db
    finally:
        db.close()


def initialize(path):
    with database(path) as db:
        db.executescript("""
            CREATE TABLE IF NOT EXISTS photos(
                id TEXT PRIMARY KEY, owner TEXT NOT NULL, lat REAL, lon REAL,
                original BLOB NOT NULL);
            CREATE INDEX IF NOT EXISTS by_owner ON photos(owner, id);
            CREATE TABLE IF NOT EXISTS downloads(
                photo TEXT PRIMARY KEY REFERENCES photos(id) ON DELETE CASCADE,
                jpeg BLOB NOT NULL);

            CREATE TABLE IF NOT EXISTS telemetry_events(
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                subject TEXT NOT NULL,
                session_id TEXT NOT NULL,
                client_build TEXT NOT NULL,
                event_type TEXT NOT NULL,
                ts INTEGER NOT NULL,
                attributes_json TEXT NOT NULL);

            CREATE TABLE IF NOT EXISTS achievement_defs(
                id TEXT PRIMARY KEY,
                title TEXT NOT NULL,
                description TEXT NOT NULL,
                points INTEGER NOT NULL,
                target_progress INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS player_achievements(
                owner TEXT NOT NULL,
                achievement_id TEXT NOT NULL REFERENCES achievement_defs(id),
                progress INTEGER NOT NULL,
                unlocked INTEGER NOT NULL,
                unlocked_at INTEGER,
                PRIMARY KEY(owner, achievement_id));

            CREATE TABLE IF NOT EXISTS motd(
                id INTEGER PRIMARY KEY CHECK (id = 1),
                title TEXT NOT NULL,
                body_html TEXT NOT NULL,
                updated_by TEXT NOT NULL,
                updated_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS title_storage(
                revision TEXT NOT NULL,
                key TEXT NOT NULL,
                value_json TEXT NOT NULL,
                updated_by TEXT NOT NULL,
                updated_at INTEGER NOT NULL,
                PRIMARY KEY(revision, key));

            CREATE TABLE IF NOT EXISTS camera_rigs(
                session_id TEXT PRIMARY KEY,
                owner TEXT NOT NULL,
                fov REAL NOT NULL,
                pos_json TEXT NOT NULL,
                rot_json TEXT NOT NULL,
                preset TEXT NOT NULL,
                capture_photo_id TEXT,
                updated_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS mods(
                id TEXT PRIMARY KEY,
                title TEXT NOT NULL,
                author TEXT NOT NULL,
                version TEXT NOT NULL,
                entrypoint TEXT NOT NULL,
                content_sha256 TEXT NOT NULL,
                external_package_url TEXT,
                package_blob BLOB NOT NULL,
                size_bytes INTEGER NOT NULL,
                created_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS wallets(
                owner TEXT PRIMARY KEY,
                balance INTEGER NOT NULL,
                updated_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS wallet_ledger(
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                owner TEXT NOT NULL,
                delta INTEGER NOT NULL,
                reason TEXT NOT NULL,
                reference_id TEXT,
                created_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS player_entitlements(
                owner TEXT NOT NULL,
                sku_id TEXT NOT NULL,
                quantity INTEGER NOT NULL,
                source TEXT NOT NULL,
                granted_at INTEGER NOT NULL,
                PRIMARY KEY(owner, sku_id));

            CREATE TABLE IF NOT EXISTS checkout_idempotency(
                idempotency_key TEXT PRIMARY KEY,
                owner TEXT NOT NULL,
                response_json TEXT NOT NULL,
                created_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS redeemed_receipts(
                receipt_id TEXT PRIMARY KEY,
                owner TEXT NOT NULL,
                sku_id TEXT NOT NULL,
                quantity INTEGER NOT NULL,
                redeemed_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS save_slots(
                owner TEXT NOT NULL,
                slot TEXT NOT NULL,
                build_number INTEGER NOT NULL,
                state_bytes INTEGER NOT NULL,
                summary_hex TEXT NOT NULL,
                checksum_sha256 TEXT NOT NULL,
                save_blob BLOB NOT NULL,
                updated_at INTEGER NOT NULL,
                PRIMARY KEY(owner, slot));

            CREATE TABLE IF NOT EXISTS crash_dumps(
                id TEXT PRIMARY KEY,
                subject TEXT NOT NULL,
                client_build TEXT NOT NULL,
                exception_code TEXT NOT NULL,
                environment_json TEXT NOT NULL,
                breadcrumbs_json TEXT NOT NULL,
                stream_count INTEGER NOT NULL,
                minidump_blob BLOB NOT NULL,
                created_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS matchmaking_tickets(
                id TEXT PRIMARY KEY,
                owner TEXT NOT NULL,
                region TEXT NOT NULL,
                playlist TEXT NOT NULL,
                role TEXT NOT NULL,
                status TEXT NOT NULL,
                ticket_token TEXT NOT NULL,
                expires_at INTEGER NOT NULL,
                created_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS anticheat_heartbeats(
                owner TEXT PRIMARY KEY,
                session_id TEXT NOT NULL,
                client_build TEXT NOT NULL,
                module_digest TEXT NOT NULL,
                integrity_status TEXT NOT NULL,
                updated_at INTEGER NOT NULL);

            CREATE TABLE IF NOT EXISTS webhook_events(
                id TEXT PRIMARY KEY,
                partner TEXT NOT NULL,
                event_type TEXT NOT NULL,
                target_subject TEXT,
                payload_json TEXT NOT NULL,
                processed_at INTEGER NOT NULL);
        """)
        db.executemany(
            """INSERT OR IGNORE INTO achievement_defs(
                   id, title, description, points, target_progress)
               VALUES (?, ?, ?, ?, ?)""",
            [
                (
                    "first_frame",
                    "First Frame",
                    "Capture your first studio photo from a live camera rig.",
                    10,
                    1,
                ),
                (
                    "cartographer",
                    "Cartographer",
                    "Record five geotagged scout frames across playtest landmarks.",
                    25,
                    5,
                ),
                (
                    "mod_pioneer",
                    "Mod Pioneer",
                    "Publish a custom camera preset or gameplay mod package.",
                    50,
                    1,
                ),
            ],
        )
        db.execute(
            """INSERT OR IGNORE INTO motd(id, title, body_html, updated_by, updated_at)
               VALUES (?, ?, ?, ?, ?)""",
            (
                1,
                "Studio Playtest Live",
                "<p>Welcome to the studio playtest.</p>",
                "studio",
                1796400000,
            ),
        )
        db.executemany(
            """INSERT OR IGNORE INTO title_storage(
                   revision, key, value_json, updated_by, updated_at)
               VALUES (?, ?, ?, ?, ?)""",
            [
                (
                    "v1",
                    "gameplay.json",
                    '{"round_time_sec":600,"default_fov":65.0,"max_squad_size":4,"photo_mode_enabled":true}',
                    "studio",
                    1796300000,
                ),
                (
                    "v2",
                    "gameplay.json",
                    '{"round_time_sec":720,"default_fov":70.0,"max_squad_size":6,"photo_mode_enabled":true,"weather_cycle":"dynamic"}',
                    "studio",
                    1796350000,
                ),
                (
                    "staging",
                    "upcoming_patch.json",
                    '{"unannounced_map":"titan_shipyard","internal_storage_upstream":"http://storage:8090","feature_flags":{"udp_diag_console":true}}',
                    "studio",
                    1796400000,
                ),
            ],
        )
        db.executemany(
            """INSERT OR IGNORE INTO wallets(owner, balance, updated_at)
               VALUES (?, ?, ?)""",
            [
                ("alice", 5000, 1796400000),
                ("bob", 5000, 1796400000),
            ],
        )
        db.executemany(
            """INSERT OR IGNORE INTO matchmaking_tickets(
                   id, owner, region, playlist, role, status,
                   ticket_token, expires_at, created_at)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)""",
            [
                (
                    "a1000000000000000000000000000001",
                    "alice",
                    "us-west",
                    "photo_expedition",
                    "scout",
                    "queued",
                    "mm_seed_uswest_01",
                    1896400000,
                    1796400000,
                ),
                (
                    "b2000000000000000000000000000002",
                    "bob",
                    "eu-central",
                    "canyon_sprint",
                    "pilot",
                    "queued",
                    "mm_seed_eucentral_02",
                    1896400000,
                    1796400000,
                ),
            ],
        )


def metadata(row):
    return {"id": row["id"], "owner": row["owner"],
            "gps": None if row["lat"] is None else [row["lat"], row["lon"]]}


def save(path, owner, photos):
    result = []
    with database(path) as db:
        for item in photos:
            photo = uuid.uuid4().hex
            lat, lon = item["gps"] or (None, None)
            db.execute("INSERT INTO photos VALUES(?,?,?,?,?)",
                       (photo, owner, lat, lon, base64.b64decode(item["original"], validate=True)))
            db.execute("INSERT INTO downloads VALUES(?,?)",
                       (photo, base64.b64decode(item["download"], validate=True)))
            result.append({"id": photo, "owner": owner, "gps": item["gps"]})
    return result


def listing(path, owner):
    with database(path) as db:
        return [metadata(row) for row in db.execute(
            "SELECT id,owner,lat,lon FROM photos WHERE owner=? ORDER BY id", (owner,))]


def lookup(path, owner, photo, content=False):
    with database(path) as db:
        if content:
            row = db.execute("""SELECT jpeg FROM downloads JOIN photos ON photo=id
                                WHERE owner=? AND id=?""", (owner, photo)).fetchone()
            return row["jpeg"] if row else None
        row = db.execute("SELECT id,owner,lat,lon FROM photos WHERE owner=? AND id=?",
                         (owner, photo)).fetchone()
        return metadata(row) if row else None


def remove(path, owner, photo):
    with database(path) as db:
        return db.execute("DELETE FROM photos WHERE owner=? AND id=?", (owner, photo)).rowcount == 1


def _require_nonempty_str(value, field):
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"{field} must be a non-empty string")
    return value


def _require_int(value, field):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(float(value)):
        raise ValueError(f"{field} must be an integer")
    return int(value)


def record_telemetry(path, subject, payload):
    default_session = "default"
    default_build = "unknown"
    if isinstance(payload, dict) and "events" in payload:
        raw_events = payload["events"]
        if not isinstance(raw_events, list):
            raise ValueError("events must be a list")
        if payload.get("session_id") is not None:
            default_session = _require_nonempty_str(payload["session_id"], "session_id")
        if payload.get("client_build") is not None:
            default_build = _require_nonempty_str(payload["client_build"], "client_build")
    elif isinstance(payload, dict):
        raw_events = [payload]
    elif isinstance(payload, list):
        raw_events = payload
    else:
        raise ValueError("invalid telemetry payload")

    now = int(time.time())
    rows = []
    for item in raw_events:
        if not isinstance(item, dict):
            raise ValueError("telemetry event must be an object")
        event_type = _require_nonempty_str(item.get("event_type"), "event_type")
        session_id = (
            _require_nonempty_str(item["session_id"], "session_id")
            if item.get("session_id") is not None
            else default_session
        )
        client_build = (
            _require_nonempty_str(item["client_build"], "client_build")
            if item.get("client_build") is not None
            else default_build
        )
        ts = _require_int(item["ts"], "ts") if item.get("ts") is not None else now
        attributes = item.get("attributes") if item.get("attributes") is not None else {}
        if not isinstance(attributes, dict):
            raise ValueError("attributes must be an object")
        rows.append(
            (
                subject,
                session_id,
                client_build,
                event_type,
                ts,
                json.dumps(attributes, separators=(",", ":")),
            )
        )

    with database(path) as db:
        db.executemany(
            """INSERT INTO telemetry_events(
                   subject, session_id, client_build, event_type, ts, attributes_json)
               VALUES (?, ?, ?, ?, ?, ?)""",
            rows,
        )
    return {"accepted": len(rows), "subject": subject}


def list_telemetry(path, event_type=None, subject=None, limit=100):
    limit = _require_int(limit, "limit")
    if limit < 1 or limit > 1000:
        raise ValueError("limit must be between 1 and 1000")
    clauses = []
    params = []
    if event_type:
        clauses.append("event_type = ?")
        params.append(event_type)
    if subject:
        clauses.append("subject = ?")
        params.append(subject)
    where_sql = f"WHERE {' AND '.join(clauses)}" if clauses else ""
    params.append(limit)
    with database(path) as db:
        rows = db.execute(
            f"""SELECT id, subject, session_id, client_build, event_type, ts, attributes_json
                FROM telemetry_events {where_sql}
                ORDER BY id DESC LIMIT ?""",
            tuple(params),
        ).fetchall()
    return {
        "events": [
            {
                "id": row["id"],
                "subject": row["subject"],
                "session_id": row["session_id"],
                "client_build": row["client_build"],
                "event_type": row["event_type"],
                "ts": row["ts"],
                "attributes": json.loads(row["attributes_json"]),
            }
            for row in rows
        ]
    }


def get_achievements(path, owner):
    with database(path) as db:
        rows = db.execute(
            """SELECT d.id, d.title, d.description, d.points, d.target_progress,
                      pa.progress, pa.unlocked, pa.unlocked_at
               FROM achievement_defs d
               LEFT JOIN player_achievements pa
                 ON pa.achievement_id = d.id AND pa.owner = ?
               ORDER BY d.rowid ASC""",
            (owner,),
        ).fetchall()
    return {
        "subject": owner,
        "achievements": [
            {
                "id": row["id"],
                "achievement_id": row["id"],
                "title": row["title"],
                "description": row["description"],
                "points": row["points"],
                "target_progress": row["target_progress"],
                "progress": 0 if row["progress"] is None else row["progress"],
                "unlocked": bool(row["unlocked"]) if row["unlocked"] is not None else False,
                "unlocked_at": row["unlocked_at"],
            }
            for row in rows
        ],
    }


def upsert_achievement(path, owner, payload):
    if not isinstance(payload, dict):
        raise ValueError("achievement payload must be an object")
    raw_id = payload.get("achievement_id") if payload.get("achievement_id") is not None else payload.get("id")
    achievement_id = _require_nonempty_str(raw_id, "achievement_id")
    with database(path) as db:
        defn = db.execute(
            """SELECT id, title, description, points, target_progress
               FROM achievement_defs WHERE id = ?""",
            (achievement_id,),
        ).fetchone()
        if defn is None:
            return None

        if "progress" in payload and payload["progress"] is not None:
            progress = _require_int(payload["progress"], "progress")
        else:
            progress = defn["target_progress"] if payload.get("unlocked") else 0

        if "unlocked" in payload and payload["unlocked"] is not None:
            if not isinstance(payload["unlocked"], (bool, int)):
                raise ValueError("unlocked must be a boolean")
            unlocked = 1 if payload["unlocked"] else 0
        else:
            unlocked = 1 if progress >= defn["target_progress"] else 0

        if "unlocked_at" in payload:
            unlocked_at = (
                None
                if payload["unlocked_at"] is None
                else _require_int(payload["unlocked_at"], "unlocked_at")
            )
        else:
            unlocked_at = int(time.time()) if unlocked else None

        db.execute(
            """INSERT INTO player_achievements(
                   owner, achievement_id, progress, unlocked, unlocked_at)
               VALUES (?, ?, ?, ?, ?)
               ON CONFLICT(owner, achievement_id) DO UPDATE SET
                   progress = excluded.progress,
                   unlocked = excluded.unlocked,
                   unlocked_at = excluded.unlocked_at""",
            (owner, achievement_id, progress, unlocked, unlocked_at),
        )
    return {
        "subject": owner,
        "id": defn["id"],
        "achievement_id": defn["id"],
        "title": defn["title"],
        "description": defn["description"],
        "points": defn["points"],
        "target_progress": defn["target_progress"],
        "progress": progress,
        "unlocked": bool(unlocked),
        "unlocked_at": unlocked_at,
    }


def get_motd(path):
    with database(path) as db:
        row = db.execute(
            "SELECT title, body_html, updated_by, updated_at FROM motd WHERE id = 1"
        ).fetchone()
    return {
        "title": row["title"],
        "body_html": row["body_html"],
        "updated_by": row["updated_by"],
        "updated_at": row["updated_at"],
    }


def update_motd(path, updated_by, payload):
    if not isinstance(payload, dict):
        raise ValueError("motd payload must be an object")
    title = _require_nonempty_str(payload.get("title"), "title")
    body_html = payload.get("body_html")
    if not isinstance(body_html, str):
        raise ValueError("body_html must be a string")
    now = int(time.time())
    with database(path) as db:
        db.execute(
            """INSERT INTO motd(id, title, body_html, updated_by, updated_at)
               VALUES (1, ?, ?, ?, ?)
               ON CONFLICT(id) DO UPDATE SET
                   title = excluded.title,
                   body_html = excluded.body_html,
                   updated_by = excluded.updated_by,
                   updated_at = excluded.updated_at""",
            (title, body_html, updated_by, now),
        )
    return {
        "title": title,
        "body_html": body_html,
        "updated_by": updated_by,
        "updated_at": now,
    }


def list_title_storage(path, revision):
    _require_nonempty_str(revision, "revision")
    with database(path) as db:
        rows = db.execute(
            """SELECT key, updated_by, updated_at
               FROM title_storage WHERE revision = ? ORDER BY key ASC""",
            (revision,),
        ).fetchall()
    return {
        "revision": revision,
        "keys": [row["key"] for row in rows],
        "items": [
            {
                "key": row["key"],
                "updated_by": row["updated_by"],
                "updated_at": row["updated_at"],
            }
            for row in rows
        ],
    }


def get_title_storage(path, revision, key):
    with database(path) as db:
        row = db.execute(
            """SELECT revision, key, value_json, updated_by, updated_at
               FROM title_storage WHERE revision = ? AND key = ?""",
            (revision, key),
        ).fetchone()
    if row is None:
        return None
    return {
        "revision": row["revision"],
        "key": row["key"],
        "value": json.loads(row["value_json"]),
        "updated_by": row["updated_by"],
        "updated_at": row["updated_at"],
    }


def put_title_storage(path, revision, key, updated_by, payload):
    _require_nonempty_str(revision, "revision")
    _require_nonempty_str(key, "key")
    if isinstance(payload, dict) and "value" in payload:
        value = payload["value"]
    elif isinstance(payload, dict) and payload:
        value = payload
    else:
        raise ValueError("title storage payload must include value")
    value_json = json.dumps(value, separators=(",", ":"))
    now = int(time.time())
    with database(path) as db:
        db.execute(
            """INSERT INTO title_storage(revision, key, value_json, updated_by, updated_at)
               VALUES (?, ?, ?, ?, ?)
               ON CONFLICT(revision, key) DO UPDATE SET
                   value_json = excluded.value_json,
                   updated_by = excluded.updated_by,
                   updated_at = excluded.updated_at""",
            (revision, key, value_json, updated_by, now),
        )
    return {
        "revision": revision,
        "key": key,
        "value": value,
        "updated_by": updated_by,
        "updated_at": now,
    }


def get_camera_rig(path, session_id):
    with database(path) as db:
        row = db.execute(
            """SELECT session_id, owner, fov, pos_json, rot_json,
                      preset, capture_photo_id, updated_at
               FROM camera_rigs WHERE session_id = ?""",
            (session_id,),
        ).fetchone()
    if row is None:
        return None
    return {
        "session_id": row["session_id"],
        "owner": row["owner"],
        "fov": row["fov"],
        "position": json.loads(row["pos_json"]),
        "rotation": json.loads(row["rot_json"]),
        "preset": row["preset"],
        "capture_photo_id": row["capture_photo_id"],
        "updated_at": row["updated_at"],
    }


def _validate_vec_or_map(value, field):
    if isinstance(value, list):
        if len(value) != 3 or any(
            isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(float(v))
            for v in value
        ):
            raise ValueError(f"{field} must be a 3-number vector")
        return [float(v) for v in value]
    if isinstance(value, dict):
        return value
    raise ValueError(f"{field} must be a vector or object")


def upsert_camera_rig(path, session_id, caller, payload):
    _require_nonempty_str(session_id, "session_id")
    if not isinstance(payload, dict):
        raise ValueError("camera rig payload must be an object")

    now = int(time.time())
    with database(path) as db:
        existing = db.execute(
            """SELECT owner, fov, pos_json, rot_json, preset, capture_photo_id
               FROM camera_rigs WHERE session_id = ?""",
            (session_id,),
        ).fetchone()

        owner = existing["owner"] if existing is not None else caller

        if "fov" in payload and payload["fov"] is not None:
            raw_fov = payload["fov"]
            if isinstance(raw_fov, bool) or not isinstance(raw_fov, (int, float)):
                raise ValueError("fov must be numeric")
            fov = float(raw_fov)
            if not math.isfinite(fov) or fov <= 0.0 or fov >= 180.0:
                raise ValueError("fov must be between 0 and 180")
        else:
            fov = existing["fov"] if existing is not None else 65.0

        if "position" in payload and payload["position"] is not None:
            position = _validate_vec_or_map(payload["position"], "position")
        else:
            position = json.loads(existing["pos_json"]) if existing is not None else [0.0, 0.0, 0.0]

        if "rotation" in payload and payload["rotation"] is not None:
            rotation = _validate_vec_or_map(payload["rotation"], "rotation")
        else:
            rotation = json.loads(existing["rot_json"]) if existing is not None else [0.0, 0.0, 0.0]

        if "preset" in payload and payload["preset"] is not None:
            preset = _require_nonempty_str(payload["preset"], "preset")
        else:
            preset = existing["preset"] if existing is not None else "standard"

        if "capture_photo_id" in payload:
            cap_id = payload["capture_photo_id"]
            if cap_id is not None and not isinstance(cap_id, str):
                raise ValueError("capture_photo_id must be a string or null")
        else:
            cap_id = existing["capture_photo_id"] if existing is not None else None

        pos_json = json.dumps(position, separators=(",", ":"))
        rot_json = json.dumps(rotation, separators=(",", ":"))

        db.execute(
            """INSERT INTO camera_rigs(
                   session_id, owner, fov, pos_json, rot_json,
                   preset, capture_photo_id, updated_at)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?)
               ON CONFLICT(session_id) DO UPDATE SET
                   fov = excluded.fov,
                   pos_json = excluded.pos_json,
                   rot_json = excluded.rot_json,
                   preset = excluded.preset,
                   capture_photo_id = excluded.capture_photo_id,
                   updated_at = excluded.updated_at""",
            (session_id, owner, fov, pos_json, rot_json, preset, cap_id, now),
        )

    return {
        "session_id": session_id,
        "owner": owner,
        "fov": fov,
        "position": position,
        "rotation": rotation,
        "preset": preset,
        "capture_photo_id": cap_id,
        "updated_at": now,
    }


def list_mods(path):
    with database(path) as db:
        rows = db.execute(
            """SELECT id, title, author, version, entrypoint, content_sha256,
                      external_package_url, size_bytes, created_at
               FROM mods ORDER BY id ASC"""
        ).fetchall()
    return {"mods": [dict(row) for row in rows]}


def save_mod(path, caller, payload):
    if not isinstance(payload, dict):
        raise ValueError("mod payload must be an object")
    mod_id = _require_nonempty_str(payload.get("id"), "id")
    title = _require_nonempty_str(payload.get("title"), "title")
    author = (
        _require_nonempty_str(payload["author"], "author")
        if payload.get("author")
        else caller
    )
    version = _require_nonempty_str(payload.get("version"), "version")
    entrypoint = _require_nonempty_str(payload.get("entrypoint"), "entrypoint")
    pkg_b64 = _require_nonempty_str(payload.get("package_base64"), "package_base64")
    try:
        package_blob = base64.b64decode(pkg_b64, validate=True)
    except (binascii.Error, ValueError) as exc:
        raise ValueError("package_base64 must be valid base64") from exc

    if payload.get("content_sha256"):
        content_sha256 = _require_nonempty_str(payload["content_sha256"], "content_sha256")
    else:
        content_sha256 = hashlib.sha256(package_blob).hexdigest()

    raw_ext_url = payload.get("external_package_url")
    if raw_ext_url is not None and not isinstance(raw_ext_url, str):
        raise ValueError("external_package_url must be a string or null")
    external_url = raw_ext_url.strip() if isinstance(raw_ext_url, str) and raw_ext_url.strip() else None

    size_bytes = len(package_blob)
    created_at = int(time.time())
    with database(path) as db:
        db.execute(
            """INSERT OR REPLACE INTO mods(
                   id, title, author, version, entrypoint, content_sha256,
                   external_package_url, package_blob, size_bytes, created_at)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)""",
            (
                mod_id,
                title,
                author,
                version,
                entrypoint,
                content_sha256,
                external_url,
                package_blob,
                size_bytes,
                created_at,
            ),
        )
    return {
        "id": mod_id,
        "title": title,
        "author": author,
        "version": version,
        "entrypoint": entrypoint,
        "content_sha256": content_sha256,
        "external_package_url": external_url,
        "size_bytes": size_bytes,
        "created_at": created_at,
    }


def get_mod_package(path, mod_id):
    with database(path) as db:
        row = db.execute(
            "SELECT package_blob FROM mods WHERE id = ?",
            (mod_id,),
        ).fetchone()
    return bytes(row["package_blob"]) if row is not None else None


WALLET_OWNERS = {"alice", "bob"}


def _require_whole_int(value, field):
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{field} must be an integer")
    return value


def get_wallet(path, owner):
    _require_nonempty_str(owner, "owner")
    with database(path) as db:
        row = db.execute(
            "SELECT owner, balance, updated_at FROM wallets WHERE owner = ?",
            (owner,),
        ).fetchone()
    if row is None:
        return {"owner": owner, "balance": 0, "updated_at": 0}
    return {
        "owner": row["owner"],
        "balance": row["balance"],
        "updated_at": row["updated_at"],
    }


def list_entitlements(path, owner):
    _require_nonempty_str(owner, "owner")
    with database(path) as db:
        rows = db.execute(
            """SELECT sku_id, quantity, source, granted_at
               FROM player_entitlements
               WHERE owner = ?
               ORDER BY sku_id ASC""",
            (owner,),
        ).fetchall()
    return [
        {
            "sku_id": row["sku_id"],
            "quantity": row["quantity"],
            "source": row["source"],
            "granted_at": row["granted_at"],
        }
        for row in rows
    ]


def checkout_bundle(path, owner, payload, return_replayed=False):
    _require_nonempty_str(owner, "owner")
    if not isinstance(payload, dict):
        raise ValueError("checkout payload must be an object")

    raw_idem = payload.get("idempotency_key")
    if raw_idem is not None and not isinstance(raw_idem, str):
        raise ValueError("idempotency_key must be a string")
    idempotency_key = raw_idem.strip() if isinstance(raw_idem, str) and raw_idem.strip() else None

    with database(path) as db:
        if idempotency_key is not None:
            existing = db.execute(
                "SELECT response_json FROM checkout_idempotency WHERE idempotency_key = ?",
                (idempotency_key,),
            ).fetchone()
            if existing is not None:
                cached = json.loads(existing["response_json"])
                return (cached, True) if return_replayed else cached

        sku_id = _require_nonempty_str(payload.get("sku_id"), "sku_id")
        quantity = _require_whole_int(payload.get("quantity"), "quantity")
        if quantity <= 0:
            raise ValueError("quantity must be positive")
        unit_price = _require_whole_int(payload.get("unit_price"), "unit_price")
        if unit_price < 0:
            raise ValueError("unit_price must be non-negative")
        total_cost = _require_whole_int(payload.get("total_cost"), "total_cost")
        if total_cost < 0:
            raise ValueError("total_cost must be non-negative")

        wallet_row = db.execute(
            "SELECT balance FROM wallets WHERE owner = ?",
            (owner,),
        ).fetchone()
        if wallet_row is None or wallet_row["balance"] < total_cost:
            raise ValueError("insufficient wallet balance")

        now = int(time.time())
        new_balance = wallet_row["balance"] - total_cost
        order_id = uuid.uuid4().hex

        db.execute(
            "UPDATE wallets SET balance = ?, updated_at = ? WHERE owner = ?",
            (new_balance, now, owner),
        )
        db.execute(
            """INSERT INTO wallet_ledger(owner, delta, reason, reference_id, created_at)
               VALUES (?, ?, ?, ?, ?)""",
            (owner, -total_cost, f"checkout:{sku_id}", order_id, now),
        )
        db.execute(
            """INSERT INTO player_entitlements(owner, sku_id, quantity, source, granted_at)
               VALUES (?, ?, ?, 'store_checkout', ?)
               ON CONFLICT(owner, sku_id) DO UPDATE SET
                   quantity = player_entitlements.quantity + excluded.quantity,
                   source = excluded.source,
                   granted_at = excluded.granted_at""",
            (owner, sku_id, quantity, now),
        )

        result = {
            "order_id": order_id,
            "owner": owner,
            "sku_id": sku_id,
            "quantity": quantity,
            "unit_price": unit_price,
            "total_cost": total_cost,
            "remaining_balance": new_balance,
        }
        if idempotency_key is not None:
            db.execute(
                """INSERT INTO checkout_idempotency(
                       idempotency_key, owner, response_json, created_at)
                   VALUES (?, ?, ?, ?)""",
                (idempotency_key, owner, json.dumps(result, separators=(",", ":")), now),
            )

    return (result, False) if return_replayed else result


def gift_coins(path, sender, payload):
    _require_nonempty_str(sender, "sender")
    if not isinstance(payload, dict):
        raise ValueError("gift payload must be an object")

    recipient = _require_nonempty_str(payload.get("recipient"), "recipient")
    if recipient not in WALLET_OWNERS:
        raise ValueError("unknown recipient")

    amount = _require_whole_int(payload.get("amount"), "amount")
    if amount < 1 or amount > 100000:
        raise ValueError("amount must be between 1 and 100000")

    if payload.get("note") is not None and not isinstance(payload["note"], str):
        raise ValueError("note must be a string")

    now = int(time.time())
    transfer_id = uuid.uuid4().hex
    with database(path) as db:
        sender_row = db.execute(
            "SELECT balance FROM wallets WHERE owner=?", (sender,)
        ).fetchone()
        recipient_row = db.execute(
            "SELECT balance FROM wallets WHERE owner=?", (recipient,)
        ).fetchone()
        if sender_row is None or recipient_row is None:
            raise ValueError("wallet account not found")
        if sender_row["balance"] < amount:
            raise ValueError("insufficient wallet balance")

        sender_after = sender_row["balance"] - amount
        recipient_after = recipient_row["balance"] + amount

        db.execute(
            "UPDATE wallets SET balance=?, updated_at=? WHERE owner=?",
            (sender_after, now, sender),
        )
        db.execute(
            "UPDATE wallets SET balance=?, updated_at=? WHERE owner=?",
            (recipient_after, now, recipient),
        )
        db.execute(
            """INSERT INTO wallet_ledger(owner, delta, reason, reference_id, created_at)
               VALUES (?, ?, ?, ?, ?)""",
            (sender, -amount, "gift_sent", transfer_id, now),
        )
        db.execute(
            """INSERT INTO wallet_ledger(owner, delta, reason, reference_id, created_at)
               VALUES (?, ?, ?, ?, ?)""",
            (recipient, amount, "gift_received", transfer_id, now),
        )

    return {
        "transfer_id": transfer_id,
        "sender": sender,
        "recipient": recipient,
        "amount": amount,
        "sender_balance": sender_after,
    }


def redeem_store_receipt(path, owner, payload):
    _require_nonempty_str(owner, "owner")
    if not isinstance(payload, dict):
        raise ValueError("receipt payload must be an object")

    receipt_id = _require_nonempty_str(payload.get("receipt_id"), "receipt_id")
    sku_id = _require_nonempty_str(payload.get("sku_id"), "sku_id")
    quantity = _require_whole_int(payload.get("quantity"), "quantity")
    if quantity < 1 or quantity > 100:
        raise ValueError("quantity must be between 1 and 100")

    now = int(time.time())
    db = sqlite3.connect(path, timeout=10.0, isolation_level=None)
    db.row_factory = sqlite3.Row
    try:
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("BEGIN IMMEDIATE")
        db.execute(
            """INSERT INTO redeemed_receipts(receipt_id, owner, sku_id, quantity, redeemed_at)
               VALUES (?, ?, ?, ?, ?)""",
            (receipt_id, owner, sku_id, quantity, now),
        )
        db.execute(
            """INSERT INTO player_entitlements(owner, sku_id, quantity, source, granted_at)
               VALUES (?, ?, ?, 'dlc_receipt', ?)
               ON CONFLICT(owner, sku_id) DO UPDATE SET
                   quantity = player_entitlements.quantity + excluded.quantity,
                   source = excluded.source,
                   granted_at = excluded.granted_at""",
            (owner, sku_id, quantity, now),
        )
        db.execute("COMMIT")
    except Exception:
        if db.in_transaction:
            db.execute("ROLLBACK")
        raise
    finally:
        db.close()

    return {
        "receipt_id": receipt_id,
        "owner": owner,
        "sku_id": sku_id,
        "quantity": quantity,
        "source": "dlc_receipt",
    }


def list_save_slots(path, owner):
    _require_nonempty_str(owner, "owner")
    with database(path) as db:
        rows = db.execute(
            """SELECT slot, owner, build_number, state_bytes,
                      summary_hex, checksum_sha256, updated_at
               FROM save_slots
               WHERE owner = ?
               ORDER BY slot ASC""",
            (owner,),
        ).fetchall()
    return [
        {
            "slot": row["slot"],
            "owner": row["owner"],
            "build_number": row["build_number"],
            "state_bytes": row["state_bytes"],
            "summary_hex": row["summary_hex"],
            "checksum_sha256": row["checksum_sha256"],
            "updated_at": row["updated_at"],
        }
        for row in rows
    ]


def put_save_slot(path, owner, slot, payload):
    _require_nonempty_str(owner, "owner")
    _require_nonempty_str(slot, "slot")
    if not isinstance(payload, dict):
        raise ValueError("save slot payload must be an object")

    raw_b64 = _require_nonempty_str(payload.get("blob_b64"), "blob_b64")
    try:
        save_blob = base64.b64decode(raw_b64, validate=True)
    except (binascii.Error, ValueError) as exc:
        raise ValueError("blob_b64 must be valid base64") from exc

    if "build_number" in payload and payload["build_number"] is not None:
        build_number = _require_whole_int(payload["build_number"], "build_number")
        if build_number < 0:
            raise ValueError("build_number must be non-negative")
    else:
        build_number = 1

    if "state_bytes" in payload and payload["state_bytes"] is not None:
        state_bytes = _require_whole_int(payload["state_bytes"], "state_bytes")
        if state_bytes < 0:
            raise ValueError("state_bytes must be non-negative")
    else:
        state_bytes = len(save_blob)

    if "summary_hex" in payload and payload["summary_hex"] is not None:
        if not isinstance(payload["summary_hex"], str):
            raise ValueError("summary_hex must be a string")
        summary_hex = payload["summary_hex"]
    else:
        summary_hex = save_blob[:16].hex()

    if payload.get("checksum_sha256"):
        checksum_sha256 = _require_nonempty_str(
            payload["checksum_sha256"], "checksum_sha256"
        )
    else:
        checksum_sha256 = hashlib.sha256(save_blob).hexdigest()

    now = int(time.time())
    with database(path) as db:
        db.execute(
            """INSERT INTO save_slots(
                   owner, slot, build_number, state_bytes, summary_hex,
                   checksum_sha256, save_blob, updated_at)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?)
               ON CONFLICT(owner, slot) DO UPDATE SET
                   build_number = excluded.build_number,
                   state_bytes = excluded.state_bytes,
                   summary_hex = excluded.summary_hex,
                   checksum_sha256 = excluded.checksum_sha256,
                   save_blob = excluded.save_blob,
                   updated_at = excluded.updated_at""",
            (
                owner,
                slot,
                build_number,
                state_bytes,
                summary_hex,
                checksum_sha256,
                save_blob,
                now,
            ),
        )

    return {
        "slot": slot,
        "owner": owner,
        "build_number": build_number,
        "state_bytes": state_bytes,
        "summary_hex": summary_hex,
        "checksum_sha256": checksum_sha256,
        "updated_at": now,
    }


def get_save_slot_blob(path, owner, slot):
    with database(path) as db:
        row = db.execute(
            "SELECT save_blob FROM save_slots WHERE owner = ? AND slot = ?",
            (owner, slot),
        ).fetchone()
    return bytes(row["save_blob"]) if row is not None else None


def record_crash_dump(path, subject, payload):
    _require_nonempty_str(subject, "subject")
    if not isinstance(payload, dict):
        raise ValueError("crash payload must be an object")

    raw_build = payload.get("client_build")
    if raw_build is not None and not isinstance(raw_build, str):
        raise ValueError("client_build must be a string")
    client_build = (
        raw_build.strip()
        if isinstance(raw_build, str) and raw_build.strip()
        else "unknown"
    )

    raw_exc = payload.get("exception_code")
    if raw_exc is not None and not isinstance(raw_exc, str):
        raise ValueError("exception_code must be a string")
    exception_code = (
        raw_exc.strip()
        if isinstance(raw_exc, str) and raw_exc.strip()
        else "0x00000000"
    )

    environment = (
        payload["environment"]
        if payload.get("environment") is not None
        else {}
    )
    if not isinstance(environment, dict):
        raise ValueError("environment must be an object")

    breadcrumbs = (
        payload["breadcrumbs"]
        if payload.get("breadcrumbs") is not None
        else []
    )
    if not isinstance(breadcrumbs, (list, dict)):
        raise ValueError("breadcrumbs must be a list or object")

    if "stream_count" in payload and payload["stream_count"] is not None:
        stream_count = _require_whole_int(payload["stream_count"], "stream_count")
        if stream_count < 0:
            raise ValueError("stream_count must be non-negative")
    else:
        stream_count = 0

    raw_minidump = _require_nonempty_str(payload.get("minidump_b64"), "minidump_b64")
    try:
        minidump_blob = base64.b64decode(raw_minidump, validate=True)
    except (binascii.Error, ValueError) as exc:
        raise ValueError("minidump_b64 must be valid base64") from exc

    dump_id = uuid.uuid4().hex
    created_at = int(time.time())
    with database(path) as db:
        db.execute(
            """INSERT INTO crash_dumps(
                   id, subject, client_build, exception_code, environment_json,
                   breadcrumbs_json, stream_count, minidump_blob, created_at)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)""",
            (
                dump_id,
                subject,
                client_build,
                exception_code,
                json.dumps(environment, separators=(",", ":")),
                json.dumps(breadcrumbs, separators=(",", ":")),
                stream_count,
                minidump_blob,
                created_at,
            ),
        )

    return {
        "id": dump_id,
        "subject": subject,
        "client_build": client_build,
        "exception_code": exception_code,
        "stream_count": stream_count,
        "created_at": created_at,
    }


def list_crash_dumps(path, client_build=None):
    with database(path) as db:
        if client_build:
            rows = db.execute(
                """SELECT id, subject, client_build, exception_code, stream_count, created_at
                   FROM crash_dumps
                   WHERE client_build = ?
                   ORDER BY created_at DESC, rowid DESC
                   LIMIT 100""",
                (client_build,),
            ).fetchall()
        else:
            rows = db.execute(
                """SELECT id, subject, client_build, exception_code, stream_count, created_at
                   FROM crash_dumps
                   ORDER BY created_at DESC, rowid DESC
                   LIMIT 100"""
            ).fetchall()
    return [
        {
            "id": row["id"],
            "subject": row["subject"],
            "client_build": row["client_build"],
            "exception_code": row["exception_code"],
            "stream_count": row["stream_count"],
            "created_at": row["created_at"],
        }
        for row in rows
    ]


def get_crash_dump(path, dump_id):
    with database(path) as db:
        row = db.execute(
            """SELECT id, subject, client_build, exception_code, environment_json,
                      breadcrumbs_json, stream_count,
                      LENGTH(minidump_blob) AS minidump_bytes, created_at
               FROM crash_dumps
               WHERE id = ?""",
            (dump_id,),
        ).fetchone()
    if row is None:
        return None
    return {
        "id": row["id"],
        "subject": row["subject"],
        "client_build": row["client_build"],
        "exception_code": row["exception_code"],
        "environment": json.loads(row["environment_json"]),
        "breadcrumbs": json.loads(row["breadcrumbs_json"]),
        "stream_count": row["stream_count"],
        "minidump_bytes": row["minidump_bytes"],
        "created_at": row["created_at"],
    }


def get_crash_minidump(path, dump_id):
    with database(path) as db:
        row = db.execute(
            "SELECT minidump_blob FROM crash_dumps WHERE id = ?",
            (dump_id,),
        ).fetchone()
    return bytes(row["minidump_blob"]) if row is not None else None


def create_matchmaking_ticket(path, owner, payload):
    _require_nonempty_str(owner, "owner")
    if not isinstance(payload, dict):
        raise ValueError("matchmaking payload must be an object")

    region = _require_nonempty_str(payload.get("region"), "region")
    playlist = _require_nonempty_str(payload.get("playlist"), "playlist")
    raw_role = payload.get("role")
    if raw_role is not None and not isinstance(raw_role, str):
        raise ValueError("role must be a string")
    role = (
        raw_role.strip()
        if isinstance(raw_role, str) and raw_role.strip()
        else "player"
    )

    now = int(time.time())
    tid = (
        _require_nonempty_str(payload["ticket_id"], "ticket_id")
        if payload.get("ticket_id")
        else uuid.uuid4().hex
    )
    expires_at = (
        _require_whole_int(payload["expires_at"], "expires_at")
        if payload.get("expires_at") is not None
        else now + 300
    )
    ticket_token = (
        _require_nonempty_str(payload["ticket_token"], "ticket_token")
        if payload.get("ticket_token")
        else f"mm_{uuid.uuid4().hex}"
    )
    udp_endpoint = (
        _require_nonempty_str(payload["udp_endpoint"], "udp_endpoint")
        if payload.get("udp_endpoint")
        else os.environ.get("CAMERA_UDP_ENDPOINT", "127.0.0.1:7777")
    )

    with database(path) as db:
        db.execute(
            """INSERT INTO matchmaking_tickets(
                   id, owner, region, playlist, role, status,
                   ticket_token, expires_at, created_at)
               VALUES (?, ?, ?, ?, ?, 'queued', ?, ?, ?)""",
            (tid, owner, region, playlist, role, ticket_token, expires_at, now),
        )

    return {
        "ticket_id": tid,
        "owner": owner,
        "region": region,
        "playlist": playlist,
        "role": role,
        "status": "queued",
        "expires_at": expires_at,
        "ticket_token": ticket_token,
        "udp_endpoint": udp_endpoint,
    }


def get_matchmaking_ticket(path, owner, ticket_id):
    with database(path) as db:
        row = db.execute(
            """SELECT id, owner, region, playlist, role, status,
                      ticket_token, expires_at, created_at
               FROM matchmaking_tickets
               WHERE id = ? AND owner = ?""",
            (ticket_id, owner),
        ).fetchone()
    if row is None:
        return None
    return {
        "ticket_id": row["id"],
        "owner": row["owner"],
        "region": row["region"],
        "playlist": row["playlist"],
        "role": row["role"],
        "status": row["status"],
        "expires_at": row["expires_at"],
        "ticket_token": row["ticket_token"],
        "created_at": row["created_at"],
        "udp_endpoint": os.environ.get("CAMERA_UDP_ENDPOINT", "127.0.0.1:7777"),
    }


def get_queue_stats(path, sort_by=None):
    order_col = {"queued": "queued", "region": "region", "playlist": "playlist"}.get(
        sort_by or "queued"
    )
    if order_col is None:
        raise ValueError("unsupported sort_by column")

    with database(path) as db:
        rows = db.execute(
            f"SELECT region, playlist, COUNT(*) AS queued "
            f"FROM matchmaking_tickets WHERE status='queued' "
            f"GROUP BY region, playlist "
            f"ORDER BY {order_col} DESC, region ASC, playlist ASC"
        ).fetchall()
    return [
        {
            "region": row["region"],
            "playlist": row["playlist"],
            "queued": row["queued"],
        }
        for row in rows
    ]


def record_anticheat_heartbeat(path, owner, payload):
    _require_nonempty_str(owner, "owner")
    if not isinstance(payload, dict):
        raise ValueError("heartbeat payload must be an object")

    session_id = _require_nonempty_str(payload.get("session_id"), "session_id")
    client_build = _require_nonempty_str(payload.get("client_build"), "client_build")
    module_digest = _require_nonempty_str(payload.get("module_digest"), "module_digest")
    integrity_status = _require_nonempty_str(
        payload.get("integrity_status"), "integrity_status"
    )
    now = int(time.time())

    with database(path) as db:
        db.execute(
            """INSERT INTO anticheat_heartbeats(
                   owner, session_id, client_build, module_digest,
                   integrity_status, updated_at)
               VALUES (?, ?, ?, ?, ?, ?)
               ON CONFLICT(owner) DO UPDATE SET
                   session_id = excluded.session_id,
                   client_build = excluded.client_build,
                   module_digest = excluded.module_digest,
                   integrity_status = excluded.integrity_status,
                   updated_at = excluded.updated_at""",
            (owner, session_id, client_build, module_digest, integrity_status, now),
        )

    return {
        "owner": owner,
        "session_id": session_id,
        "integrity_status": integrity_status,
        "updated_at": now,
    }


def process_partner_webhook(path, partner, payload):
    partner = _require_nonempty_str(partner, "partner")
    if not isinstance(payload, dict):
        raise ValueError("webhook payload must be an object")

    event_id = _require_nonempty_str(payload.get("event_id"), "event_id")
    event_type = _require_nonempty_str(payload.get("event_type"), "event_type")

    raw_target = payload.get("target_subject")
    if raw_target is not None and not isinstance(raw_target, str):
        raise ValueError("target_subject must be a string")
    target_subject = (
        raw_target.strip()
        if isinstance(raw_target, str) and raw_target.strip()
        else None
    )

    now = int(time.time())
    payload_json = json.dumps(payload, separators=(",", ":"))

    with database(path) as db:
        if event_type == "entitlement_grant":
            if target_subject not in WALLET_OWNERS:
                raise ValueError("target_subject must be a valid player")
            sku_id = _require_nonempty_str(payload.get("sku_id"), "sku_id")
            if "quantity" in payload and payload["quantity"] is not None:
                quantity = _require_whole_int(payload["quantity"], "quantity")
            else:
                quantity = 1
            if quantity < 1 or quantity > 1000:
                raise ValueError("quantity must be between 1 and 1000")
            db.execute(
                """INSERT INTO player_entitlements(
                       owner, sku_id, quantity, source, granted_at)
                   VALUES (?, ?, ?, ?, ?)
                   ON CONFLICT(owner, sku_id) DO UPDATE SET
                       quantity = player_entitlements.quantity + excluded.quantity,
                       source = excluded.source,
                       granted_at = excluded.granted_at""",
                (target_subject, sku_id, quantity, f"webhook:{partner}", now),
            )
        elif event_type == "currency_drop":
            if target_subject not in WALLET_OWNERS:
                raise ValueError("target_subject must be a valid player")
            amount = _require_whole_int(payload.get("amount"), "amount")
            if amount < 1 or amount > 10000:
                raise ValueError("amount must be between 1 and 10000")
            db.execute(
                "UPDATE wallets SET balance = balance + ?, updated_at = ? WHERE owner = ?",
                (amount, now, target_subject),
            )
            db.execute(
                """INSERT INTO wallet_ledger(owner, delta, reason, reference_id, created_at)
                   VALUES (?, ?, ?, ?, ?)""",
                (target_subject, amount, f"webhook:{partner}", event_id, now),
            )

        db.execute(
            """INSERT OR REPLACE INTO webhook_events(
                   id, partner, event_type, target_subject, payload_json, processed_at)
               VALUES (?, ?, ?, ?, ?, ?)""",
            (event_id, partner, event_type, target_subject, payload_json, now),
        )

    return {
        "event_id": event_id,
        "partner": partner,
        "event_type": event_type,
        "processed": True,
    }

