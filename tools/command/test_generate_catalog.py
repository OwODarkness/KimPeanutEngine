from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from generate_catalog import CatalogError, canonical_catalog, generate, parse_header


DECLARATION = r'''#ifndef FIXTURE_COMMANDS_H
#define FIXTURE_COMMANDS_H
#include "command/command_declaration.h"
// KP_COMMAND(Fake, Name("ignored"))
const char* sample = R"tag(KP_COMMAND(FakeAgain, Name("ignored")))tag";
KP_COMMAND(WindowResize,
    Name("window.resize"),
    Provider("RuntimeWindow"),
    Description("Resize the active window's client area; \"quoted\""),
    Category(Engine),
    Thread(Game),
    Flags(AgentAllowed, MutatesState),
    Modes("scene3d"),
    Registration(ProviderAttached),
    Requires(Window),
    Arguments(
        Arg(width, UnsignedInteger, Required),
        Arg(enabled, Boolean, Optional, Default(false)),
        Arg(mode, Enum, Optional, Default("wide"), Values("wide", "tall")),
        Arg(amount, Float, Optional, Default(1.5))
    )
);
#endif
'''


class CatalogGeneratorTest(unittest.TestCase):
    def test_rejects_malformed_names_and_non_global_roots(self) -> None:
        for name in ("render..capture", "Render.capture", "cpu-stats", "render._capture",
                     "render.capture_", "render.capture__view", "render.2d", ".capture",
                     "render.", "play", ""):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                source = root / "bad.commands.h"
                source.write_text(DECLARATION.replace('Name("window.resize")', f'Name("{name}")'), encoding="utf-8")
                with self.assertRaisesRegex(CatalogError, "Name must use lowercase"):
                    parse_header(source, root)

    def test_rejects_metadata_in_another_domains_module(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "engine/runtime/command/window.commands.h"
            source.parent.mkdir(parents=True)
            source.write_text(DECLARATION, encoding="utf-8")
            with self.assertRaisesRegex(CatalogError, "belongs to module 'window', not 'command'"):
                canonical_catalog(parse_header(source, root), root)

    def test_runtime_root_filename_does_not_establish_domain_ownership(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "engine/runtime/window.commands.h"
            source.parent.mkdir(parents=True)
            source.write_text(DECLARATION, encoding="utf-8")
            with self.assertRaisesRegex(CatalogError, "belongs to module 'window', not 'runtime'"):
                canonical_catalog(parse_header(source, root), root)

    def test_parses_nested_metadata_and_ignores_comments_and_raw_strings(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "engine" / "runtime" / "window" / "window.commands.h"
            source.parent.mkdir(parents=True)
            source.write_text(DECLARATION, encoding="utf-8")

            commands = parse_header(source, root)
            catalog = canonical_catalog(commands, root)

        self.assertEqual(len(commands), 1)
        command = commands[0]
        self.assertEqual(command.name, "window.resize")
        self.assertEqual(command.arguments[1]["default"], False)
        self.assertEqual(command.arguments[2]["enum_values"], ["wide", "tall"])
        self.assertEqual(command.conditions["requires"], ["Window"])
        properties = catalog["commands"][0]["inputSchema"]["properties"]
        self.assertEqual(properties["width"]["type"], "integer")
        self.assertEqual(properties["width"]["minimum"], 0)
        self.assertEqual(properties["enabled"]["type"], "boolean")
        self.assertEqual(properties["mode"]["type"], "string")
        self.assertEqual(properties["mode"]["enum"], ["wide", "tall"])
        self.assertEqual(properties["amount"]["type"], "number")
        self.assertFalse(catalog["commands"][0]["inputSchema"]["additionalProperties"])

    def test_rejects_computed_metadata_with_source_location(self) -> None:
        malformed = DECLARATION.replace('Name("window.resize")', 'Name(MakeName())')
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "bad.commands.h"
            source.write_text(malformed, encoding="utf-8")
            with self.assertRaisesRegex(CatalogError, r"bad.commands.h:\d+:\d+: Name requires"):
                parse_header(source, root)

    def test_generation_is_deterministic_and_preserves_unchanged_mtimes(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "engine" / "runtime" / "window" / "window.commands.h"
            source.parent.mkdir(parents=True)
            source.write_text(DECLARATION, encoding="utf-8")
            cpp = root / "generated"
            catalog_path = root / "catalog" / "index.json"

            first = generate(root, cpp, catalog_path)
            generated = cpp / "engine" / "runtime" / "window" / "window.commands.generated.h"
            before = (generated.read_bytes(), generated.stat().st_mtime_ns,
                      (catalog_path.parent / "index.json").read_bytes(),
                      (catalog_path.parent / "index.json").stat().st_mtime_ns)
            second = generate(root, cpp, catalog_path)
            after = (generated.read_bytes(), generated.stat().st_mtime_ns,
                     (catalog_path.parent / "index.json").read_bytes(),
                     (catalog_path.parent / "index.json").stat().st_mtime_ns)

        self.assertEqual(first["definition_hash"], second["definition_hash"])
        self.assertEqual(before, after)
        self.assertIn("Bind_WindowResize", before[0].decode("utf-8"))

    def test_decodes_cpp_escapes_and_utf8(self) -> None:
        declaration = DECLARATION.replace(
            'Description("Resize the active window\'s client area; \\"quoted\\"")',
            'Description("Resize \\x57indow – 窗口")',
        )
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "fixture.commands.h"
            source.write_text(declaration, encoding="utf-8")
            command = parse_header(source, root)[0]
        self.assertEqual(command.description, "Resize Window – 窗口")

    def test_semantic_hash_ignores_source_line_shifts(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "engine" / "runtime" / "window" / "window.commands.h"
            source.parent.mkdir(parents=True)
            source.write_text(DECLARATION, encoding="utf-8")
            first = canonical_catalog(parse_header(source, root), root)["definition_hash"]
            source.write_text("\n\n" + DECLARATION, encoding="utf-8")
            second = canonical_catalog(parse_header(source, root), root)["definition_hash"]
        self.assertEqual(first, second)

    def test_duplicate_command_names_fail_catalog_generation(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            first = root / "engine" / "runtime" / "one.commands.h"
            second = root / "engine" / "editor" / "two.commands.h"
            first.parent.mkdir(parents=True)
            second.parent.mkdir(parents=True)
            first.write_text(DECLARATION, encoding="utf-8")
            second.write_text(DECLARATION.replace("WindowResize", "OtherId"), encoding="utf-8")
            from generate_catalog import CatalogError
            with self.assertRaisesRegex(CatalogError, "duplicate command name"):
                canonical_catalog(parse_header(first, root) + parse_header(second, root), root)


if __name__ == "__main__":
    unittest.main()
