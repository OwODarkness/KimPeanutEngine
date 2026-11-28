# MCP Startup Lifecycle Journal — 2026-11-28

## Investigation

The MCP launch path waited for the agent port and a completed frame as one synchronous operation. Runtime previously opened the command transport only after startup-level loading, render asset preparation, renderer promotion, and host activation. Asset loading therefore delayed the port itself, leaving MCP unable to report which startup phase was taking time.

The startup coordinator already owns lifecycle phases and asset counters. Reuse it as the status source. `Engine` now initializes core command services and starts the existing local transport after module initialization, before startup asset loading. The transport I/O worker handles only read-only bootstrap operations (`identity`, `list`, and `startup_status`); command execution remains queued for `Engine::GameTick`. The status provider copies the startup snapshot into a small response value, so the socket worker does not access engine subsystems or perform game-thread work.

MCP launch now returns after creating the process by default. `wait_engine_ready` separately waits for port availability and the first completed frame, polling `startup_status` and including phase/asset progress on timeout. This preserves the distinction between process startup, command availability, and runtime readiness.

## Ownership and reuse

- Reused Runtime's existing startup coordinator and local command transport.
- Runtime `Engine` owns transport startup and stops the transport during startup rollback.
- The command transport owns socket-thread query dispatch; state-changing commands retain their game-thread queue semantics.
- `EngineBridge` owns engine process handles and readiness polling; the MCP server provides the tool interface.
- No new module dependency or shared mutable startup state was introduced.

## Validation

- `.\tools\kp.ps1 build RuntimeLib` — passed.
- `.\tools\kp.ps1 build KimPeanutEngine` — passed.
- Python `py_compile` for `mcp/engine_bridge.py` and `mcp/server.py` — passed.
- MCP lifecycle smoke check with Debug Vulkan and `level/sponza.level`: quick launch exposed startup progress during asset loading; readiness wait reached ready; restart reached ready; shutdown confirmed no owned process remained.
- `git diff --check` — passed (Git reported expected LF-to-CRLF working-copy warnings).
- `tools/agent/placement.ps1` over Runtime startup and command transport sources — structural checks passed; semantic placement reviewed above.
- No CTest suite was run. Desktop/foreground visibility was not verified because computer-use access to the engine window was denied.

## Remaining limits

Startup query values are a snapshot; they may advance between polls. The socket worker serves only the explicitly read-only bootstrap operations. Runtime readiness still means the first completed frame, not a performance measurement or a visual inspection.

## Post-commit command exercise

Commands were discovered and invoked through the repository MCP server and live Runtime registries in Debug/Vulkan modes: scene3d (31 descriptors), audio-player (31), TTS (24), terrain-viewer (19), Signal Lab (23), Live2D viewer (5), and panel-viewer (6). The panel mode required a temporary valid glyph-product fixture; its fixture was removed after `panel.report`, `panel.set_text`, `panel.set_appearance`, and `window.resize` succeeded. Scene3D actor queries/control, captures, stats, UI snapshots, panel/workspace actions, render settings, resize, workspace save, and `level.reload` returned success. Signal Lab's `signal.step` succeeded after pausing acquisition.

Expected limits and findings:

- `audio.clear` was denied by the transport's destructive-capability policy. Audio play/queue operations returned the expected empty-queue or missing-file errors; scalar audio settings succeeded.
- TTS queue/status commands were invoked. `tts.generate` was not called because it sends text to the configured GPT-SoVITS HTTP endpoint. A test WAV produced by `tts.export` was removed afterward.
- `signal.arm` reported that Single trigger mode is required; no live command changes the trigger mode. The initial `signal.step` attempt was made before pausing and correctly rejected; a paused retry succeeded.
- `terrain.bake` exposed that `TerrainBaker` recorded Asset dependencies relative to the project root, yielding `../asset/...` paths that the content archive rejects. The fix uses the same Asset root for settings resolution and dependency-relative paths. `TerrainBaking` and the final Debug engine relink passed. A successful bake was not rerun because it publishes into the existing 3.1 GB `content/.archive`.
- `panel-viewer` initially failed without its required `--panel-glyph-product`; a temporary product then allowed MCP discovery and command checks.
- Workspace reset persisted default layout state. The previously observed locked viewport dock was restored through MCP, but there was no pre-test backup for other possible custom layout values. One sequence also timed out on workspace queries after opening Settings; a clean reproduction was inconclusive because scene startup did not reach the MCP command phase during the bounded check.

The generated Terrain recipe and TTS WAV from the checks were removed. Validation screenshots remain under `save/screenshots/validation/`. Focused Python checks passed: 9 MCP tests and 6 command catalog generator tests. No CTest suite was run.
