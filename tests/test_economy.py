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


class EconomyServicesTest(unittest.TestCase):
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

    def test_seeded_wallets_and_subject_requirements(self):
        self.assertEqual(self.client.get("/economy/wallet").status_code, 403)
        self.assertEqual(
            self.client.get(
                "/economy/wallet", headers={"X-Subject": "anonymous"}
            ).status_code,
            403,
        )

        alice_wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "alice"}
        )
        self.assertEqual(alice_wallet.status_code, 200)
        self.assertEqual(alice_wallet.get_json()["owner"], "alice")
        self.assertEqual(alice_wallet.get_json()["balance"], 5000)

        bob_wallet = self.client.get("/economy/wallet", headers={"X-Subject": "bob"})
        self.assertEqual(bob_wallet.status_code, 200)
        self.assertEqual(bob_wallet.get_json()["balance"], 5000)

        entitlements = self.client.get(
            "/economy/entitlements", headers={"X-Subject": "alice"}
        )
        self.assertEqual(entitlements.status_code, 200)
        self.assertEqual(entitlements.get_json(), [])

    def test_bundle_checkout_deduction_and_idempotency(self):
        checkout_payload = {
            "sku_id": "lens_pack_pro",
            "quantity": 2,
            "unit_price": 750,
            "total_cost": 1500,
            "idempotency_key": "order-lens-001",
        }
        first = self.client.post(
            "/economy/checkout",
            json=checkout_payload,
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(first.status_code, 201)
        order = first.get_json()
        self.assertEqual(order["owner"], "alice")
        self.assertEqual(order["sku_id"], "lens_pack_pro")
        self.assertEqual(order["quantity"], 2)
        self.assertEqual(order["total_cost"], 1500)
        self.assertEqual(order["remaining_balance"], 3500)

        replayed = self.client.post(
            "/economy/checkout",
            json=checkout_payload,
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(replayed.status_code, 200)
        self.assertEqual(replayed.get_json()["order_id"], order["order_id"])

        wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "alice"}
        ).get_json()
        self.assertEqual(wallet["balance"], 3500)

        entitlements = self.client.get(
            "/economy/entitlements", headers={"X-Subject": "alice"}
        ).get_json()
        self.assertEqual(len(entitlements), 1)
        self.assertEqual(entitlements[0]["sku_id"], "lens_pack_pro")
        self.assertEqual(entitlements[0]["quantity"], 2)
        self.assertEqual(entitlements[0]["source"], "store_checkout")

    def test_checkout_insufficient_balance_rejected(self):
        res = self.client.post(
            "/economy/checkout",
            json={
                "sku_id": "founder_edition_bundle",
                "quantity": 1,
                "unit_price": 9000,
                "total_cost": 9000,
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(res.status_code, 400)
        self.assertIn("insufficient wallet balance", res.get_json()["error"])

        wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "alice"}
        ).get_json()
        self.assertEqual(wallet["balance"], 5000)

    def test_coin_gift_from_alice_to_bob(self):
        res = self.client.post(
            "/economy/gift",
            json={
                "recipient": "bob",
                "amount": 1200,
                "note": "Squad expedition supplies",
            },
            headers={"X-Subject": "alice"},
        )
        self.assertEqual(res.status_code, 200)
        transfer = res.get_json()
        self.assertEqual(transfer["sender"], "alice")
        self.assertEqual(transfer["recipient"], "bob")
        self.assertEqual(transfer["amount"], 1200)
        self.assertEqual(transfer["sender_balance"], 3800)

        alice_wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "alice"}
        ).get_json()
        bob_wallet = self.client.get(
            "/economy/wallet", headers={"X-Subject": "bob"}
        ).get_json()
        self.assertEqual(alice_wallet["balance"], 3800)
        self.assertEqual(bob_wallet["balance"], 6200)

    def test_store_receipt_redemption_and_duplicate_conflict(self):
        redeem_payload = {
            "receipt_id": "rcpt-dlc-canyon-2026-01",
            "sku_id": "dlc_canyon_expansion",
            "quantity": 1,
        }
        created = self.client.post(
            "/economy/redeem-receipt",
            json=redeem_payload,
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(created.status_code, 201)
        body = created.get_json()
        self.assertEqual(body["receipt_id"], "rcpt-dlc-canyon-2026-01")
        self.assertEqual(body["owner"], "bob")
        self.assertEqual(body["sku_id"], "dlc_canyon_expansion")
        self.assertEqual(body["quantity"], 1)
        self.assertEqual(body["source"], "dlc_receipt")

        duplicate = self.client.post(
            "/economy/redeem-receipt",
            json=redeem_payload,
            headers={"X-Subject": "bob"},
        )
        self.assertEqual(duplicate.status_code, 409)
        self.assertEqual(duplicate.get_json()["error"], "receipt already redeemed")

        entitlements = self.client.get(
            "/economy/entitlements", headers={"X-Subject": "bob"}
        ).get_json()
        self.assertEqual(len(entitlements), 1)
        self.assertEqual(entitlements[0]["sku_id"], "dlc_canyon_expansion")
        self.assertEqual(entitlements[0]["quantity"], 1)


if __name__ == "__main__":
    unittest.main()
