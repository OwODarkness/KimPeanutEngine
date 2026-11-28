"""Offline reader for generated native command metadata."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
from threading import RLock
from typing import Any


class CommandCatalog:
    """Cache a validated catalog by its content identity."""

    def __init__(self, path: Path) -> None:
        self._path = path
        self._lock = RLock()
        self._identity: str | None = None
        self._catalog: dict[str, Any] | None = None

    def read(self) -> dict[str, Any]:
        data = self._path.read_bytes()
        identity = hashlib.sha256(data).hexdigest()
        with self._lock:
            if identity != self._identity:
                catalog = json.loads(data.decode("utf-8"))
                if not isinstance(catalog, dict) or not isinstance(catalog.get("commands"), list):
                    raise ValueError("generated command catalog has an invalid shape")
                self._catalog = catalog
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
    ) -> dict[str, Any]:
        if not 1 <= limit <= 100:
            raise ValueError("limit must be between 1 and 100")
        catalog = self.read()
        needle = query.casefold().strip()
        matches = []
        for command in catalog["commands"]:
            if provider and command.get("provider", "").casefold() != provider.casefold():
                continue
            declared_modes = command.get("conditions", {}).get("modes", [])
            if mode and declared_modes and mode not in declared_modes:
                continue
            searchable = " ".join((command.get("name", ""), command.get("provider", ""),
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
                "name", "provider", "description", "category", "execution_thread", "usage", "conditions"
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
