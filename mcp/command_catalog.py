"""Offline reader for generated native command metadata."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
from threading import RLock
from typing import Any


class CommandCatalog:
    """Load module shards listed by the generated index, then cache by content identity."""

    def __init__(self, path: Path) -> None:
        self._path = path
        self._lock = RLock()
        self._identity: str | None = None
        self._catalog: dict[str, Any] | None = None

    def read(self) -> dict[str, Any]:
        index_data = self._path.read_bytes()
        index = json.loads(index_data.decode("utf-8"))
        if not isinstance(index, dict) or index.get("catalog_schema") != "module-shards-v1":
            raise ValueError("generated command catalog index has an invalid shape")
        commands: list[dict[str, Any]] = []
        shard_data: list[bytes] = []
        for module in index.get("modules", []):
            if not isinstance(module, dict) or not isinstance(module.get("path"), str):
                raise ValueError("generated command catalog index has an invalid module entry")
            shard_path = (self._path.parent / module["path"]).resolve()
            if shard_path.parent != self._path.parent.resolve():
                raise ValueError("generated command catalog shard path escapes its directory")
            data = shard_path.read_bytes()
            if hashlib.sha256(data).hexdigest() != module.get("sha256"):
                raise ValueError(f"generated command catalog shard is stale: {module['path']}")
            shard = json.loads(data.decode("utf-8"))
            if (not isinstance(shard, dict) or shard.get("module") != module.get("name")
                    or not isinstance(shard.get("commands"), list)
                    or len(shard["commands"]) != module.get("command_count")):
                raise ValueError(f"generated command catalog shard has an invalid shape: {module['path']}")
            commands.extend(shard["commands"])
            shard_data.append(data)
        identity = hashlib.sha256(index_data + b"".join(shard_data)).hexdigest()
        with self._lock:
            if identity != self._identity:
                self._catalog = {**index, "commands": commands}
                self._identity = identity
            assert self._catalog is not None
            return self._catalog

    def search(
        self,
        query: str = "",
        provider: str | None = None,
        mode: str | None = None,
        limit: int = 25,
        cursor: str | None = None,
        module: str | None = None,
    ) -> dict[str, Any]:
        if not 1 <= limit <= 100:
            raise ValueError("limit must be between 1 and 100")
        catalog = self.read()
        needle = query.casefold().strip()
        matches = []
        for command in catalog["commands"]:
            if module and command.get("module", "").casefold() != module.casefold():
                continue
            if provider and command.get("provider", "").casefold() != provider.casefold():
                continue
            declared_modes = command.get("conditions", {}).get("modes", [])
            if mode and declared_modes and mode not in declared_modes:
                continue
            searchable = " ".join((command.get("name", ""), command.get("module", ""), command.get("provider", ""),
                                   command.get("description", ""))).casefold()
            if needle and needle not in searchable:
                continue
            matches.append(command)
        offset = int(cursor or "0")
        if offset < 0:
            raise ValueError("cursor must be a non-negative offset")
        page = matches[offset:offset + limit]
        next_offset = offset + len(page)
        return {
            "source": "generated_catalog",
            "definition_hash": catalog.get("definition_hash"),
            "coverage": catalog.get("coverage", {}),
            "total_matches": len(matches),
            "commands": [{key: command[key] for key in (
                "name", "module", "provider", "description", "category", "execution_thread", "usage", "conditions"
            )} for command in page],
            "next_cursor": str(next_offset) if next_offset < len(matches) else None,
        }

    def describe(self, name: str) -> dict[str, Any]:
        catalog = self.read()
        for command in catalog["commands"]:
            if command.get("name") == name:
                return {"source": "generated_catalog", "definition_hash": catalog.get("definition_hash"),
                        "coverage": catalog.get("coverage", {}), "command": command}
        return {"source": "generated_catalog", "definition_hash": catalog.get("definition_hash"),
                "coverage": catalog.get("coverage", {}), "error": f"No static command named {name!r}"}
