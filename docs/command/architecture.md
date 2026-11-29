# Command Architecture

The [C9 design](.plan/C9.md) generates offline metadata for all 74 current
native definitions, with zero unresolved native registration sites in its
source-shape audit. The [migration map](.plan/C9-naming.md) records 48 applied
renames and their domain owners. Dynamic registration remains outside the audit.

`RuntimeCommand` owns API-neutral descriptors, schema validation, capability
checks, dispatch, Game-lane queuing, and terminal results. Subsystems register
their own commands; the registry never depends on Editor, ImGui, Lua, Render,
or native graphics types.

Registration returns a move-only `CommandRegistration`; providers retain it for
their callable lifetime and handlers retain shared service state rather than raw
pointers. Queued work keeps its original registration identity, so it cannot
call a replacement provider. Shutdown terminally completes registry-owned work;
subsystems still own their underlying async operations.

Text parses into the same typed `CommandCall` as structured callers. Game-lane
work queues to `Engine::GameTick`; `Pending` requires a registry completion sink.
Origin flags and explicit capabilities protect Agent, Lua, mutating, destructive,
development, and editor-only commands.

`render.screenshot` is declared and registered by `RuntimeRenderCommand` under
`render/command/`. It maps rendered/diagnostic view names to capture roles and
uses an injected export callback. `window.screenshot` is declared and registered
by `RuntimeWindowCommand`; its injected callback captures the full presented
client area. `RuntimeScreenshotCommand` supplies export adapters without
registering commands. Path policy, PNG export and terminal results stay with
Runtime Screenshot; GPU readback and retirement stay with Render/Graphics.

Render settings and diagnostic handlers live in the Render command adapter,
and Level owns its reload adapter. Runtime composition supplies render resolvers,
settings submission and application reload operations and retains attachment
tokens. Feature providers and Editor bridges keep their own declarations and
registration. No Render-to-Runtime-global, Editor or MCP dependency was added.

Canonical names use lowercase snake_case segments separated by dots. Bare root
names are reserved for global operations. Generation checks the declaration's
source module against its namespace; native registration checks the grammar.
Checks run at generation/registration, not per frame. Names changed directly,
without native aliases; update old callers using the migration map. The MCP
capture tool routes its engine_window option to window.screenshot.

The `Script` target owns the optional Lua adapter in
`script/command/LuaCommandBridge`. It depends downward on `RuntimeCommand` and
sol2, while `RuntimeCommand` remains independent of Lua. The bridge creates
`engine.command.list`, `help`, `execute`, `poll`, and `cancel`; it translates
Lua primitives/tables into `CommandCall` values and converts structured results
back to Lua tables. Lua may execute only descriptors marked `LuaAllowed` and
still passes capability checks.

## Offline command metadata (C9)

Provider-owned macro declarations feed a restricted offline parser and one
canonical metadata model. It generates existing CommandDesc construction helpers
per owner and a persistent index plus module JSON shards for agents/MCP. Native callbacks, token
lifetime, provider attachment, scheduling and permissions stay with their current
owners. Macro parsing never bootstraps the registry or invokes a handler.

The catalog describes commands that can register and their explicit
conditions, not the live installed set. Build inclusion, provider attachment and
execution readiness are distinct. Generated hashes distinguish source metadata
from the executable that is actually connected. Ordinary offline discovery needs
no Runtime connection. See [C9](.plan/C9.md) for grammar, migration and acceptance.
