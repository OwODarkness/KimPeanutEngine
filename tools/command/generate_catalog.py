#!/usr/bin/env python3
"""Parse restricted KP_COMMAND declarations and export C++ bindings/catalog JSON."""

from __future__ import annotations

import argparse
import ast
import hashlib
import json
import os
import re
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


GENERATOR_VERSION = "3"
SCHEMA_VERSION = "2"
COMMAND_SUFFIX = ".commands.h"
EXCLUDED_PARTS = {"test", "tests", "third_party", "build", "save"}
GLOBAL_COMMAND_NAMES = {"help", "stats", "shutdown", "version"}
COMMAND_NAME = re.compile(r"[a-z][a-z0-9]*(?:_[a-z0-9]+)*(?:\.[a-z][a-z0-9]*(?:_[a-z0-9]+)*)*")
VALUE_TYPES = {
    "Boolean": "boolean",
    "SignedInteger": "integer",
    "UnsignedInteger": "unsigned integer",
    "Float": "float",
    "String": "string",
    "Enum": "enum",
}
CATEGORIES = {"Engine", "Render", "Gameplay", "Script", "Debug", "Test"}
THREADS = {"Immediate", "Game", "Render", "Async"}
FLAGS = {
    "DevelopmentOnly",
    "EditorOnly",
    "LuaAllowed",
    "AgentAllowed",
    "MutatesState",
    "Destructive",
}


class CatalogError(ValueError):
    pass


@dataclass(frozen=True)
class Token:
    kind: str
    value: str
    line: int
    column: int


@dataclass(frozen=True)
class Call:
    name: str
    args: tuple[Any, ...]


@dataclass(frozen=True)
class Command:
    declaration_id: str
    name: str
    provider: str
    description: str
    category: str
    execution_thread: str
    flags: tuple[str, ...]
    arguments: tuple[dict[str, Any], ...]
    conditions: dict[str, Any]
    source: str
    line: int


def _decode_string(raw: str, path: Path, line: int, column: int) -> str:
    try:
        try:
            return json.loads(raw)
        except json.JSONDecodeError:
            decoded = ast.literal_eval(raw)
            if not isinstance(decoded, str):
                raise ValueError("literal is not a string")
            return decoded
    except (json.JSONDecodeError, ValueError, SyntaxError) as error:
        reason = getattr(error, "msg", str(error))
        raise CatalogError(f"{path}:{line}:{column}: malformed string literal: {reason}") from error


def _strip_directives(source: str, path: Path) -> str:
    lines = source.splitlines(keepends=True)
    directives: list[tuple[int, str, str]] = []
    output: list[str] = []
    for number, line in enumerate(lines, 1):
        match = re.match(r"\s*#\s*([A-Za-z_][A-Za-z_0-9]*)(.*?)(?:\r?\n)?$", line)
        if match is None:
            output.append(line)
            continue
        name, value = match.group(1), match.group(2).strip()
        directives.append((number, name, value))
        output.append("\n" if line.endswith("\n") else "")

    if not directives:
        return "".join(output)
    allowed = {"include", "pragma", "ifndef", "define", "endif"}
    for number, name, _ in directives:
        if name not in allowed:
            raise CatalogError(f"{path}:{number}: unsupported preprocessor directive #{name}")
    if any(name in {"ifndef", "define", "endif"} for _, name, _ in directives):
        if len(directives) < 3 or directives[0][1] != "ifndef" or directives[-1][1] != "endif":
            raise CatalogError(f"{path}: only a conventional header guard is supported")
        guard = directives[0][2]
        if not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", guard):
            raise CatalogError(f"{path}:{directives[0][0]}: malformed header guard")
        if directives[1][1] != "define" or directives[1][2].split()[:1] != [guard]:
            raise CatalogError(f"{path}:{directives[1][0]}: header guard must be defined immediately")
        if sum(1 for _, name, _ in directives if name == "ifndef") != 1 or \
                sum(1 for _, name, _ in directives if name == "endif") != 1:
            raise CatalogError(f"{path}: nested or conditional command declarations are unsupported")
        if any(name in {"ifndef", "define", "endif"} for _, name, _ in directives[2:-1]):
            raise CatalogError(f"{path}: nested or conditional command declarations are unsupported")
    return "".join(output)


def tokenize(source: str, path: Path) -> list[Token]:
    source = _strip_directives(source, path)
    tokens: list[Token] = []
    index = 0
    line = 1
    column = 1
    size = len(source)

    def advance(fragment: str) -> None:
        nonlocal line, column
        newlines = fragment.count("\n")
        if newlines:
            line += newlines
            column = len(fragment.rsplit("\n", 1)[-1]) + 1
        else:
            column += len(fragment)

    while index < size:
        char = source[index]
        if char.isspace():
            advance(char)
            index += 1
            continue
        if source.startswith("//", index):
            end = source.find("\n", index)
            end = size if end < 0 else end
            advance(source[index:end])
            index = end
            continue
        if source.startswith("/*", index):
            end = source.find("*/", index + 2)
            if end < 0:
                raise CatalogError(f"{path}:{line}:{column}: unterminated block comment")
            end += 2
            fragment = source[index:end]
            advance(fragment)
            index = end
            continue

        start_line, start_column = line, column
        raw_match = re.match(r'R"([^ ()\\\t\r\n]{0,16})\(', source[index:])
        if raw_match:
            delimiter = raw_match.group(1)
            body_start = index + raw_match.end()
            terminator = ")" + delimiter + '"'
            end = source.find(terminator, body_start)
            if end < 0:
                raise CatalogError(f"{path}:{line}:{column}: unterminated raw string")
            value = source[body_start:end]
            finish = end + len(terminator)
            fragment = source[index:finish]
            tokens.append(Token("string", value, start_line, start_column))
            advance(fragment)
            index = finish
            continue
        if char == '"':
            cursor = index + 1
            escaped = False
            while cursor < size:
                current = source[cursor]
                if current == '"' and not escaped:
                    break
                if current == "\n" and not escaped:
                    raise CatalogError(f"{path}:{start_line}:{start_column}: newline in string literal")
                if current == "\\" and not escaped:
                    escaped = True
                else:
                    escaped = False
                cursor += 1
            if cursor >= size:
                raise CatalogError(f"{path}:{start_line}:{start_column}: unterminated string literal")
            raw = source[index:cursor + 1]
            value = _decode_string(raw, path, start_line, start_column)
            tokens.append(Token("string", value, start_line, start_column))
            advance(source[index:cursor + 1])
            index = cursor + 1
            continue
        identifier = re.match(r"[A-Za-z_][A-Za-z_0-9]*", source[index:])
        if identifier:
            value = identifier.group(0)
            tokens.append(Token("identifier", value, start_line, start_column))
            advance(value)
            index += len(value)
            continue
        number = re.match(r"(?:0[xX][0-9A-Fa-f]+|(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?)", source[index:])
        if number:
            value = number.group(0)
            tokens.append(Token("number", value, start_line, start_column))
            advance(value)
            index += len(value)
            continue
        if char == "'":
            raise CatalogError(f"{path}:{line}:{column}: character literals are unsupported in command metadata")
        tokens.append(Token("punct", char, start_line, start_column))
        advance(char)
        index += 1
    return tokens


class Parser:
    def __init__(self, tokens: list[Token], path: Path, relative_path: str):
        self.tokens = tokens
        self.path = path
        self.relative_path = relative_path
        self.index = 0

    def parse(self) -> list[Command]:
        commands: list[Command] = []
        while self.index < len(self.tokens):
            token = self.tokens[self.index]
            if token.kind == "identifier" and token.value == "KP_COMMAND":
                commands.append(self._parse_command())
            else:
                self.index += 1
        return commands

    def _parse_command(self) -> Command:
        marker = self.tokens[self.index]
        self.index += 1
        if not self._take("("):
            self._error(marker, "KP_COMMAND must be followed by parentheses")
        groups = self._arguments(marker)
        if not groups or not isinstance(groups[0], str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", groups[0]):
            self._error(marker, "first KP_COMMAND argument must be a declaration identifier")
        fields: dict[str, Call] = {}
        for node in groups[1:]:
            if not isinstance(node, Call):
                self._error(marker, "command fields must use Field(value) syntax")
            if node.name in fields:
                self._error(marker, f"duplicate field '{node.name}'")
            fields[node.name] = node
        allowed = {"Name", "Provider", "Description", "Category", "Thread", "Flags",
                   "Arguments", "Build", "Modes", "Registration", "Requires"}
        unknown = sorted(set(fields) - allowed)
        if unknown:
            self._error(marker, f"unsupported field '{unknown[0]}'")
        required = {"Name", "Provider", "Description", "Category", "Thread", "Flags",
                    "Arguments", "Registration"}
        missing = sorted(required - set(fields))
        if missing:
            self._error(marker, f"missing required field '{missing[0]}'")

        name = self._string_field(fields["Name"], marker)
        provider = self._string_field(fields["Provider"], marker)
        description = self._string_field(fields["Description"], marker)
        category = self._identifier_field(fields["Category"], marker)
        thread = self._identifier_field(fields["Thread"], marker)
        if not COMMAND_NAME.fullmatch(name) or ("." not in name and name not in GLOBAL_COMMAND_NAMES):
            self._error(marker, "Name must use lowercase snake_case segments; bare names are reserved for global commands")
        if not provider:
            self._error(marker, "Provider must not be empty")
        if category not in CATEGORIES:
            self._error(marker, f"unknown command category '{category}'")
        if thread not in THREADS:
            self._error(marker, f"unknown execution thread '{thread}'")
        flags = self._identifier_list(fields["Flags"], marker)
        if len(set(flags)) != len(flags):
            self._error(marker, "Flags contains a duplicate value")
        for flag in flags:
            if flag not in FLAGS:
                self._error(marker, f"unknown command flag '{flag}'")
        arguments = self._parse_arguments(fields["Arguments"], marker)
        registration = self._identifier_list(fields["Registration"], marker)
        if not registration:
            self._error(marker, "Registration must name at least one attachment condition")
        build = self._condition_list(fields.get("Build"), "Build", marker)
        modes = self._string_list(fields.get("Modes"), marker)
        requires = self._identifier_list(fields.get("Requires", Call("Requires", ())), marker)
        if len(set(modes)) != len(modes):
            self._error(marker, "Modes contains a duplicate value")
        if len(set(requires)) != len(requires):
            self._error(marker, "Requires contains a duplicate value")
        return Command(
            declaration_id=groups[0], name=name, provider=provider, description=description,
            category=category, execution_thread=thread, flags=tuple(flags),
            arguments=tuple(arguments),
            conditions={"build": build, "modes": modes, "registration": registration,
                        "requires": requires},
            source=self.relative_path, line=marker.line)

    def _parse_arguments(self, field: Call, marker: Token) -> list[dict[str, Any]]:
        if field.name != "Arguments":
            self._error(marker, "Arguments must use Arguments(Arg(...), ...) syntax")
        result: list[dict[str, Any]] = []
        names: set[str] = set()
        for arg in field.args:
            if not isinstance(arg, Call) or arg.name != "Arg" or len(arg.args) < 3:
                self._error(marker, "each argument must use Arg(name, type, Required|Optional, ...)")
            name, type_name, presence, *options = arg.args
            if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", name):
                self._error(marker, "argument name must be an identifier")
            if name in names:
                self._error(marker, f"duplicate argument '{name}'")
            names.add(name)
            if not isinstance(type_name, str) or type_name not in VALUE_TYPES:
                self._error(marker, f"unsupported type for argument '{name}'")
            if presence not in {"Required", "Optional"}:
                self._error(marker, f"argument '{name}' must declare Required or Optional")
            default: Any = None
            has_default = False
            values: list[str] = []
            for option in options:
                if not isinstance(option, Call) or option.name not in {"Default", "Values"}:
                    self._error(marker, f"unsupported option on argument '{name}'")
                if option.name == "Default":
                    if has_default or len(option.args) != 1:
                        self._error(marker, f"argument '{name}' has a malformed or duplicate Default")
                    default = option.args[0]
                    has_default = True
                else:
                    if values or not all(isinstance(value, str) for value in option.args):
                        self._error(marker, f"argument '{name}' has malformed Values")
                    values = list(option.args)
            if presence == "Required" and has_default:
                self._error(marker, f"required argument '{name}' cannot have a default")
            if type_name == "Enum":
                if not values or len(set(values)) != len(values):
                    self._error(marker, f"enum argument '{name}' requires unique Values")
                if has_default and default not in values:
                    self._error(marker, f"enum default for '{name}' must be one of its Values")
            elif values:
                self._error(marker, f"non-enum argument '{name}' cannot declare Values")
            if has_default and not self._valid_default(type_name, default):
                self._error(marker, f"default for '{name}' does not match type {type_name}")
            result.append({"name": name, "type": VALUE_TYPES[type_name],
                           "cpp_type": type_name, "required": presence == "Required",
                           "has_default": has_default, "default": default if has_default else None,
                           "enum_values": values})
        return result

    @staticmethod
    def _valid_default(type_name: str, value: Any) -> bool:
        if type_name == "Boolean": return isinstance(value, bool)
        if type_name == "SignedInteger": return isinstance(value, int) and not isinstance(value, bool) and -(2**63) <= value < 2**63
        if type_name == "UnsignedInteger": return isinstance(value, int) and not isinstance(value, bool) and 0 <= value < 2**64
        if type_name == "Float": return isinstance(value, (float, int)) and not isinstance(value, bool)
        if type_name in {"String", "Enum"}: return isinstance(value, str)
        return False

    def _condition_list(self, field: Call | None, expected: str, marker: Token) -> list[dict[str, str]]:
        if field is None:
            return []
        if field.name != expected:
            self._error(marker, f"{expected} field is malformed")
        result: list[dict[str, str]] = []
        for value in field.args:
            if not isinstance(value, Call) or value.name not in {"Target", "Feature"} or len(value.args) != 1 or not isinstance(value.args[0], str):
                self._error(marker, f"{expected} supports Target(\"...\") and Feature(\"...\")")
            result.append({"kind": value.name.lower(), "value": value.args[0]})
        if len({(item["kind"], item["value"]) for item in result}) != len(result):
            self._error(marker, f"{expected} contains a duplicate condition")
        return result

    def _string_list(self, field: Call | None, marker: Token) -> list[str]:
        if field is None:
            return []
        if field.name != "Modes" or not all(isinstance(value, str) and value for value in field.args):
            self._error(marker, "Modes requires one or more non-empty string literals")
        return list(field.args)

    def _identifier_list(self, field: Call, marker: Token) -> list[str]:
        if not all(isinstance(value, str) and re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", value) for value in field.args):
            self._error(marker, f"{field.name} values must be identifiers")
        return list(field.args)

    def _string_field(self, field: Call, marker: Token) -> str:
        if len(field.args) != 1 or not isinstance(field.args[0], str):
            self._error(marker, f"{field.name} requires exactly one string literal")
        return field.args[0]

    def _identifier_field(self, field: Call, marker: Token) -> str:
        if len(field.args) != 1 or not isinstance(field.args[0], str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", field.args[0]):
            self._error(marker, f"{field.name} requires exactly one identifier")
        return field.args[0]

    def _arguments(self, marker: Token) -> tuple[Any, ...]:
        args: list[Any] = []
        while True:
            args.append(self._expression(marker))
            if self._take(","):
                if self._peek(")"):
                    self.index += 1
                    return tuple(args)
                continue
            if self._take(")"):
                return tuple(args)
            self._error(marker, "expected ',' or ')' in KP_COMMAND")

    def _expression(self, marker: Token) -> Any:
        if self.index >= len(self.tokens):
            self._error(marker, "unexpected end of command declaration")
        token = self.tokens[self.index]
        self.index += 1
        if token.kind == "string": return token.value
        if token.kind == "identifier":
            if token.value in {"true", "false"}:
                return token.value == "true"
            if self._take("("):
                args: list[Any] = []
                if self._take(")"):
                    return Call(token.value, ())
                while True:
                    args.append(self._expression(marker))
                    if self._take(","):
                        if self._peek(")"):
                            self.index += 1
                            break
                        continue
                    if self._take(")"):
                        break
                    self._error(marker, f"expected ',' or ')' in {token.value}")
                return Call(token.value, tuple(args))
            return token.value
        if token.kind == "number":
            try:
                if token.value.lower().startswith("0x"):
                    return int(token.value, 16)
                if any(char in token.value for char in ".eE"):
                    return float(token.value)
                return int(token.value, 10)
            except ValueError as error:
                self._error(token, "malformed numeric literal")
        if token.value == "-":
            if self.index >= len(self.tokens) or self.tokens[self.index].kind != "number":
                self._error(token, "minus must precede a numeric literal")
            number = self.tokens[self.index]
            self.index += 1
            value = float(number.value) if any(char in number.value for char in ".eE") else int(number.value, 0)
            return -value
        self._error(token, f"unsupported token '{token.value}' in command metadata")

    def _take(self, value: str) -> bool:
        if self.index < len(self.tokens) and self.tokens[self.index].value == value:
            self.index += 1
            return True
        return False

    def _peek(self, value: str) -> bool:
        return self.index < len(self.tokens) and self.tokens[self.index].value == value

    def _error(self, token: Token, message: str) -> None:
        raise CatalogError(f"{self.path}:{token.line}:{token.column}: {message}")


def parse_header(path: Path, source_root: Path) -> list[Command]:
    relative = path.relative_to(source_root).as_posix()
    try:
        source = path.read_text(encoding="utf-8")
    except UnicodeDecodeError as error:
        raise CatalogError(f"{path}: source must be UTF-8: {error}") from error
    return Parser(tokenize(source, path), path, relative).parse()


def discover_headers(source_root: Path) -> list[Path]:
    roots = [source_root / "engine" / name for name in ("runtime", "editor", "module")]
    return sorted(
        path
        for root in roots if root.is_dir()
        for path in root.rglob(f"*{COMMAND_SUFFIX}")
        if not any(part.lower() in EXCLUDED_PARTS for part in path.relative_to(source_root).parts)
    )


def _command_json(command: Command) -> dict[str, Any]:
    arguments = []
    for argument in command.arguments:
        item = {key: value for key, value in argument.items()
                if key not in {"cpp_type", "has_default", "default"}}
        if argument["has_default"]:
            item["default"] = argument["default"]
        arguments.append(item)
    input_properties: dict[str, Any] = {}
    required: list[str] = []
    for argument in command.arguments:
        json_schema_type = {
            "boolean": "boolean",
            "integer": "integer",
            "unsigned integer": "integer",
            "float": "number",
            "string": "string",
            "enum": "string",
        }[argument["type"]]
        prop: dict[str, Any] = {
            "type": json_schema_type,
            "x-command-type": argument["type"],
        }
        if argument["cpp_type"] == "UnsignedInteger":
            prop["minimum"] = 0
            prop["maximum"] = 2**64 - 1
        elif argument["cpp_type"] == "SignedInteger":
            prop["minimum"] = -(2**63)
            prop["maximum"] = 2**63 - 1
        if argument["type"] == "enum":
            prop["enum"] = argument["enum_values"]
        if argument["has_default"]:
            prop["default"] = argument["default"]
        input_properties[argument["name"]] = prop
        if argument["required"]:
            required.append(argument["name"])
    usage = command.name + " " + " ".join(
        f"<{arg['name']}>" if arg["required"] else f"[{arg['name']}]"
        for arg in command.arguments)
    return {
        "id": f"{command.source}::{command.declaration_id}",
        "name": command.name,
        "module": _command_module(command.source),
        "provider": command.provider,
        "description": command.description,
        "category": command.category,
        "execution_thread": command.execution_thread,
        "flags": list(command.flags),
        "arguments": arguments,
        "inputSchema": {"type": "object", "properties": input_properties,
                        "required": required, "additionalProperties": False},
        "usage": usage.rstrip(),
        "conditions": command.conditions,
        "source": {"path": command.source, "line": command.line},
    }


def _command_module(source: str) -> str:
    """Return the source-owning engine module for a declared command."""
    parts = Path(source).parts
    if len(parts) >= 3 and parts[0] == "engine":
        if parts[1] == "module":
            return parts[2]
        if parts[1] == "runtime":
            if len(parts) >= 4:
                return parts[2]
            return "runtime"
    return "editor" if len(parts) >= 2 and parts[:2] == ("engine", "editor") else "engine"


def canonical_catalog(commands: list[Command], source_root: Path) -> dict[str, Any]:
    entries = [_command_json(command) for command in commands]
    entries.sort(key=lambda entry: (entry["name"], entry["id"]))
    names: dict[str, dict[str, Any]] = {}
    for entry in entries:
        prior = names.get(entry["name"])
        if prior is not None:
            raise CatalogError(
                f"duplicate command name '{entry['name']}' at {entry['source']['path']}:{entry['source']['line']} "
                f"and {prior['source']['path']}:{prior['source']['line']}"
            )
        names[entry["name"]] = entry
    for command in commands:
        if not command.source.startswith(("engine/runtime/", "engine/module/", "engine/editor/")):
            continue
        domain = command.name.split(".", 1)[0]
        owner = {"commands": "command", "actor": "gameplay_command", "help": "command",
                 "shutdown": "runtime", "version": "runtime"}.get(domain, domain)
        actual_owner = _command_module(command.source)
        if owner != actual_owner:
            raise CatalogError(
                f"{command.source}:{command.line}: command '{command.name}' belongs to module "
                f"'{owner}', not '{actual_owner}'; move its declaration to its domain provider")
    semantic_entries = [{key: value for key, value in entry.items() if key != "source"}
                        for entry in entries]
    semantic = json.dumps(semantic_entries, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")
    definition_hash = hashlib.sha256(semantic).hexdigest()
    audit = audit_sources(source_root, commands)
    input_parts = [f"generator:{GENERATOR_VERSION}\nschema:{SCHEMA_VERSION}\n",
                   f"command-source-audit:{audit['input_fingerprint']}\n"]
    for path in discover_headers(source_root):
        relative = path.relative_to(source_root).as_posix()
        input_parts.append(f"{relative}\0{hashlib.sha256(path.read_bytes()).hexdigest()}\n")
    input_fingerprint = hashlib.sha256("".join(input_parts).encode("utf-8")).hexdigest()
    return {
        "schema_version": SCHEMA_VERSION,
        "generator_version": GENERATOR_VERSION,
        "definition_hash": definition_hash,
        "input_fingerprint": input_fingerprint,
        "coverage": {"static_definitions": len(entries),
                     "conditional_definitions": sum(bool(entry["conditions"]["build"] or entry["conditions"]["modes"] or entry["conditions"]["requires"]) for entry in entries),
                     "dynamic_exclusions": ["Lua-defined commands", "runtime-created plugin commands"],
                     "unresolved_site_count": len(audit["unresolved_sites"]),
                     "status": "incomplete" if audit["unresolved_sites"] else "static-sites-accounted",
                     "audit_scope": "CommandRegistry/CommandDesc source-shape scan; not C++ reachability analysis",
                     "unresolved_sites": audit["unresolved_sites"]},
        "commands": entries,
    }


def _cpp_value(argument: dict[str, Any]) -> str:
    value = argument["default"]
    kind = argument["cpp_type"]
    if kind == "Boolean": return "true" if value else "false"
    if kind == "SignedInteger": return f"int64_t{{{value}}}"
    if kind == "UnsignedInteger": return f"uint64_t{{{value}}}"
    if kind == "Float": return f"double{{{repr(float(value))}}}"
    if kind == "String" or kind == "Enum": return "std::string{" + json.dumps(value, ensure_ascii=False) + "}"
    raise CatalogError(f"unsupported generated C++ value type {kind}")


def generated_header(commands: list[Command], source: str, definition_hash: str) -> str:
    relative = Path(source)
    namespace = "_".join(re.sub(r"[^A-Za-z0-9_]", "_", part) for part in relative.with_suffix("").parts)
    lines = [
        "// Generated by tools/command/generate_catalog.py. Do not edit.",
        "#pragma once",
        "#include <cstdint>",
        "#include <string>",
        "#include <utility>",
        '#include "command/command_types.h"',
        "namespace kpengine::runtime::command::generated::" + namespace,
        "{",
        f'    inline constexpr char kDefinitionHash[] = "{definition_hash}";',
    ]
    for command in commands:
        lines.extend([
            f"    inline CommandDesc Bind_{command.declaration_id}(CommandHandler handler)",
            "    {",
            "        return {",
            f"            {json.dumps(command.name, ensure_ascii=False)},",
            f"            {json.dumps(command.provider, ensure_ascii=False)},",
            f"            {json.dumps(command.description, ensure_ascii=False)},",
            f"            CommandCategory::{command.category},",
            "            " + (" | ".join(f"CommandFlags::{flag}" for flag in command.flags) if command.flags else "CommandFlags::None") + ",",
            "            {{" + ", ".join(
                "CommandArgumentDesc{" + ", ".join([
                    json.dumps(arg["name"], ensure_ascii=False),
                    f"CommandValueType::{arg['cpp_type']}",
                    "true" if arg["required"] else "false",
                    _cpp_value(arg) if arg["has_default"] else "{}",
                    "{" + ", ".join(json.dumps(value, ensure_ascii=False) for value in arg["enum_values"]) + "}",
                ]) + "}"
                for arg in command.arguments) + "}},",
            "            std::move(handler),",
            f"            CommandThread::{command.execution_thread}}};",
            "    }",
        ])
    lines.extend(["}", ""])
    return "\n".join(lines)


def _write_if_changed(path: Path, data: bytes) -> bool:
    if path.exists() and path.read_bytes() == data:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=path.name + ".", delete=False) as stream:
        temporary = Path(stream.name)
        stream.write(data)
    os.replace(temporary, path)
    return True


def _safe_output(cpp_root: Path, source: str) -> Path:
    relative = Path(source)
    name = relative.name.removesuffix(COMMAND_SUFFIX) + ".commands.generated.h"
    return cpp_root / relative.parent / name


def _catalog_outputs(catalog: dict[str, Any]) -> dict[str, bytes]:
    commands_by_module: dict[str, list[dict[str, Any]]] = {}
    for command in catalog["commands"]:
        commands_by_module.setdefault(command["module"], []).append(command)
    outputs: dict[str, bytes] = {}
    modules = []
    for module, commands in sorted(commands_by_module.items()):
        semantic = [{key: value for key, value in command.items() if key != "source"}
                    for command in commands]
        module_hash = hashlib.sha256(json.dumps(
            semantic, ensure_ascii=False, sort_keys=True, separators=(",", ":")
        ).encode("utf-8")).hexdigest()
        shard = {"schema_version": SCHEMA_VERSION, "module": module,
                 "definition_hash": module_hash, "commands": commands}
        shard_bytes = (json.dumps(shard, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
        relative_path = f"{module}.json"
        outputs[relative_path] = shard_bytes
        modules.append({"name": module, "path": relative_path,
                        "sha256": hashlib.sha256(shard_bytes).hexdigest(),
                        "command_count": len(commands), "definition_hash": module_hash})
    index = {key: value for key, value in catalog.items() if key != "commands"}
    index.update({"catalog_schema": "module-shards-v1", "modules": modules})
    outputs["index.json"] = (json.dumps(index, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
    return outputs


def generate(source_root: Path, cpp_root: Path, catalog_path: Path) -> dict[str, Any]:
    headers = discover_headers(source_root)
    commands_by_header: dict[str, list[Command]] = {}
    all_commands: list[Command] = []
    for path in headers:
        parsed = parse_header(path, source_root)
        relative = path.relative_to(source_root).as_posix()
        commands_by_header[relative] = parsed
        all_commands.extend(parsed)
    catalog = canonical_catalog(all_commands, source_root)
    generated_files = [_safe_output(cpp_root, source) for source in commands_by_header]
    manifest_path = cpp_root / "engine_commands.generated.manifest.json"
    old_outputs: list[Path] = []
    if manifest_path.exists():
        try:
            old_manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            old_outputs = [cpp_root / item for item in old_manifest.get("outputs", [])]
        except (OSError, json.JSONDecodeError):
            old_outputs = []

    hash_header = cpp_root / "engine_command_catalog_identity.generated.h"
    hash_text = "\n".join([
        "// Generated by tools/command/generate_catalog.py. Do not edit.",
        "#pragma once",
        "#define KPENGINE_COMMAND_CATALOG_DEFINITION_HASH \"" + catalog["definition_hash"] + "\"",
        "#define KPENGINE_COMMAND_CATALOG_SCHEMA_VERSION " + str(SCHEMA_VERSION),
        "",
    ])
    for source, commands in commands_by_header.items():
        _write_if_changed(_safe_output(cpp_root, source), generated_header(commands, source, catalog["definition_hash"]).encode("utf-8"))
    _write_if_changed(hash_header, hash_text.encode("utf-8"))
    catalog_path.parent.mkdir(parents=True, exist_ok=True)
    catalog_outputs = _catalog_outputs(catalog)
    index_path = catalog_path.parent / "index.json"
    previous_shards: set[str] = set()
    if index_path.exists():
        try:
            previous_index = json.loads(index_path.read_text(encoding="utf-8"))
            previous_shards = {item["path"] for item in previous_index.get("modules", [])
                               if isinstance(item, dict) and isinstance(item.get("path"), str)}
        except (OSError, json.JSONDecodeError):
            previous_shards = set()
    for relative_path, data in catalog_outputs.items():
        if relative_path != "index.json":
            _write_if_changed(catalog_path.parent / relative_path, data)
    _write_if_changed(index_path, catalog_outputs["index.json"])
    current_shards = set(catalog_outputs) - {"index.json"}
    for stale_name in previous_shards - current_shards:
        if Path(stale_name).name == stale_name:
            (catalog_path.parent / stale_name).unlink(missing_ok=True)
    output_paths = [path.relative_to(cpp_root).as_posix() for path in generated_files]
    output_paths.append(hash_header.relative_to(cpp_root).as_posix())
    _write_if_changed(manifest_path, (json.dumps({"outputs": sorted(output_paths)}, indent=2) + "\n").encode("utf-8"))
    current_outputs = set(output_paths)
    if catalog_path.parent.resolve().is_relative_to(cpp_root.resolve()):
        current_outputs.update(
            (catalog_path.parent / relative_path).relative_to(cpp_root).as_posix()
            for relative_path in catalog_outputs
        )
    for stale in old_outputs:
        if stale.relative_to(cpp_root).as_posix() not in current_outputs:
            stale.unlink(missing_ok=True)
    return catalog


def check_catalog(source_root: Path, catalog_path: Path) -> dict[str, Any]:
    headers = discover_headers(source_root)
    commands = [command for path in headers for command in parse_header(path, source_root)]
    catalog = canonical_catalog(commands, source_root)
    expected_outputs = _catalog_outputs(catalog)
    for relative_path, expected in expected_outputs.items():
        path = catalog_path.parent / relative_path
        if not path.exists() or path.read_bytes() != expected:
            raise CatalogError(f"catalog is stale: run generate_catalog.py --generate --catalog {catalog_path}")
    actual = json.loads((catalog_path.parent / "index.json").read_text(encoding="utf-8"))
    return {**actual, "commands": catalog["commands"]}


def audit_sources(source_root: Path, declarations: list[Command]) -> dict[str, Any]:
    declared_sources = {command.source for command in declarations}
    candidates: list[dict[str, Any]] = []
    input_parts: list[str] = []
    pattern = re.compile(r"\b(?:\w+\.)?Register\s*\(")
    for path in sorted(source_root.rglob("*.cpp")):
        relative = path.relative_to(source_root).as_posix()
        parts = {part.lower() for part in Path(relative).parts}
        if parts & EXCLUDED_PARTS:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        command_markers = re.search(r"\bCommandDesc\b|command_registry", text)
        if command_markers is None:
            continue
        input_parts.append(relative + "\0" + hashlib.sha256(text.encode("utf-8")).hexdigest() + "\n")
        registrations = len(pattern.findall(text)) - len(
            re.findall(r"\bCommandRegistry::Register\s*\(", text)
        )
        if not registrations and not re.search(r"\bCommandDesc\s+\w+\s*\{", text):
            continue
        binders = len(re.findall(r"\bBind_[A-Za-z_][A-Za-z_0-9]*\s*\(", text))
        direct_builtin = ("command/command_registry.cpp" in relative and
                          "InstallBuiltins" in text and "entries.emplace" in text and
                          "Bind_CommandsList" not in text)
        if direct_builtin:
            candidates.append({"path": relative, "kind": "built-in insertion bypasses Register"})
        elif registrations > binders or (registrations == 0 and "CommandDesc" in text):
            candidates.append({"path": relative, "kind": "possible native registration not migrated",
                               "registration_calls": registrations, "generated_bindings": binders})
    return {"declared_headers": sorted(declared_sources), "unresolved_sites": candidates,
            "input_fingerprint": hashlib.sha256("".join(input_parts).encode("utf-8")).hexdigest()}


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--cpp-dir", type=Path)
    parser.add_argument("--catalog", type=Path, default=None)
    parser.add_argument("--generate", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--audit", action="store_true")
    args = parser.parse_args(argv)
    source_root = args.source_root.resolve()
    catalog_path = (args.catalog or source_root / "mcp" / "command" / "index.json").resolve()
    try:
        headers = discover_headers(source_root)
        commands = [command for path in headers for command in parse_header(path, source_root)]
        if args.audit:
            report = audit_sources(source_root, commands)
            print(json.dumps(report, ensure_ascii=False, indent=2))
            if report["unresolved_sites"]:
                return 2
        if args.check:
            catalog = check_catalog(source_root, catalog_path)
            print(f"catalog current: {len(catalog['commands'])} static definitions; hash {catalog['definition_hash']}")
        if args.generate:
            cpp_dir = args.cpp_dir or source_root / "build" / "command-generated"
            catalog = generate(source_root, cpp_dir.resolve(), catalog_path)
            print(f"generated {len(catalog['commands'])} commands; hash {catalog['definition_hash']}")
        if not args.generate and not args.check and not args.audit:
            parser.error("select --generate, --check, or --audit")
    except (CatalogError, OSError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
