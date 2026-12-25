import json
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ContractAndArtifactTests(unittest.TestCase):
    def test_postman_environment_has_expected_variables_and_blank_secrets(self):
        env_path = ROOT / "postman" / "local.postman_environment.json"
        env = json.loads(env_path.read_text(encoding="utf-8"))
        values = {entry["key"]: entry for entry in env["values"]}

        expected_keys = {
            "baseUrl",
            "appTlsUrl",
            "identityUrl",
            "storageUrl",
            "accessToken",
            "deviceToken",
            "photoId",
            "titleRevision",
            "titleKey",
            "rigSessionId",
            "modId",
            "save_slot",
            "crash_dump_id",
            "ticket_id",
            "ticket_token",
            "idempotency_key",
            "webhook_partner",
            "partner_timestamp",
            "partner_signature",
            "receipt_b64",
            "receipt_signature",
        }
        self.assertTrue(expected_keys.issubset(values.keys()))
        for secret_key in (
            "accessToken",
            "deviceToken",
            "ticket_token",
            "partner_signature",
            "receipt_signature",
        ):
            self.assertEqual(values[secret_key]["value"], "")

    def test_postman_collection_covers_all_openapi_routes(self):
        collection_path = ROOT / "postman" / "camera.postman_collection.json"
        collection = json.loads(collection_path.read_text(encoding="utf-8"))
        self.assertEqual(len(collection["item"]), 8)
        folder_names = [entry["name"] for entry in collection["item"]]
        for expected_folder in (
            "6. In-Game Economy & Entitlements",
            "7. Save Slots & Crash Diagnostics",
            "8. Matchmaking, Anti-Cheat & Webhooks",
        ):
            self.assertIn(expected_folder, folder_names)

        def iter_requests(items):
            for entry in items:
                if "item" in entry:
                    yield from iter_requests(entry["item"])
                elif "request" in entry:
                    yield entry["request"]

        requests_list = list(iter_requests(collection["item"]))
        self.assertGreaterEqual(len(requests_list), 42)

        def normalize_url(raw_url):
            url_str = raw_url if isinstance(raw_url, str) else raw_url["raw"]
            url_str = url_str.replace("{{baseUrl}}", "").split("?", 1)[0]
            return re.sub(r"\{\{[^}]+\}\}", "{}", url_str)

        postman_pairs = {
            (req["method"].upper(), normalize_url(req["url"]))
            for req in requests_list
        }

        openapi_text = (ROOT / "openapi.yaml").read_text(encoding="utf-8")
        current_path = None
        in_paths = False
        openapi_pairs = set()
        for line in openapi_text.splitlines():
            if re.match(r"^paths:\s*$", line):
                in_paths = True
                continue
            if re.match(r"^[A-Za-z0-9_-]+:\s*$", line):
                in_paths = False
                current_path = None
                continue
            if not in_paths:
                continue
            path_match = re.match(r"^  (/[^:]+):\s*$", line)
            if path_match:
                current_path = re.sub(r"\{[^}]+\}", "{}", path_match.group(1))
                continue
            method_match = re.match(r"^    (get|post|put|delete|patch):\s*$", line)
            if method_match and current_path:
                openapi_pairs.add((method_match.group(1).upper(), current_path))

        expected_new_routes = {
            ("GET", "/api/economy/wallet"),
            ("GET", "/api/economy/entitlements"),
            ("POST", "/api/economy/checkout"),
            ("POST", "/api/economy/gift"),
            ("POST", "/api/economy/redeem-receipt"),
            ("GET", "/api/saves"),
            ("GET", "/api/saves/{}"),
            ("POST", "/api/saves/{}"),
            ("GET", "/api/crashes"),
            ("POST", "/api/crashes"),
            ("GET", "/api/crashes/{}"),
            ("GET", "/api/crashes/{}/minidump"),
            ("POST", "/api/matchmaking/ticket"),
            ("GET", "/api/matchmaking/ticket/{}"),
            ("GET", "/api/matchmaking/queue-stats"),
            ("POST", "/api/anticheat/heartbeat"),
            ("POST", "/api/webhooks/{}"),
        }
        self.assertTrue(
            expected_new_routes.issubset(openapi_pairs),
            f"Missing expected OpenAPI routes: {expected_new_routes - openapi_pairs}",
        )
        self.assertGreaterEqual(len(openapi_pairs), 43)
        missing = openapi_pairs - postman_pairs
        self.assertEqual(missing, set(), f"OpenAPI operations missing from Postman: {missing}")

        for token in (
            "Idempotency-Key",
            "X-Partner-Timestamp",
            "X-Partner-Signature",
            "client_build",
            "sort_by",
        ):
            self.assertIn(token, openapi_text)

    def test_design_doc_includes_mermaid_architecture_and_sequence_diagrams(self):
        design = (ROOT / "design.md").read_text(encoding="utf-8")
        mermaid_blocks = re.findall(r"```mermaid\n(.*?)```", design, flags=re.DOTALL)
        self.assertGreaterEqual(len(mermaid_blocks), 6)
        joined = "\n".join(mermaid_blocks)
        self.assertIn("flowchart", joined)
        self.assertIn("sequenceDiagram", joined)
        self.assertIn("gameserver", joined)
        self.assertIn("AKS", joined)
        self.assertIn("SAV1", joined)
        self.assertIn("MDMP", joined)
        self.assertIn("kOpTicketJoin", joined)

        for contract_term in (
            "Idempotency-Key",
            "SAV1",
            "MDMP",
            "kOpTicketJoin",
            "X-Partner-Timestamp",
            "X-Partner-Signature",
            "twitch_drops",
            "xbox_store",
            "discord_mod",
        ):
            self.assertIn(contract_term, design)

        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        for ctest_target in (
            "media-policy",
            "economy-policy",
            "save-crash-policy",
            "matchmaking-policy",
            "udp-protocol",
        ):
            self.assertIn(ctest_target, readme)

    def test_cloud_deployment_manifests_are_present_and_consistent(self):
        tf_main = (ROOT / "deploy" / "terraform" / "main.tf").read_text(encoding="utf-8")
        for resource_name in (
            "azurerm_storage_account",
            "azurerm_storage_container",
            "azurerm_container_registry",
            "azurerm_kubernetes_cluster",
            "azurerm_network_security_group",
        ):
            self.assertIn(resource_name, tf_main)

        k8s_dir = ROOT / "deploy" / "k8s"
        expected_manifests = {
            "namespace.yaml",
            "rbac.yaml",
            "backend.yaml",
            "gameserver.yaml",
            "ingress.yaml",
        }
        self.assertTrue(expected_manifests.issubset({p.name for p in k8s_dir.glob("*.yaml")}))
        for manifest in expected_manifests:
            content = (k8s_dir / manifest).read_text(encoding="utf-8")
            self.assertIn("camera-studio", content)


if __name__ == "__main__":
    unittest.main()
