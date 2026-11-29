# Command naming and domain ownership

- Authorized: 2026-11-29.
- Design: [74-command map](../../docs/command/.plan/C9-naming.md).
- Evidence: [journal](../journal/2026-11-29-command-naming-ownership.md).

## Objective and boundary

Apply the 48 canonical renames, migrate the 20 remaining native definitions to
macro metadata, move Render/Level/Window registration to domain-owned adapters,
and update generated catalog, MCP, native consumers and active usage docs.

Use an explicit breaking-name migration, with no hidden aliases. Retain current
argument/result semantics except that the rendered screenshot command excludes
window capture; the existing MCP engine_window view routes to window.screenshot.
Keep the live2d host-output view spelling. Root commands remain help/stats.

## Placement and invariants

Inspected Runtime global registration, root height-fog adapter, Screenshot export
bridge, Window provider, Render settings/capture contracts, Level lifecycle,
Gameplay/Stats bridges and all four legacy providers. Reuse existing domain
controllers, settings submission, async completion and registration tokens.
Render and Level get focused adapters within their modules; Window owns window
capture. Runtime Screenshot only adapts export requests/results. Runtime
composition injects resolvers and host operations, without domain argument parsing.

Render core must not depend on Runtime global context, Screenshot service, Editor
or MCP. Keep command adapters in separate targets and preserve provider teardown
before dependencies, queued-registration identity and GPU readback ownership.
Validate names at generation/registration, not per frame. Domain-owner policy is
checked during offline generation; unrelated dynamic namespaces stay possible.

## Acceptance

- [x] All 74 canonical native definitions appear in audited metadata; no unresolved native sites.
- [x] Domain declarations and registration live together; Runtime attaches them.
- [x] Native and offline naming grammar agree, with explicit global root names.
- [x] MCP and repository consumers use canonical names and screenshot routing.
- [x] Generated catalog freshness, focused Python/native contracts and builds pass.
- [x] Debug Vulkan runtime smoke exercises renamed commands and both capture paths.

Validation scope: catalog/parser and MCP tests; CommandRegistry, Screenshot,
Window, Stats, Gameplay, Editor panel/workspace, Panel and Lua provider consumers;
affected feature/provider targets and engine. Preview the selected CTest set.
Use MCP for runtime checks; preserve Vulkan validation and all unrelated changes.
