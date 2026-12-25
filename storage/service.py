import os
import sqlite3

from flask import Flask, Response, abort, jsonify, request

import catalog

PHOTO_SUBJECTS = {"alice", "bob"}
GAME_SUBJECTS = {"alice", "bob", "anonymous"}
WEBHOOK_SUBJECT = "studio_webhook"

app = Flask(__name__)
app.config["MAX_CONTENT_LENGTH"] = 25 * 1024 * 1024
DB = os.environ.get("CAMERA_CATALOG_DB", "/media/catalog/media.db")
if DB == ":memory:" or os.path.isdir(os.path.dirname(DB) or "."):
    catalog.initialize(DB)


def _authenticated_subject():
    subj = request.headers.get("X-Subject")
    if subj not in PHOTO_SUBJECTS:
        abort(403)
    return subj


def _json_body():
    payload = request.get_json(silent=True)
    if payload is None:
        raise ValueError("expected json request body")
    return payload


@app.errorhandler(ValueError)
def handle_value_error(exc):
    return jsonify({"error": str(exc)}), 400


@app.before_request
def require_subject():
    subj = request.headers.get("X-Subject")
    if request.path.startswith("/webhooks/"):
        if subj != WEBHOOK_SUBJECT:
            abort(403)
    elif request.path in {"/photos", "/saves"} or request.path.startswith(
        ("/photos/", "/economy/", "/saves/", "/anticheat/")
    ):
        if subj not in PHOTO_SUBJECTS:
            abort(403)
    elif subj not in GAME_SUBJECTS:
        abort(403)


@app.route("/photos", methods=["GET", "POST"])
def collection():
    owner = request.headers["X-Subject"]
    if request.method == "POST":
        return jsonify(catalog.save(DB, owner, request.get_json())), 201
    return jsonify(catalog.listing(DB, owner))


@app.route("/photos/<photo>", methods=["GET", "DELETE"])
@app.get("/photos/<photo>/content")
def member(photo):
    owner = request.headers["X-Subject"]
    if request.method == "DELETE":
        if not catalog.remove(DB, owner, photo):
            abort(404)
        return "", 204
    content = request.path.endswith("/content")
    value = catalog.lookup(DB, owner, photo, content)
    if value is None:
        abort(404)
    return Response(value, mimetype="image/jpeg") if content else jsonify(value)


@app.route("/telemetry", methods=["GET", "POST"])
def telemetry_collection():
    subject = request.headers["X-Subject"]
    if request.method == "POST":
        return jsonify(catalog.record_telemetry(DB, subject, _json_body())), 202
    raw_limit = request.args.get("limit", "100")
    try:
        limit = int(raw_limit)
    except ValueError as exc:
        raise ValueError("limit must be an integer") from exc
    return jsonify(
        catalog.list_telemetry(
            DB,
            event_type=request.args.get("event_type"),
            subject=request.args.get("subject"),
            limit=limit,
        )
    )


@app.route("/achievements", methods=["GET", "POST"])
def achievements_collection():
    if request.method == "POST":
        owner = _authenticated_subject()
        updated = catalog.upsert_achievement(DB, owner, _json_body())
        if updated is None:
            return jsonify({"error": "achievement not found"}), 404
        return jsonify(updated)
    owner = request.headers["X-Subject"]
    return jsonify(catalog.get_achievements(DB, owner))


@app.route("/motd", methods=["GET", "POST"])
def motd_entry():
    if request.method == "POST":
        owner = _authenticated_subject()
        return jsonify(catalog.update_motd(DB, owner, _json_body()))
    return jsonify(catalog.get_motd(DB))


@app.get("/title-storage/<revision>")
def title_storage_revision(revision):
    return jsonify(catalog.list_title_storage(DB, revision))


@app.route("/title-storage/<revision>/<key>", methods=["GET", "POST"])
def title_storage_item(revision, key):
    if request.method == "POST":
        owner = _authenticated_subject()
        return jsonify(catalog.put_title_storage(DB, revision, key, owner, _json_body()))
    entry = catalog.get_title_storage(DB, revision, key)
    if entry is None:
        return jsonify({"error": "title storage entry not found"}), 404
    return jsonify(entry)


@app.route("/camera/rig/<session_id>", methods=["GET", "POST"])
def camera_rig_item(session_id):
    if request.method == "POST":
        caller = request.headers["X-Subject"]
        return jsonify(catalog.upsert_camera_rig(DB, session_id, caller, _json_body()))
    rig = catalog.get_camera_rig(DB, session_id)
    if rig is None:
        return jsonify({"error": "camera rig not found"}), 404
    return jsonify(rig)


@app.route("/mods", methods=["GET", "POST"])
def mods_collection():
    if request.method == "POST":
        caller = _authenticated_subject()
        return jsonify(catalog.save_mod(DB, caller, _json_body())), 201
    return jsonify(catalog.list_mods(DB))


@app.get("/mods/<mod_id>/package")
def mod_package(mod_id):
    blob = catalog.get_mod_package(DB, mod_id)
    if blob is None:
        return jsonify({"error": "mod not found"}), 404
    return Response(blob, mimetype="application/octet-stream")


@app.get("/economy/wallet")
def economy_wallet():
    owner = _authenticated_subject()
    return jsonify(catalog.get_wallet(DB, owner))


@app.get("/economy/entitlements")
def economy_entitlements():
    owner = _authenticated_subject()
    return jsonify(catalog.list_entitlements(DB, owner))


@app.post("/economy/checkout")
def economy_checkout():
    owner = _authenticated_subject()
    body = _json_body()
    if (
        isinstance(body, dict)
        and not body.get("idempotency_key")
        and request.headers.get("Idempotency-Key")
    ):
        body = dict(body, idempotency_key=request.headers["Idempotency-Key"])
    result, replayed = catalog.checkout_bundle(
        DB, owner, body, return_replayed=True
    )
    return jsonify(result), (200 if replayed else 201)


@app.post("/economy/gift")
def economy_gift():
    sender = _authenticated_subject()
    return jsonify(catalog.gift_coins(DB, sender, _json_body()))


@app.post("/economy/redeem-receipt")
def economy_redeem_receipt():
    owner = _authenticated_subject()
    try:
        result = catalog.redeem_store_receipt(DB, owner, _json_body())
    except sqlite3.IntegrityError:
        return jsonify({"error": "receipt already redeemed"}), 409
    return jsonify(result), 201


@app.get("/saves")
def saves_collection():
    owner = _authenticated_subject()
    return jsonify(catalog.list_save_slots(DB, owner))


@app.route("/saves/<slot>", methods=["GET", "POST"])
def saves_member(slot):
    owner = _authenticated_subject()
    if request.method == "POST":
        return jsonify(catalog.put_save_slot(DB, owner, slot, _json_body())), 201
    blob = catalog.get_save_slot_blob(DB, owner, slot)
    if blob is None:
        return jsonify({"error": "save slot not found"}), 404
    return Response(blob, mimetype="application/octet-stream")


@app.route("/crashes", methods=["GET", "POST"])
def crashes_collection():
    if request.method == "POST":
        subject = request.headers["X-Subject"]
        return jsonify(catalog.record_crash_dump(DB, subject, _json_body())), 201
    _authenticated_subject()
    return jsonify(
        catalog.list_crash_dumps(DB, client_build=request.args.get("client_build"))
    )


@app.get("/crashes/<dump_id>")
def crash_member(dump_id):
    _authenticated_subject()
    entry = catalog.get_crash_dump(DB, dump_id)
    if entry is None:
        return jsonify({"error": "crash dump not found"}), 404
    return jsonify(entry)


@app.get("/crashes/<dump_id>/minidump")
def crash_minidump(dump_id):
    _authenticated_subject()
    blob = catalog.get_crash_minidump(DB, dump_id)
    if blob is None:
        return jsonify({"error": "crash dump not found"}), 404
    return Response(blob, mimetype="application/octet-stream")


@app.post("/matchmaking/tickets")
def matchmaking_tickets_create():
    owner = _authenticated_subject()
    return jsonify(catalog.create_matchmaking_ticket(DB, owner, _json_body())), 201


@app.get("/matchmaking/tickets/<ticket_id>")
def matchmaking_ticket_member(ticket_id):
    owner = _authenticated_subject()
    ticket = catalog.get_matchmaking_ticket(DB, owner, ticket_id)
    if ticket is None:
        return jsonify({"error": "matchmaking ticket not found"}), 404
    return jsonify(ticket)


@app.get("/matchmaking/queue-stats")
def matchmaking_queue_stats():
    return jsonify(catalog.get_queue_stats(DB, sort_by=request.args.get("sort_by")))


@app.post("/anticheat/heartbeat")
def anticheat_heartbeat():
    owner = _authenticated_subject()
    return jsonify(catalog.record_anticheat_heartbeat(DB, owner, _json_body()))


@app.post("/webhooks/<partner>")
def partner_webhook(partner):
    return jsonify(catalog.process_partner_webhook(DB, partner, _json_body())), 202

