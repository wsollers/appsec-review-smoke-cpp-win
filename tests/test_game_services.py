import base64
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


class GameServicesTest(unittest.TestCase):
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

    def test_subject_header_rules_and_photo_isolation(self):
        self.assertEqual(self.client.get("/photos").status_code, 403)
        self.assertEqual(
            self.client.get("/photos", headers={"X-Subject": "anonymous"}).status_code,
            403,
        )
        self.assertEqual(self.client.get("/motd").status_code, 403)
        self.assertEqual(
            self.client.get("/motd", headers={"X-Subject": "charlie"}).status_code,
            403,
        )

        sample_jpeg = base64.b64encode(b"\xff\xd8\xff\xd9").decode("ascii")
        created = self.client.post(
            "/photos",
            json=[{"gps": [47.6423, -122.1369], "original": sample_jpeg, "download": sample_jpeg}],
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(created.status_code, 201)
        items = created.get_json()
        self.assertEqual(len(items), 1)
        photo_id = items[0]["id"]

        bob_list = self.client.get("/photos", headers={"X-Subject": "bob"})
        self.assertEqual(bob_list.status_code, 200)
        self.assertEqual(bob_list.get_json(), [])
        self.assertEqual(
            self.client.get(f"/photos/{photo_id}", headers={"X-Subject": "bob"}).status_code,
            404,
        )

        alice_content = self.client.get(
            f"/photos/{photo_id}/content", headers={"X-Subject": "alice"}
        )
        self.assertEqual(alice_content.status_code, 200)
        self.assertEqual(alice_content.data, b"\xff\xd8\xff\xd9")

        deleted = self.client.delete(f"/photos/{photo_id}", headers={"X-Subject": "alice"})
        self.assertEqual(deleted.status_code, 204)
        self.assertEqual(
            self.client.get(f"/photos/{photo_id}", headers={"X-Subject": "alice"}).status_code,
            404,
        )

    def test_initialize_is_idempotent(self):
        update = self.client.post(
            "/motd",
            json={"title": "Custom Notice", "body_html": "<p>Playtest build ready.</p>"},
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(update.status_code, 200)

        catalog.initialize(self.db_path)

        motd = self.client.get("/motd", headers={"X-Subject": "anonymous"}).get_json()
        self.assertEqual(motd["title"], "Custom Notice")
        achievements = self.client.get(
            "/achievements", headers={"X-Subject": "alice"}
        ).get_json()
        self.assertEqual(
            [a["id"] for a in achievements["achievements"]],
            ["first_frame", "cartographer", "mod_pioneer"],
        )

    def test_telemetry_ingest_and_filtering(self):
        anon_res = self.client.post(
            "/telemetry",
            json={
                "session_id": "sess-anon-1",
                "client_build": "0.4.2",
                "events": [
                    {"event_type": "launcher_open", "ts": 1796400010, "attributes": {"region": "us-west"}},
                    {"event_type": "shader_warmup", "ts": 1796400015, "attributes": {"ms": 412}},
                ],
            },
            headers={"X-Subject": "anonymous"},
        )
        self.assertEqual(anon_res.status_code, 202)
        self.assertEqual(anon_res.get_json(), {"accepted": 2, "subject": "anonymous"})

        alice_res = self.client.post(
            "/telemetry",
            json={
                "session_id": "sess-alice-1",
                "client_build": "0.4.2",
                "event_type": "photo_captured",
                "ts": 1796400020,
                "attributes": {"preset": "orbit", "fov": 70.0},
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(alice_res.status_code, 202)
        self.assertEqual(alice_res.get_json(), {"accepted": 1, "subject": "alice"})

        all_events = self.client.get(
            "/telemetry", headers={"X-Subject": "anonymous"}
        ).get_json()["events"]
        self.assertEqual(len(all_events), 3)

        by_type = self.client.get(
            "/telemetry?event_type=photo_captured", headers={"X-Subject": "bob"}
        ).get_json()["events"]
        self.assertEqual(len(by_type), 1)
        self.assertEqual(by_type[0]["subject"], "alice")
        self.assertEqual(by_type[0]["attributes"]["preset"], "orbit")

        by_subject = self.client.get(
            "/telemetry?subject=anonymous&limit=1", headers={"X-Subject": "alice"}
        ).get_json()["events"]
        self.assertEqual(len(by_subject), 1)
        self.assertEqual(by_subject[0]["subject"], "anonymous")

    def test_achievements_catalog_and_updates(self):
        initial = self.client.get("/achievements", headers={"X-Subject": "alice"})
        self.assertEqual(initial.status_code, 200)
        body = initial.get_json()
        self.assertEqual(body["subject"], "alice")
        self.assertEqual(len(body["achievements"]), 3)
        self.assertTrue(all(not item["unlocked"] for item in body["achievements"]))

        self.assertEqual(
            self.client.post(
                "/achievements",
                json={"achievement_id": "first_frame", "progress": 1, "unlocked": True},
                headers={"X-Subject": "anonymous"},
            ).status_code,
            403,
        )

        missing = self.client.post(
            "/achievements",
            json={"achievement_id": "unknown_badge", "progress": 1, "unlocked": True},
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(missing.status_code, 404)

        unlocked = self.client.post(
            "/achievements",
            json={
                "achievement_id": "cartographer",
                "progress": 5,
                "unlocked": True,
                "unlocked_at": 1796400500,
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(unlocked.status_code, 200)
        unlocked_json = unlocked.get_json()
        self.assertTrue(unlocked_json["unlocked"])
        self.assertEqual(unlocked_json["progress"], 5)
        self.assertEqual(unlocked_json["unlocked_at"], 1796400500)

        alice_after = {
            item["id"]: item
            for item in self.client.get(
                "/achievements", headers={"X-Subject": "alice"}
            ).get_json()["achievements"]
        }
        self.assertTrue(alice_after["cartographer"]["unlocked"])

        bob_after = {
            item["id"]: item
            for item in self.client.get(
                "/achievements", headers={"X-Subject": "bob"}
            ).get_json()["achievements"]
        }
        self.assertFalse(bob_after["cartographer"]["unlocked"])

    def test_motd_read_and_update(self):
        seeded = self.client.get("/motd", headers={"X-Subject": "anonymous"})
        self.assertEqual(seeded.status_code, 200)
        seeded_json = seeded.get_json()
        self.assertIn("playtest", seeded_json["body_html"].lower())
        self.assertEqual(seeded_json["updated_by"], "studio")

        self.assertEqual(
            self.client.post(
                "/motd",
                json={"title": "Anon Update", "body_html": "<p>Not allowed.</p>"},
                headers={"X-Subject": "anonymous"},
            ).status_code,
            403,
        )

        updated = self.client.post(
            "/motd",
            json={
                "title": "Patch 0.4.3 Deployed",
                "body_html": "<p>New canyon lighting preset is ready for testing.</p>",
            },
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(updated.status_code, 200)
        self.assertEqual(updated.get_json()["updated_by"], "bob")

        fetched = self.client.get("/motd", headers={"X-Subject": "alice"}).get_json()
        self.assertEqual(fetched["title"], "Patch 0.4.3 Deployed")
        self.assertEqual(
            fetched["body_html"],
            "<p>New canyon lighting preset is ready for testing.</p>",
        )

    def test_title_storage_revisions_and_upsert(self):
        for rev, expected_key in [
            ("v1", "gameplay.json"),
            ("v2", "gameplay.json"),
            ("staging", "upcoming_patch.json"),
        ]:
            listing = self.client.get(
                f"/title-storage/{rev}", headers={"X-Subject": "anonymous"}
            )
            self.assertEqual(listing.status_code, 200)
            self.assertIn(expected_key, listing.get_json()["keys"])

        staging_doc = self.client.get(
            "/title-storage/staging/upcoming_patch.json",
            headers={"X-Subject": "anonymous"},
        )
        self.assertEqual(staging_doc.status_code, 200)
        self.assertEqual(
            staging_doc.get_json()["value"]["unannounced_map"],
            "titan_shipyard",
        )

        self.assertEqual(
            self.client.get(
                "/title-storage/v2/nonexistent.json",
                headers={"X-Subject": "anonymous"},
            ).status_code,
            404,
        )

        upserted = self.client.post(
            "/title-storage/v2/camera_presets.json",
            json={"value": {"orbit_speed": 1.25, "dof_enabled": True}},
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(upserted.status_code, 200)
        self.assertEqual(upserted.get_json()["updated_by"], "alice")

        read_back = self.client.get(
            "/title-storage/v2/camera_presets.json",
            headers={"X-Subject": "bob"},
        ).get_json()
        self.assertEqual(read_back["value"], {"orbit_speed": 1.25, "dof_enabled": True})

    def test_camera_rig_sync_and_capture_link(self):
        self.assertEqual(
            self.client.get(
                "/camera/rig/session-alpha", headers={"X-Subject": "anonymous"}
            ).status_code,
            404,
        )

        created = self.client.post(
            "/camera/rig/session-alpha",
            json={
                "fov": 68.5,
                "position": [10.0, 2.5, -4.0],
                "rotation": [5.0, 90.0, 0.0],
                "preset": "cinematic",
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(created.status_code, 200)
        rig = created.get_json()
        self.assertEqual(rig["owner"], "alice")
        self.assertEqual(rig["fov"], 68.5)
        self.assertIsNone(rig["capture_photo_id"])

        capture_linked = self.client.post(
            "/camera/rig/session-alpha",
            json={"capture_photo_id": "0123456789abcdef0123456789abcdef"},
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(capture_linked.status_code, 200)
        self.assertEqual(
            capture_linked.get_json()["capture_photo_id"],
            "0123456789abcdef0123456789abcdef",
        )
        self.assertEqual(capture_linked.get_json()["fov"], 68.5)

        bob_override = self.client.post(
            "/camera/rig/session-alpha",
            json={"fov": 95.0, "preset": "wide_scout"},
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(bob_override.status_code, 200)
        final_rig = self.client.get(
            "/camera/rig/session-alpha", headers={"X-Subject": "anonymous"}
        ).get_json()
        self.assertEqual(final_rig["fov"], 95.0)
        self.assertEqual(final_rig["preset"], "wide_scout")
        self.assertEqual(
            final_rig["capture_photo_id"], "0123456789abcdef0123456789abcdef"
        )

    def test_mod_publish_replace_and_download(self):
        empty = self.client.get("/mods", headers={"X-Subject": "anonymous"})
        self.assertEqual(empty.status_code, 200)
        self.assertEqual(empty.get_json(), {"mods": []})

        payload_v1 = b"PK\x03\x04studio-mod-v1-archive"
        created = self.client.post(
            "/mods",
            json={
                "id": "canyon-lut-pack",
                "title": "Canyon Color Grading Pack",
                "author": "alice",
                "version": "1.0.0",
                "entrypoint": "mods/canyon_lut/main.lua",
                "content_sha256": "a" * 64,
                "external_package_url": "https://mods.studio.example/canyon-lut-1.0.0.pak",
                "package_base64": base64.b64encode(payload_v1).decode("ascii"),
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(created.status_code, 201)
        meta = created.get_json()
        self.assertEqual(meta["id"], "canyon-lut-pack")
        self.assertEqual(meta["size_bytes"], len(payload_v1))
        self.assertEqual(meta["content_sha256"], "a" * 64)

        dl_v1 = self.client.get(
            "/mods/canyon-lut-pack/package", headers={"X-Subject": "anonymous"}
        )
        self.assertEqual(dl_v1.status_code, 200)
        self.assertEqual(dl_v1.mimetype, "application/octet-stream")
        self.assertEqual(dl_v1.data, payload_v1)

        payload_v2 = b"PK\x03\x04studio-mod-v2-updated-archive"
        replaced = self.client.post(
            "/mods",
            json={
                "id": "canyon-lut-pack",
                "title": "Canyon Color Grading Pack",
                "author": "bob",
                "version": "1.1.0",
                "entrypoint": "mods/canyon_lut/main.lua",
                "content_sha256": "b" * 64,
                "package_base64": base64.b64encode(payload_v2).decode("ascii"),
            },
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(replaced.status_code, 201)

        mods_list = self.client.get("/mods", headers={"X-Subject": "anonymous"}).get_json()["mods"]
        self.assertEqual(len(mods_list), 1)
        self.assertEqual(mods_list[0]["version"], "1.1.0")

        dl_v2 = self.client.get(
            "/mods/canyon-lut-pack/package", headers={"X-Subject": "alice"}
        )
        self.assertEqual(dl_v2.status_code, 200)
        self.assertEqual(dl_v2.data, payload_v2)

        self.assertEqual(
            self.client.get(
                "/mods/missing-mod/package", headers={"X-Subject": "anonymous"}
            ).status_code,
            404,
        )


if __name__ == "__main__":
    unittest.main()
