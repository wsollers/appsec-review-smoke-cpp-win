"""Loopback development issuer: studio sign-in, device sessions, and account linking."""
import base64
import hashlib
import hmac
import json
import os
import re
import secrets
import time
from pathlib import Path
from urllib.parse import urlencode

import jwt
from cryptography.hazmat.primitives.asymmetric import rsa
from flask import Flask, abort, jsonify, redirect, render_template_string, request

ORIGIN = "http://127.0.0.1:8784"
ISS = ORIGIN + "/oidc"
CLIENT = "camera-web"
CALLBACK = ORIGIN + "/callback"
SCOPE = "openid photos"
SCOPES = {"openid photos", "openid photos studio"}
REDIRECT_PREFIXES = ("http://127.0.0.1:8784", "http://127.0.0.1:8785")
USERS = ("alice", "bob")
SESSION_TTL = 31536000
PROVIDERS = [
    {
        "id": "twitch",
        "name": "Twitch",
        "authorization_endpoint": "https://id.twitch.tv/oauth2/authorize",
        "scopes": ["user:read:email"],
    },
    {
        "id": "google",
        "name": "Google",
        "authorization_endpoint": "https://accounts.google.com/o/oauth2/v2/auth",
        "scopes": ["openid", "profile", "email"],
    },
    {
        "id": "xbox",
        "name": "Microsoft Xbox Live",
        "authorization_endpoint": "https://login.live.com/oauth20_authorize.srf",
        "scopes": ["XboxLive.signin", "XboxLive.offline_access"],
    },
]
PROVIDER_IDS = {item["id"] for item in PROVIDERS}

IDENTITY_RUN_DIR = Path(os.environ.get("IDENTITY_RUN_DIR", "/run/identity"))
IDENTITY_RUN_DIR.mkdir(parents=True, exist_ok=True)

app = Flask(__name__)
app.config["MAX_CONTENT_LENGTH"] = 16384
key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
codes, tokens = {}, {}
os.umask(0o077)
credentials = {sub: secrets.token_urlsafe(24) for sub in USERS}
for sub, password in credentials.items():
    (IDENTITY_RUN_DIR / sub).write_text(password, encoding="utf-8")


def valid_redirect_uri(uri):
    return isinstance(uri, str) and any(uri.startswith(p) for p in REDIRECT_PREFIXES)


def request_data():
    if request.is_json:
        body = request.get_json(silent=True)
        return body if isinstance(body, dict) else {}
    return request.form


def load_store(name):
    path = IDENTITY_RUN_DIR / name
    if not path.exists():
        return {}
    return json.loads(path.read_text(encoding="utf-8"))


def save_store(name, data):
    IDENTITY_RUN_DIR.mkdir(parents=True, exist_ok=True)
    path = IDENTITY_RUN_DIR / name
    tmp = IDENTITY_RUN_DIR / f".{name}.{os.getpid()}.tmp"
    tmp.write_text(json.dumps(data, indent=2), encoding="utf-8")
    tmp.replace(path)


def prune(store):
    now = time.time()
    for k in [k for k, v in store.items() if v["exp"] <= now]:
        del store[k]


def load_sessions():
    sessions = load_store("sessions.json")
    now = time.time()
    expired = [k for k, v in sessions.items() if v.get("exp", 0) <= now]
    if expired:
        for k in expired:
            del sessions[k]
        save_store("sessions.json", sessions)
    return sessions


def enroll_device(sub, device_name, now):
    sessions = load_sessions()
    if len(sessions) >= 256:
        abort(429)
    dt = secrets.token_urlsafe(32)
    sessions[dt] = {
        "sub": sub,
        "device_name": device_name,
        "created_at": now,
        "exp": now + SESSION_TTL,
    }
    save_store("sessions.json", sessions)
    return dt


def bearer_row():
    header = request.headers.get("Authorization", "")
    if not header.startswith("Bearer "):
        return None
    prune(tokens)
    return tokens.get(header[7:].strip())


@app.get("/oidc/.well-known/openid-configuration")
def discovery():
    return jsonify(
        issuer=ISS,
        authorization_endpoint=ISS + "/authorize",
        token_endpoint=ISS + "/token",
        jwks_uri=ISS + "/keys",
        session_endpoint=ISS + "/session",
        social_providers_endpoint=ISS + "/providers",
        account_link_endpoint=ISS + "/link",
        response_types_supported=["code"],
        subject_types_supported=["public"],
        id_token_signing_alg_values_supported=["RS256"],
        grant_types_supported=["authorization_code"],
        token_endpoint_auth_methods_supported=["none"],
        scopes_supported=["openid", "photos", "studio"],
        code_challenge_methods_supported=["S256"],
    )


@app.get("/oidc/keys")
def keys():
    jwk = json.loads(jwt.algorithms.RSAAlgorithm.to_jwk(key.public_key()))
    return jsonify(keys=[dict(jwk, kid="local", use="sig", alg="RS256")])


@app.route("/oidc/authorize", methods=["GET", "POST"])
def authorize():
    form = request.args if request.method == "GET" else request.form
    redirect_uri = form.get("redirect_uri", "")
    scope = form.get("scope", "")
    if (
        form.get("client_id") != CLIENT
        or form.get("response_type") != "code"
        or form.get("code_challenge_method") != "S256"
        or not valid_redirect_uri(redirect_uri)
        or scope not in SCOPES
    ):
        abort(400)
    if not all(re.fullmatch(r"[a-zA-Z0-9_-]{20,128}", form.get(k, "")) for k in ("nonce", "state")):
        abort(400)
    if not re.fullmatch(r"[a-zA-Z0-9_-]{43}", form.get("code_challenge", "")):
        abort(400)
    remember = str(form.get("remember", "")).lower() in {"1", "on", "true"}
    if request.method == "GET":
        fields = {
            k: form[k]
            for k in (
                "client_id",
                "redirect_uri",
                "scope",
                "response_type",
                "code_challenge_method",
                "nonce",
                "state",
                "code_challenge",
            )
        }
        return render_template_string(
            """<!doctype html><title>Camera sign-in</title>
        <form action="/oidc/authorize" method="post"><h1>Local camera account</h1>
        {% for k,v in fields.items() %}<input type="hidden" name="{{ k }}" value="{{ v }}">{% endfor %}
        <label>Account <select name="user"><option>alice</option><option>bob</option></select></label>
        <label>Password <input type="password" name="password" required></label>
        <label><input type="checkbox" name="remember" value="1"{% if remember %} checked{% endif %}> Remember this device</label>
        <button>Sign in</button></form>""",
            fields=fields,
            remember=remember,
        )
    sub = form.get("user")
    if (
        request.headers.get("Origin") not in REDIRECT_PREFIXES
        or sub not in USERS
        or not hmac.compare_digest(credentials[sub].encode(), form.get("password", "").encode())
    ):
        abort(403)
    prune(codes)
    if len(codes) >= 128:
        abort(429)
    code = secrets.token_urlsafe(32)
    codes[code] = {
        "sub": sub,
        "nonce": form["nonce"],
        "challenge": form["code_challenge"],
        "scope": scope,
        "remember": remember,
        "exp": time.time() + 60,
    }
    return redirect(redirect_uri + "?" + urlencode({"code": code, "state": form["state"]}), code=303)


@app.post("/oidc/token")
def exchange():
    f = request.form
    if (
        f.get("grant_type") != "authorization_code"
        or f.get("client_id") != CLIENT
        or not valid_redirect_uri(f.get("redirect_uri", ""))
    ):
        return jsonify(error="invalid_request"), 400
    verifier = f.get("code_verifier", "")
    if not re.fullmatch(r"[a-zA-Z0-9._~-]{43,128}", verifier):
        return jsonify(error="invalid_grant"), 400
    prune(codes)
    row = codes.get(f.get("code"))
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).decode().rstrip("=")
    if not row or not hmac.compare_digest(row["challenge"], challenge):
        return jsonify(error="invalid_grant"), 400
    prune(tokens)
    if len(tokens) >= 256:
        abort(429)
    del codes[f["code"]]
    now = int(time.time())
    access = secrets.token_urlsafe(32)
    tokens[access] = {
        "iss": ISS,
        "aud": "camera-api",
        "sub": row["sub"],
        "scope": "photos",
        "token_type": "Bearer",
        "exp": now + 600,
    }
    signed = jwt.encode(
        {
            "iss": ISS,
            "aud": CLIENT,
            "sub": row["sub"],
            "nonce": row["nonce"],
            "iat": now,
            "exp": now + 600,
        },
        key,
        algorithm="RS256",
        headers={"kid": "local"},
    )
    payload = {
        "token_type": "Bearer",
        "expires_in": 600,
        "scope": row.get("scope", SCOPE),
        "access_token": access,
        "id_token": signed,
    }
    if row.get("remember"):
        device_name = str(f.get("device_name") or "companion-web").strip()[:128] or "companion-web"
        payload["device_token"] = enroll_device(row["sub"], device_name, now)
    return jsonify(payload)


@app.route("/oidc/session", methods=["POST", "DELETE"])
def device_session():
    data = request_data()
    if request.method == "DELETE":
        dt = str(data.get("device_token") or request.args.get("device_token") or "").strip()
        if not dt:
            return jsonify(error="invalid_request"), 400
        sessions = load_store("sessions.json")
        if dt in sessions:
            del sessions[dt]
            save_store("sessions.json", sessions)
        return jsonify(revoked=True)

    caller = bearer_row()
    if caller:
        now = int(time.time())
        device_name = str(data.get("device_name") or "companion-web").strip()[:128] or "companion-web"
        dt = enroll_device(caller["sub"], device_name, now)
        return jsonify(sub=caller["sub"], device_token=dt, expires_in=SESSION_TTL)

    dt = str(data.get("device_token") or "").strip()
    sessions = load_sessions()
    session_row = sessions.get(dt)
    if not dt or not session_row:
        return jsonify(error="invalid_session"), 401
    prune(tokens)
    if len(tokens) >= 256:
        abort(429)
    now = int(time.time())
    sub = session_row["sub"]
    access = secrets.token_urlsafe(32)
    tokens[access] = {
        "iss": ISS,
        "aud": "camera-api",
        "sub": sub,
        "scope": "photos",
        "token_type": "Bearer",
        "exp": now + 600,
    }
    claims = {"iss": ISS, "aud": CLIENT, "sub": sub, "iat": now, "exp": now + 600}
    if data.get("nonce"):
        claims["nonce"] = str(data["nonce"])
    signed = jwt.encode(claims, key, algorithm="RS256", headers={"kid": "local"})
    return jsonify(
        token_type="Bearer",
        expires_in=600,
        scope=SCOPE,
        sub=sub,
        access_token=access,
        id_token=signed,
        device_token=dt,
    )


@app.get("/oidc/providers")
def social_providers():
    return jsonify(providers=PROVIDERS)


@app.route("/oidc/link", methods=["GET", "POST", "DELETE"])
def account_link():
    caller = bearer_row()
    if not caller:
        return jsonify(error="invalid_token"), 401
    sub = caller["sub"]
    links = load_store("links.json")

    if request.method == "GET":
        return jsonify(sub=sub, linked_accounts=links.get(sub, []))

    data = request_data()
    if request.method == "DELETE":
        provider = str(request.args.get("provider") or data.get("provider") or "").strip().lower()
        if provider not in PROVIDER_IDS:
            return jsonify(error="invalid_request"), 400
        links[sub] = [item for item in links.get(sub, []) if item.get("provider") != provider]
        save_store("links.json", links)
        return jsonify(sub=sub, linked_accounts=links[sub])

    provider = str(data.get("provider") or "").strip().lower()
    external_id = str(data.get("external_id") or "").strip()
    handle = str(data.get("handle") or "").strip() or external_id
    _provider_token = data.get("provider_token")
    if provider not in PROVIDER_IDS or not external_id or len(external_id) > 128 or len(handle) > 128:
        return jsonify(error="invalid_request"), 400

    for user_sub in list(links.keys()):
        links[user_sub] = [
            item
            for item in links.get(user_sub, [])
            if not (
                (item.get("provider") == provider and item.get("external_id") == external_id)
                or (user_sub == sub and item.get("provider") == provider)
            )
        ]
    links.setdefault(sub, []).append(
        {
            "provider": provider,
            "external_id": external_id,
            "handle": handle,
            "linked_at": int(time.time()),
        }
    )
    save_store("links.json", links)
    return jsonify(sub=sub, linked_accounts=links[sub])


@app.post("/internal/introspect")
def introspect():
    if request.remote_addr != "127.0.0.1":
        abort(403)
    prune(tokens)
    row = tokens.get(request.form.get("token"))
    if not row:
        return jsonify(active=False)
    links = load_store("links.json")
    linked_providers = [item["provider"] for item in links.get(row["sub"], [])]
    return jsonify(active=True, linked_providers=linked_providers, **row)
