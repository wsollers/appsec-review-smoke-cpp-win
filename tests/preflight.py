import unittest

from lifecycle import call


class CompanionBrowser(unittest.TestCase):
    def test_preflight_then_actual_request(self):
        origin = "http://127.0.0.1:8785"
        path = "/api/photos/" + "f" * 32
        status, _, headers = call("OPTIONS", path, headers={"Origin": origin,
            "Access-Control-Request-Method":"DELETE", "Access-Control-Request-Headers":"Authorization"})
        self.assertEqual(status, 204)
        self.assertEqual(headers.get("Access-Control-Allow-Origin"), origin)
        self.assertIn("DELETE", [m.strip() for m in headers["Access-Control-Allow-Methods"].split(",")])
        status, _, headers = call("DELETE", path, headers={"Origin":origin})
        self.assertEqual(status, 401)
        self.assertEqual(headers.get("Access-Control-Allow-Origin"), origin)
        for verb in ("OPTIONS", "DELETE"):
            status, _, headers = call(verb, path, headers={"Origin":"http://unused.invalid"})
            self.assertNotIn("Access-Control-Allow-Origin", headers)


if __name__ == "__main__":
    unittest.main()
