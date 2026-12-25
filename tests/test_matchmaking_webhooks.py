import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STORAGE_DIR = ROOT / "storage"
if str(STORAGE_DIR) not in sys.path:
    sys.path.insert(0, str(STORAGE_DIR))

import catalog  # noqa: E402
import service  # noqa: E402


class MatchmakingAndWebhooksTest(unittest.TestCase):
    def setUp(self):
        self.work_dir = Path(tempfile.mkdtemp(prefix="studio_test_"))
        self.db_path = str(self.work_dir / "studio.db")
        self._prev_db = service.DB
        service.DB = self.db_path
        catalog.initialize(self.db_path)
        self.client = service.app.test_client()

    def tearDown(self):
        service.DB = self._prev_db
        shutil.rmtree(self.work_dir, ignore_errors=True)

    def test_matchmaking_ticket_creation_and_owner_lookup(self):
        self.assertEqual(
            self.client.post(
                "/matchmaking/tickets",
                json={"region": "us-west", "playlist": "photo_expedition", "role": "scout"},
                headers={"X-Subject": "anonymous"},
            ).status_code,
            403,
        )

        created = self.client.post(
            "/matchmaking/tickets",
            json={
                "region": "us-west",
                "playlist": "photo_expedition",
                "role": "director",
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(created.status_code, 201)
        ticket = created.get_json()
        ticket_id = ticket["ticket_id"]
        self.assertEqual(ticket["owner"], "alice")
        self.assertEqual(ticket["region"], "us-west")
        self.assertEqual(ticket["playlist"], "photo_expedition")
        self.assertEqual(ticket["role"], "director")
        self.assertEqual(ticket["status"], "queued")
        self.assertEqual(ticket["udp_endpoint"], "127.0.0.1:7777")
        self.assertTrue(ticket["ticket_token"])

        fetched = self.client.get(
            f"/matchmaking/tickets/{ticket_id}", headers={"X-Subject": "alice"}
        )
        self.assertEqual(fetched.status_code, 200)
        self.assertEqual(fetched.get_json()["ticket_id"], ticket_id)

        other_owner = self.client.get(
            f"/matchmaking/tickets/{ticket_id}", headers={"X-Subject": "bob"}
        )
        self.assertEqual(other_owner.status_code, 404)

    def test_queue_stats_sorting_and_invalid_sort_by_rejection(self):
        self.client.post(
            "/matchmaking/tickets",
            json={"region": "us-west", "playlist": "photo_expedition", "role": "scout"},
            headers={"X-Subject": "bob"},
        )

        by_queued = self.client.get(
            "/matchmaking/queue-stats", headers={"X-Subject": "anonymous"}
        )
        self.assertEqual(by_queued.status_code, 200)
        stats = by_queued.get_json()
        self.assertGreaterEqual(len(stats), 2)
        self.assertEqual(stats[0]["region"], "us-west")
        self.assertEqual(stats[0]["playlist"], "photo_expedition")
        self.assertEqual(stats[0]["queued"], 2)

        by_playlist = self.client.get(
            "/matchmaking/queue-stats?sort_by=playlist",
            headers={"X-Subject": "anonymous"},
        )
        self.assertEqual(by_playlist.status_code, 200)
        playlists = [row["playlist"] for row in by_playlist.get_json()]
        self.assertEqual(playlists, sorted(playlists, reverse=True))

        invalid = self.client.get(
            "/matchmaking/queue-stats?sort_by=created_at",
            headers={"X-Subject": "anonymous"},
        )
        self.assertEqual(invalid.status_code, 400)
        self.assertEqual(invalid.get_json()["error"], "unsupported sort_by column")

    def test_anticheat_heartbeat_upsert(self):
        first = self.client.post(
            "/anticheat/heartbeat",
            json={
                "session_id": "sess-ac-100",
                "client_build": "0.4.3",
                "module_digest": "sha256:1111222233334444",
                "integrity_status": "verified",
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(first.status_code, 200)
        self.assertEqual(first.get_json()["owner"], "alice")
        self.assertEqual(first.get_json()["integrity_status"], "verified")

        updated = self.client.post(
            "/anticheat/heartbeat",
            json={
                "session_id": "sess-ac-101",
                "client_build": "0.4.3",
                "module_digest": "sha256:5555666677778888",
                "integrity_status": "pending_recheck",
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(updated.status_code, 200)
        self.assertEqual(updated.get_json()["session_id"], "sess-ac-101")
        self.assertEqual(updated.get_json()["integrity_status"], "pending_recheck")

    def test_partner_webhook_grants_and_subject_enforcement(self):
        self.assertEqual(
            self.client.post(
                "/webhooks/twitch",
                json={"event_id": "evt-unauth", "event_type": "entitlement_grant"},
                headers={"X-Subject": "alice"},
            ).status_code,
            403,
        )

        grant_res = self.client.post(
            "/webhooks/twitch",
            json={
                "event_id": "evt-drop-001",
                "event_type": "entitlement_grant",
                "target_subject": "alice",
                "sku_id": "streamer_tripod_skin",
                "quantity": 2,
            },
            headers={"X-Subject": "studio_webhook"},
        )
        self.assertEqual(grant_res.status_code, 202)
        self.assertEqual(
            grant_res.get_json(),
            {
                "event_id": "evt-drop-001",
                "partner": "twitch",
                "event_type": "entitlement_grant",
                "processed": True,
            },
        )

        entitlements = self.client.get(
            "/economy/entitlements", headers={"X-Subject": "alice"}
        ).get_json()
        self.assertEqual(len(entitlements), 1)
        self.assertEqual(entitlements[0]["sku_id"], "streamer_tripod_skin")
        self.assertEqual(entitlements[0]["quantity"], 2)
        self.assertEqual(entitlements[0]["source"], "webhook:twitch")

        currency_res = self.client.post(
            "/webhooks/discord",
            json={
                "event_id": "evt-coins-002",
                "event_type": "currency_drop",
                "target_subject": "bob",
                "amount": 500,
            },
            headers={"X-Subject": "studio_webhook"},
        )
        self.assertEqual(currency_res.status_code, 202)

        bob_wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "bob"}
        ).get_json()
        self.assertEqual(bob_wallet["balance"], 5500)


if __name__ == "__main__":
    unittest.main()
