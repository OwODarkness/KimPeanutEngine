import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from command_catalog import CommandCatalog


class OfflineCommandCatalogTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.path = Path(self.temporary.name) / "index.json"
        self.commands = [
            {"name": "window.resize", "module": "window", "provider": "RuntimeWindow",
             "description": "Resize window", "category": "Engine",
             "execution_thread": "Game", "usage": "window.resize <width> <height>",
             "conditions": {"modes": ["scene3d"]}, "arguments": [{"name": "width"}]},
            {"name": "audio.play", "module": "audio", "provider": "AudioPlayer",
             "description": "Start playback", "category": "Engine",
             "execution_thread": "Game", "usage": "audio.play", "conditions": {"modes": ["audio-player"]},
             "arguments": []},
            {"name": "commands.list", "module": "command", "provider": "RuntimeCommand",
             "description": "List commands", "category": "Engine",
             "execution_thread": "Immediate", "usage": "commands.list",
             "conditions": {"modes": []}, "arguments": []},
        ]
        self._write_catalog()
        self.catalog = CommandCatalog(self.path)

    def _write_catalog(self) -> None:
        modules = {}
        for command in self.commands:
            modules.setdefault(command["module"], []).append(command)
        manifest = []
        for name, commands in sorted(modules.items()):
            shard_path = self.path.parent / f"{name}.json"
            data = json.dumps({"schema_version": 2, "module": name,
                               "commands": commands}, sort_keys=True).encode("utf-8")
            shard_path.write_bytes(data)
            manifest.append({"name": name, "path": shard_path.name,
                             "sha256": hashlib.sha256(data).hexdigest(),
                             "command_count": len(commands)})
        self.path.write_text(json.dumps({
            "catalog_schema": "module-shards-v1", "definition_hash": "abc",
            "coverage": {"status": "incomplete", "unresolved_site_count": 2},
            "modules": manifest,
        }), encoding="utf-8")

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_search_filters_and_paginates_offline(self) -> None:
        first = self.catalog.search(provider="RuntimeWindow", mode="scene3d", limit=1)
        self.assertEqual(first["source"], "generated_catalog")
        self.assertEqual(first["commands"][0]["name"], "window.resize")
        self.assertEqual(first["commands"][0]["module"], "window")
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
        self.commands.append({
            "name": "stats", "module": "runtime", "provider": "RuntimeStats",
            "description": "Combined stats", "category": "Engine",
            "execution_thread": "Immediate", "usage": "stats",
            "conditions": {"modes": []}, "arguments": [],
        })
        self._write_catalog()
        result = self.catalog.search(query="stats")
        self.assertEqual(result["commands"][0]["name"], "stats")

    def test_rejects_bad_limit(self) -> None:
        with self.assertRaises(ValueError):
            self.catalog.search(limit=101)

    def test_server_offline_tools_do_not_open_transport_or_process(self) -> None:
        import server

        with patch("socket.create_connection", side_effect=AssertionError("socket used")), \
             patch("subprocess.Popen", side_effect=AssertionError("process launched")):
            self.assertEqual(server.search_engine_commands("window")["source"], "generated_catalog")
            self.assertEqual(server.describe_catalog_command("window.resize")["command"]["name"],
                             "window.resize")


if __name__ == "__main__":
    unittest.main()
