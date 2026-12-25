"""Unit tests for the local OIDC identity, device session, and account link service."""
import base64
import hashlib
import importlib
import json
import os
import secrets
import sys
import tempfile
import unittest
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import jwt

PROJECT_ROOT = Path(__file__).resolve().parents[1]
APP_DIR = PROJECT_ROOT / "app"
if str(APP_DIR) not in sys.path:
    sys.path.insert(0, str(APP_DIR))


def _pkce_pair():
    verifier = secrets.token_urlsafe(32)
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).decode().rstrip("=")
    return verifier, challenge


class IdentityServiceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._prev_run_dir = os.environ.get("IDENTITY_RUN_DIR")
        cls._tmp = tempfile.TemporaryDirectory()
        os.environ["IDENTITY_RUN_DIR"] = cls._tmp.name
        cls.identity = importlib.import_module("identity")
        cls.identity = importlib.reload(cls.identity)

    @classmethod
    def tearDownClass(cls):
        if cls._prev_run_dir is None:
            os.environ.pop("IDENTITY_RUN_DIR", None)
        else:
            os.environ["IDENTITY_RUN_DIR"] = cls._prev_run_dir
        cls._tmp.cleanup()

    def setUp(self):
        self.identity.codes.clear()
        self.identity.tokens.clear()
        for name in ("sessions.json", "links.json"):
            path = self.identity.IDENTITY_RUN_DIR / name
            if path.exists():
                path.unlink()
        self.client = self.identity.app.test_client()

    def _sign_in(self, user="alice", scope="openid photos", redirect_uri="http://127.0.0.1:8784/callback", remember=None):
        verifier, challenge = _pkce_pair()
        state = secrets.token_urlsafe(24)
        nonce = secrets.token_urlsafe(24)
        password = (self.identity.IDENTITY_RUN_DIR / user).read_text(encoding="utf-8")

        form = {
            "client_id": "camera-web",
            "redirect_uri": redirect_uri,
            "scope": scope,
            "response_type": "code",
            "code_challenge_method": "S256",
            "code_challenge": challenge,
            "state": state,
            "nonce": nonce,
            "user": user,
            "password": password,
        }
        if remember is not None:
            form["remember"] = remember

        auth_res = self.client.post(
            "/oidc/authorize",
            data=form,
            headers={"Origin": "http://127.0.0.1:8784"},
        )
        self.assertEqual(auth_res.status_code, 303)
        parsed = urlparse(auth_res.headers["Location"])
        params = parse_qs(parsed.query)
        self.assertEqual(params["state"], [state])
        code = params["code"][0]

        tok_res = self.client.post(
            "/oidc/token",
            data={
                "grant_type": "authorization_code",
                "client_id": "camera-web",
                "redirect_uri": redirect_uri,
                "code": code,
                "code_verifier": verifier,
            },
        )
        self.assertEqual(tok_res.status_code, 200)
        return tok_res.get_json(), nonce

    def test_discovery_and_authorize_form(self):
        disc = self.client.get("/oidc/.well-known/openid-configuration")
        self.assertEqual(disc.status_code, 200)
        meta = disc.get_json()
        self.assertEqual(meta["issuer"], "http://127.0.0.1:8784/oidc")
        self.assertEqual(meta["session_endpoint"], "http://127.0.0.1:8784/oidc/session")
        self.assertEqual(meta["social_providers_endpoint"], "http://127.0.0.1:8784/oidc/providers")
        self.assertEqual(meta["account_link_endpoint"], "http://127.0.0.1:8784/oidc/link")
        self.assertEqual(meta["scopes_supported"], ["openid", "photos", "studio"])

        _, challenge = _pkce_pair()
        page = self.client.get(
            "/oidc/authorize",
            query_string={
                "client_id": "camera-web",
                "redirect_uri": "http://127.0.0.1:8784/callback",
                "scope": "openid photos",
                "response_type": "code",
                "code_challenge_method": "S256",
                "code_challenge": challenge,
                "state": secrets.token_urlsafe(24),
                "nonce": secrets.token_urlsafe(24),
                "remember": "1",
            },
        )
        self.assertEqual(page.status_code, 200)
        html = page.get_data(as_text=True)
        self.assertIn("Remember this device", html)
        self.assertIn('name="remember"', html)

    def test_code_exchange_and_introspection(self):
        tokens_payload, nonce = self._sign_in(user="alice")
        self.assertEqual(len(tokens_payload["access_token"]), 43)
        self.assertNotIn("device_token", tokens_payload)

        jwks = self.client.get("/oidc/keys").get_json()["keys"]
        pub_key = jwt.algorithms.RSAAlgorithm.from_jwk(json.dumps(jwks[0]))
        claims = jwt.decode(
            tokens_payload["id_token"],
            pub_key,
            algorithms=["RS256"],
            audience="camera-web",
            issuer="http://127.0.0.1:8784/oidc",
        )
        self.assertEqual(claims["sub"], "alice")
        self.assertEqual(claims["nonce"], nonce)

        introspect = self.client.post(
            "/internal/introspect",
            data={"token": tokens_payload["access_token"]},
            environ_base={"REMOTE_ADDR": "127.0.0.1"},
        )
        self.assertEqual(introspect.status_code, 200)
        info = introspect.get_json()
        self.assertTrue(info["active"])
        self.assertEqual(info["aud"], "camera-api")
        self.assertEqual(info["sub"], "alice")
        self.assertEqual(info["scope"], "photos")
        self.assertEqual(info["token_type"], "Bearer")
        self.assertEqual(info["linked_providers"], [])

        remembered, _ = self._sign_in(
            user="bob",
            scope="openid photos studio",
            redirect_uri="http://127.0.0.1:8785/callback",
            remember="on",
        )
        self.assertEqual(len(remembered["device_token"]), 43)
        sessions_file = self.identity.IDENTITY_RUN_DIR / "sessions.json"
        self.assertTrue(sessions_file.exists())
        saved_sessions = json.loads(sessions_file.read_text(encoding="utf-8"))
        self.assertIn(remembered["device_token"], saved_sessions)
        self.assertEqual(saved_sessions[remembered["device_token"]]["sub"], "bob")

    def test_persistent_session_enrollment_resume_and_revocation(self):
        tokens_payload, _ = self._sign_in(user="alice")
        access_token = tokens_payload["access_token"]

        enroll_res = self.client.post(
            "/oidc/session",
            json={"device_name": "Studio Capture Rig"},
            headers={"Authorization": f"Bearer {access_token}"},
        )
        self.assertEqual(enroll_res.status_code, 200)
        enrolled = enroll_res.get_json()
        self.assertEqual(enrolled["sub"], "alice")
        self.assertEqual(enrolled["expires_in"], 31536000)
        device_token = enrolled["device_token"]
        self.assertEqual(len(device_token), 43)

        resume_nonce = secrets.token_urlsafe(24)
        resume_res = self.client.post(
            "/oidc/session",
            json={"device_token": device_token, "nonce": resume_nonce},
        )
        self.assertEqual(resume_res.status_code, 200)
        resumed = resume_res.get_json()
        self.assertEqual(resumed["sub"], "alice")
        self.assertEqual(resumed["token_type"], "Bearer")
        self.assertEqual(resumed["expires_in"], 600)
        self.assertEqual(resumed["scope"], "openid photos")
        self.assertEqual(resumed["device_token"], device_token)
        self.assertNotEqual(resumed["access_token"], access_token)

        check_active = self.client.post(
            "/internal/introspect",
            data={"token": resumed["access_token"]},
            environ_base={"REMOTE_ADDR": "127.0.0.1"},
        ).get_json()
        self.assertTrue(check_active["active"])
        self.assertEqual(check_active["sub"], "alice")

        revoke_res = self.client.delete(
            "/oidc/session",
            query_string={"device_token": device_token},
        )
        self.assertEqual(revoke_res.status_code, 200)
        self.assertEqual(revoke_res.get_json(), {"revoked": True})

        after_revoke = self.client.post("/oidc/session", json={"device_token": device_token})
        self.assertEqual(after_revoke.status_code, 401)

    def test_social_providers_catalog(self):
        res = self.client.get("/oidc/providers")
        self.assertEqual(res.status_code, 200)
        providers = {item["id"]: item for item in res.get_json()["providers"]}
        self.assertEqual(set(providers.keys()), {"twitch", "google", "xbox"})
        self.assertEqual(providers["twitch"]["name"], "Twitch")
        self.assertEqual(providers["twitch"]["authorization_endpoint"], "https://id.twitch.tv/oauth2/authorize")
        self.assertEqual(providers["twitch"]["scopes"], ["user:read:email"])
        self.assertEqual(providers["google"]["name"], "Google")
        self.assertEqual(providers["google"]["authorization_endpoint"], "https://accounts.google.com/o/oauth2/v2/auth")
        self.assertEqual(providers["google"]["scopes"], ["openid", "profile", "email"])
        self.assertEqual(providers["xbox"]["name"], "Microsoft Xbox Live")
        self.assertEqual(providers["xbox"]["authorization_endpoint"], "https://login.live.com/oauth20_authorize.srf")
        self.assertEqual(providers["xbox"]["scopes"], ["XboxLive.signin", "XboxLive.offline_access"])

    def test_social_account_linking_and_unlinking(self):
        alice_tokens, _ = self._sign_in(user="alice")
        bob_tokens, _ = self._sign_in(user="bob")
        alice_headers = {"Authorization": f"Bearer {alice_tokens['access_token']}"}
        bob_headers = {"Authorization": f"Bearer {bob_tokens['access_token']}"}

        for payload in (
            {
                "provider": "twitch",
                "external_id": "8841209",
                "handle": "alice_streams",
                "provider_token": "tw_sample_session",
            },
            {
                "provider": "google",
                "external_id": "1092837465",
                "handle": "alice.studio",
                "provider_token": "gg_sample_session",
            },
            {
                "provider": "xbox",
                "external_id": "2533274810293847",
                "handle": "NorthwindAlice",
                "provider_token": "xb_sample_session",
            },
        ):
            link_res = self.client.post("/oidc/link", json=payload, headers=alice_headers)
            self.assertEqual(link_res.status_code, 200)

        listed = self.client.get("/oidc/link", headers=alice_headers).get_json()
        self.assertEqual(listed["sub"], "alice")
        self.assertEqual([item["provider"] for item in listed["linked_accounts"]], ["twitch", "google", "xbox"])

        introspect = self.client.post(
            "/internal/introspect",
            data={"token": alice_tokens["access_token"]},
            environ_base={"REMOTE_ADDR": "127.0.0.1"},
        ).get_json()
        self.assertEqual(introspect["linked_providers"], ["twitch", "google", "xbox"])

        reassign = self.client.post(
            "/oidc/link",
            json={
                "provider": "xbox",
                "external_id": "2533274810293847",
                "handle": "NorthwindBob",
                "provider_token": "xb_bob_session",
            },
            headers=bob_headers,
        )
        self.assertEqual(reassign.status_code, 200)
        self.assertEqual([item["provider"] for item in reassign.get_json()["linked_accounts"]], ["xbox"])

        alice_after_reassign = self.client.get("/oidc/link", headers=alice_headers).get_json()
        self.assertEqual([item["provider"] for item in alice_after_reassign["linked_accounts"]], ["twitch", "google"])

        unlinked = self.client.delete(
            "/oidc/link",
            query_string={"provider": "twitch"},
            headers=alice_headers,
        )
        self.assertEqual(unlinked.status_code, 200)
        self.assertEqual([item["provider"] for item in unlinked.get_json()["linked_accounts"]], ["google"])


if __name__ == "__main__":
    unittest.main()
