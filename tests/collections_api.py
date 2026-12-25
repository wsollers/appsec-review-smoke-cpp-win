import io
import json
import unittest
import zipfile

from lifecycle import call, login
from sample import jpeg


def pack(members):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_STORED) as archive:
        for name, image in members:
            archive.writestr(name, image)
    return buffer.getvalue()


class Collections(unittest.TestCase):
    def test_collection_constraints_and_atomicity(self):
        auth = login("alice")
        headers = dict(auth, **{"Content-Type": "application/zip"})
        def ids():
            status, body, _ = call("GET", "/api/photos", headers=auth)
            self.assertEqual(status, 200)
            return {p["id"] for p in json.loads(body)}
        before = ids()
        image = jpeg()
        # Legal JPEG comments in a stored ZIP; no high-ratio compression.
        large = image[:2] + (b"\xff\xfe\xea\x62" + b"x"*60000)*12 + image[2:]
        for members, expected in [
                ([("a.jpg", image), ("b.jpg", b"plain text")], 422),
                ([("album/a.jpg", image)], 422),
                ([(f"{i}.jpg", image) for i in range(5)], 413),
                ([(f"{i}.jpg", large) for i in range(3)], 413)]:
            status, _, _ = call("POST", "/api/photos", pack(members), headers)
            self.assertEqual(status, expected)
            self.assertEqual(ids(), before)
        status, body, _ = call("POST", "/api/photos", pack([("a.jpg", image), ("b.jpg", image)]), headers)
        self.assertEqual(status, 201)
        photos = json.loads(body)
        for p in photos:
            self.addCleanup(call, "DELETE", "/api/photos/" + p["id"], None, auth)
        self.assertEqual(len({p["id"] for p in photos}), 2)
        self.assertTrue(all(p["owner"] == "alice" and p["gps"] is None for p in photos))


if __name__ == "__main__":
    unittest.main()
