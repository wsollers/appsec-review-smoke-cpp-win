import base64
import hashlib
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


class SaveAndCrashServicesTest(unittest.TestCase):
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

    def test_save_slot_owner_isolation_and_round_trip(self):
        self.assertEqual(
            self.client.get("/saves", headers={"X-Subject": "anonymous"}).status_code,
            403,
        )

        alice_blob = b"CSAV\x01\x00\x04\x02alice-expedition-checkpoint-state"
        alice_sha = hashlib.sha256(alice_blob).hexdigest()
        upload_alice = self.client.post(
            "/saves/autosave_0",
            json={
                "build_number": 402,
                "state_bytes": len(alice_blob),
                "summary_hex": alice_blob[:8].hex(),
                "checksum_sha256": alice_sha,
                "blob_b64": base64.b64encode(alice_blob).decode("ascii"),
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(upload_alice.status_code, 201)
        alice_meta = upload_alice.get_json()
        self.assertEqual(alice_meta["slot"], "autosave_0")
        self.assertEqual(alice_meta["owner"], "alice")
        self.assertEqual(alice_meta["build_number"], 402)
        self.assertEqual(alice_meta["checksum_sha256"], alice_sha)

        bob_saves = self.client.get("/saves", headers={"X-Subject": "bob"})
        self.assertEqual(bob_saves.status_code, 200)
        self.assertEqual(bob_saves.get_json(), [])
        self.assertEqual(
            self.client.get("/saves/autosave_0", headers={"X-Subject": "bob"}).status_code,
            404,
        )

        bob_blob = b"CSAV\x01\x00\x04\x03bob-canyon-save"
        upload_bob = self.client.post(
            "/saves/autosave_0",
            json={
                "build_number": 403,
                "blob_b64": base64.b64encode(bob_blob).decode("ascii"),
            },
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(upload_bob.status_code, 201)

        alice_list = self.client.get("/saves", headers={"X-Subject": "alice"}).get_json()
        self.assertEqual(len(alice_list), 1)
        self.assertEqual(alice_list[0]["owner"], "alice")
        self.assertEqual(alice_list[0]["build_number"], 402)

        alice_dl = self.client.get("/saves/autosave_0", headers={"X-Subject": "alice"})
        self.assertEqual(alice_dl.status_code, 200)
        self.assertEqual(alice_dl.mimetype, "application/octet-stream")
        self.assertEqual(alice_dl.data, alice_blob)

        bob_dl = self.client.get("/saves/autosave_0", headers={"X-Subject": "bob"})
        self.assertEqual(bob_dl.status_code, 200)
        self.assertEqual(bob_dl.data, bob_blob)

    def test_crash_report_creation_listing_metadata_and_minidump(self):
        minidump_bytes = b"MDMP\x93\xa7\x00\x00\x03\x00\x00\x00studio-minidump-stream"
        created = self.client.post(
            "/crashes",
            json={
                "client_build": "0.4.3",
                "exception_code": "0xC0000005",
                "stream_count": 3,
                "environment": {"gpu": "RTX 4080", "os": "Windows 11"},
                "breadcrumbs": ["enter_photo_mode", "compile_postfx_lut"],
                "minidump_b64": base64.b64encode(minidump_bytes).decode("ascii"),
            },
            headers={"X-Subject": "anonymous"},
        )
        self.assertEqual(created.status_code, 201)
        summary = created.get_json()
        dump_id = summary["id"]
        self.assertEqual(len(dump_id), 32)
        self.assertEqual(summary["subject"], "anonymous")
        self.assertEqual(summary["client_build"], "0.4.3")
        self.assertEqual(summary["exception_code"], "0xC0000005")
        self.assertEqual(summary["stream_count"], 3)

        self.assertEqual(
            self.client.get("/crashes", headers={"X-Subject": "anonymous"}).status_code,
            403,
        )

        listed = self.client.get(
            "/crashes?client_build=0.4.3", headers={"X-Subject": "alice"}
        )
        self.assertEqual(listed.status_code, 200)
        items = listed.get_json()
        self.assertEqual(len(items), 1)
        self.assertEqual(items[0]["id"], dump_id)

        detail = self.client.get(f"/crashes/{dump_id}", headers={"X-Subject": "bob"})
        self.assertEqual(detail.status_code, 200)
        detail_json = detail.get_json()
        self.assertEqual(detail_json["environment"]["gpu"], "RTX 4080")
        self.assertEqual(
            detail_json["breadcrumbs"], ["enter_photo_mode", "compile_postfx_lut"]
        )

        raw_dump = self.client.get(
            f"/crashes/{dump_id}/minidump", headers={"X-Subject": "alice"}
        )
        self.assertEqual(raw_dump.status_code, 200)
        self.assertEqual(raw_dump.mimetype, "application/octet-stream")
        self.assertEqual(raw_dump.data, minidump_bytes)

        self.assertEqual(
            self.client.get(
                "/crashes/missing_dump/minidump", headers={"X-Subject": "alice"}
            ).status_code,
            404,
        )


if __name__ == "__main__":
    unittest.main()
