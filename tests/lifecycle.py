"""Run against the loopback Compose profile; uses exec only for local operator checks."""
import base64
import hashlib
import http.client
import json
import secrets
import subprocess
import unittest
from urllib.parse import parse_qs, urlencode, urlsplit

from sample import jpeg

ORIGIN = "http://127.0.0.1:8784"


def call(method, path, body=None, headers=None):
    conn = http.client.HTTPConnection("127.0.0.1", 8784, timeout=15)
    try:
        conn.request(method, path, body, headers or {})
        reply = conn.getresponse()
        return reply.status, reply.read(), reply.headers
    finally:
        conn.close()


def inside(service, *args):
    return subprocess.check_output(["docker", "compose", "--profile", "local", "exec", "-T",
                                    service, *args], text=True)


def login(user):
    verifier, nonce, state = (secrets.token_urlsafe(32) for _ in range(3))
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).decode().rstrip("=")
    password = inside("app", "cat", "/run/identity/" + user)
    client = dict(client_id="camera-web", redirect_uri=ORIGIN + "/callback")
    form = {"Content-Type": "application/x-www-form-urlencoded", "Origin": ORIGIN}
    status, _, headers = call("POST", "/oidc/authorize", urlencode(dict(
        client, user=user, password=password, response_type="code", scope="openid photos",
        nonce=nonce, state=state, code_challenge=challenge, code_challenge_method="S256")), form)
    if status != 303:
        raise ValueError(f"sign-in failed: {status}")
    callback = urlsplit(headers["Location"])
    args = parse_qs(callback.query)
    if ORIGIN + "/callback" != callback._replace(query="").geturl() or args["state"] != [state]:
        raise ValueError("unexpected sign-in response")
    status, body, _ = call("POST", "/oidc/token", urlencode(dict(
        client, grant_type="authorization_code", code=args["code"][0], code_verifier=verifier)), form)
    if status != 200:
        raise ValueError(f"token exchange failed: {status}")
    return {"Authorization": "Bearer " + json.loads(body)["access_token"]}


def snapshot(photo):
    program = """
import hashlib, json, sqlite3, sys
with sqlite3.connect('file:/media/catalog/media.db?mode=ro', uri=True) as db:
    row = db.execute('SELECT owner,lat,lon,original FROM photos WHERE id=?',(sys.argv[1],)).fetchone()
    media = db.execute('SELECT jpeg FROM downloads WHERE photo=?',(sys.argv[1],)).fetchone()
    print(json.dumps([list(row[:3]) + [hashlib.sha256(row[3]).hexdigest()] if row else None,
                      hashlib.sha256(media[0]).hexdigest() if media else None]))
"""
    return json.loads(inside("storage", "python3", "-c", program, photo))


class Lifecycle(unittest.TestCase):
    def test_owner_download_delete(self):
        a, b = login("alice"), login("bob")
        original = jpeg()
        status, body, _ = call("POST", "/api/photos", original,
                               dict(a, **{"Content-Type":"image/jpeg", "X-Latitude":"0", "X-Longitude":"8"}))
        self.assertEqual(status, 201)
        p, = json.loads(body)
        path = "/api/photos/" + p["id"]
        self.addCleanup(call, "DELETE", path, None, a)
        self.assertEqual(p, {"id":p["id"], "owner":"alice", "gps":[0,8]})
        self.assertIn(p, json.loads(call("GET", "/api/photos", headers=a)[1]))
        self.assertNotIn(p["id"], [x["id"] for x in json.loads(call("GET", "/api/photos", headers=b)[1])])
        self.assertEqual(call("GET", path, headers=b)[0], 404)
        self.assertEqual(call("GET", path + "/content", headers=b)[0], 404)
        self.assertEqual(call("DELETE", path, headers=b)[0], 404)
        self.assertEqual(json.loads(call("GET", path, headers=a)[1]), p)
        status, download, _ = call("GET", path + "/content", headers=a)
        self.assertEqual(status, 200)
        self.assertTrue(download.startswith(b"\xff\xd8"))
        self.assertNotIn(b"Exif\0\0", download)
        self.assertEqual(snapshot(p["id"]), [["alice", 0, 8, hashlib.sha256(original).hexdigest()],
                                              hashlib.sha256(download).hexdigest()])
        self.assertEqual(call("DELETE", path, headers=a)[0], 204)
        self.assertEqual(call("GET", path, headers=a)[0], 404)
        self.assertEqual(snapshot(p["id"]), [None, None])


if __name__ == "__main__":
    unittest.main()
