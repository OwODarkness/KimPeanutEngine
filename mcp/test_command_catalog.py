import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from command_catalog import CommandCatalog


class OfflineCommandCatalogTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.path = Path(self.temporary.name) / "catalog.json"
        self.path.write_text(json.dumps({
            "definition_hash": "abc",
            "coverage": {"status": "incomplete", "unresolved_site_count": 2},
            "commands": [
                {"name": "window.resize", "provider": "RuntimeWindow",
                 "description": "Resize window", "category": "Engine",
                 "execution_thread": "Game", "usage": "window.resize <width> <height>",
                 "conditions": {"modes": ["scene3d"]}, "arguments": [{"name": "width"}]},
                {"name": "audio.play", "provider": "AudioPlayer",
                 "description": "Start playback", "category": "Engine",
                 "execution_thread": "Game", "usage": "audio.play", "conditions": {"modes": ["audio-player"]},
                 "arguments": []},
                {"name": "commands.list", "provider": "RuntimeCommand",
                 "description": "List commands", "category": "Engine",
                 "execution_thread": "Immediate", "usage": "commands.list",
                 "conditions": {"modes": []}, "arguments": []},
            ],
        }), encoding="utf-8")
        self.catalog = CommandCatalog(self.path)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_search_filters_and_paginates_offline(self) -> None:
        first = self.catalog.search(provider="RuntimeWindow", mode="scene3d", limit=1)
        self.assertEqual(first["source"], "generated_catalog")
        self.assertEqual(first["commands"][0]["name"], "window.resize")
        self.assertIsNone(first["next_cursor"])
        page = self.catalog.search(query="audio", limit=1)
        self.assertEqual(page["commands"][0]["name"], "audio.play")
        self.assertEqual(page["coverage"]["status"], "incomplete")
        self.assertEqual(self.catalog.search(query="commands.list", mode="tts")["total_matches"], 1)

    def test_describe_returns_schema_and_unknown_name(self) -> None:
        described = self.catalog.describe("window.resize")
        self.assertEqual(described["command"]["arguments"][0]["name"], "width")
        self.assertIn("error", self.catalog.describe("missing.command"))

    def test_catalog_reloads_when_content_identity_changes(self) -> None:
        self.catalog.read()
        catalog = json.loads(self.path.read_text(encoding="utf-8"))
        catalog["commands"].append({
            "name": "stats", "provider": "RuntimeStats", "description": "Combined stats",
            "category": "Engine", "execution_thread": "Immediate", "usage": "stats",
            "conditions": {"modes": []}, "arguments": [],
        })
        self.path.write_text(json.dumps(catalog), encoding="utf-8")
        result = self.catalog.search(query="stats")
        self.assertEqual(result["commands"][0]["name"], "stats")

    def test_rejects_bad_limit(self) -> None:
        with self.assertRaises(ValueError):
            self.catalog.search(limit=101)

    def test_server_offline_tools_do_not_open_transport_or_process(self) -> None:
        import server

        with patch("socket.create_connection", side_effect=AssertionError("socket used")), \
             patch("subprocess.Popen", side_effect=AssertionError("process launched")):
            # The server's default path is the persistent generated catalog.
            self.assertEqual(server.search_engine_commands("window")["source"], "generated_catalog")
            self.assertEqual(server.describe_catalog_command("window.resize")["command"]["name"],
                             "window.resize")


if __name__ == "__main__":
    unittest.main()
