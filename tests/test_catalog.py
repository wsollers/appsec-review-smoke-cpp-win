import base64
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "storage"))
import catalog


class Album(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.db = Path(tmp.name) / "media.db"
        catalog.initialize(self.db)
        self.item = {"original": base64.b64encode(b"camera").decode(),
                     "download": base64.b64encode(b"pixels").decode(), "gps": [0, -3]}
        self.photo = catalog.save(self.db, "alice", [self.item])[0]["id"]

    def test_owner_predicates(self):
        self.assertEqual(catalog.listing(self.db, "bob"), [])
        self.assertIsNone(catalog.lookup(self.db, "bob", self.photo))
        self.assertIsNone(catalog.lookup(self.db, "bob", self.photo, True))
        self.assertFalse(catalog.remove(self.db, "bob", self.photo))
        self.assertEqual(catalog.lookup(self.db, "alice", self.photo)["gps"], [0, -3])
        self.assertEqual(catalog.lookup(self.db, "alice", self.photo, True), b"pixels")

    def test_delete_leaves_other_media_intact(self):
        other = catalog.save(self.db, "bob", [self.item])[0]["id"]
        self.assertTrue(catalog.remove(self.db, "alice", self.photo))
        with catalog.database(self.db) as db:
            self.assertEqual([r[0] for r in db.execute("SELECT id FROM photos")], [other])
            self.assertEqual([r[0] for r in db.execute("SELECT photo FROM downloads")], [other])
