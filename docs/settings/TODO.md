# Settings roadmap

**Status: SET2 Runtime/Render integration complete; SET3 implementation is in
place with acceptance follow-up open; SET1 failure-injection acceptance remains
open.**
Architecture: [PLANS.md](PLANS.md). Delivery contract:
[spec](../../.spec/specs/runtime-settings.md). Current evidence:
[planning journal](../../.spec/journal/2026-11-10-runtime-settings.md).

- [ ] **SET1 — headless registry and persistence.** Implement neutral schemas,
  explicit registration/seal, copied snapshots, scope/provenance, section edits,
  provider tokens and bounded requests/results; add layered versioned JSON with
  explicit safe save. Accept when invalid/stale edits, unknown sections, save
  failure, cancellation, late acknowledgements and provider shutdown are covered
  without Editor/Render/window construction. [Design](.plan/SET1.md).
- [x] **SET2 — Rendering startup and live settings.** Add the Render-owned
  adapter; load typed startup values before device creation, acknowledge live
  changes at a safe frame boundary, distinguish requested/active/available, and
  remove Engine's RT/PT forwarding setters and duplicated RuntimeContext flags.
  Preserve existing CLI and settings commands through the common edit path.
  Verified with headless contracts, visible Debug Vulkan/OpenGL startup and
  captures, safe-frame command edits and clean shutdown. [Design](.plan/SET2.md);
  [evidence](../../.spec/journal/2026-11-10-runtime-settings.md).
- [ ] **SET3 — Settings window.** Implemented; acceptance follow-up remains.
  The Settings menu in the main Editor toolbar opens an independent floating
  window. Its searchable category/section list stays on the left, with the
  selected section's details on the right. Implement an Editor model and
  metadata-driven pages with search, save scopes,
  Apply/Revert/Save, conflicts, defaults, unsupported and restart feedback.
  Verified wide layout, search/no-results, Rendering section navigation, and
  restart feedback in visible Debug Vulkan/OpenGL runs; model/provider/store
  contracts pass focused tests. Still verify keyboard-only editing, compact
  layout, live Apply, save/reopen, failure presentation, and requested-versus-
  active reporting when those values differ.
  All UI writes use the same validated path as commands. [Design](.plan/SET3.md);
  [spec](../../.spec/specs/editor-settings-window.md);
  [journal](../../.spec/journal/2026-11-10-editor-settings-window.md).
- [ ] **SET4 — second domain and existing preferences.** Editor background and
  Log colors now provide the first preference section, with a legacy import
  path and explicit User save. Prove extension with one Audio section and
  document remaining preference migrations before switching their writers.
  Accept an extension without adding
  Engine preference fields, domain branches in SettingsRegistry, or UI types in
  runtime providers. Keep nonselected optional modules unloadable/unconstructed.
- [ ] **SET5 — remaining startup configuration.** Move VSync/window policy and
  Scene3D startup-level ownership to their domain adapters after documenting
  initialization and Asset-loading boundaries. Select only genuinely persistent
  host preferences for later pages; keep one-run host configuration typed and
  transient. Accept explicit compatibility/migration tests and relevant host
  smoke. Do not fold a general Engine startup refactor into SET1/SET2.

## Acceptance ledger

- [ ] Central catalog and settings pages require no per-preference Engine API.
- [ ] Schemas/defaults load before consuming systems initialize.
- [ ] Runtime algorithms consume typed owner-local state; UI sees copied facts.
- [ ] Queue acceptance cannot be reported as application success.
- [ ] Invalid/conflicting edits and failed writes preserve previous valid state.
- [ ] Project/user/session scopes and CLI provenance behave as documented.
- [ ] Module removal preserves unknown saved data and invalidates live bindings.
- [ ] Rendering integration preserves both APIs and GPU lifetime/history rules.
