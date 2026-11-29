# Stable footer GPU telemetry — 2026-11-29

Baseline: RG3.6 committed as 983c923. Preserve the seven unrelated MCP lifecycle
working files; this fix is a separate, currently uncommitted goal.

Operation/acceptance: display measured process GPU utilization and local GPU
memory in the footer, keep neighboring metric positions stable as values change,
and preserve availability rather than inventing zero. Check normal/narrow footer
layout, source-to-stats propagation and visible Vulkan/OpenGL rendering.

Candidates inspected: RenderBackend::GetGpuUsagePercent is an unimplemented
optional stub in both backends; RenderSystem already publishes that optional
through stats/profiler/footer. No VRAM metric exists. MemoryStatsSampler provides
the precedent for OS measurement ownership. EditorProfileBar uses flowing
SameLine calls, so formatted text length changes move every subsequent metric.

Placement: add a focused Platform GPU sampler, consumed through the existing
Graphics telemetry seam and Render's published metrics. The sampler owns its
worker/PDH/DXGI handles, reads OS data at two Hz and publishes immutable values;
frame/UI queries only read its cached snapshot. Use the current-process busiest
engine percentage and DXGI local memory process usage/budget; neither value is a
render-pass duration or a resource allocator estimate. Keep Windows types private.
Editor reuses neutral tables with reserved cell widths and a bounded compact
layout; no new ImGui calls or feature-specific backend branches.

Reference checks: Microsoft PdhAddEnglishCounter/PdhGetFormattedCounterArray,
IDXGIAdapter3::QueryVideoMemoryInfo, and the DirectX team's GPU Task Manager
description. DXGI reports process usage/budget; Windows aggregates process GPU
utilization using its busiest engine. A read-only host probe confirmed English
GPU Engine counters exist on this machine; the sandbox probe was unavailable.
Runtime sampling/visual validation must therefore use the approved host launch.

- https://learn.microsoft.com/en-us/windows/win32/api/pdh/nf-pdh-pdhaddenglishcounterw
- https://learn.microsoft.com/en-us/windows/win32/api/pdh/nf-pdh-pdhgetformattedcounterarrayw
- https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo
- https://devblogs.microsoft.com/directx/gpus-in-the-task-manager/

## Implementation and review

Platform's sampler owns one worker, a PDH query and DXGI adapter references.
Current-process GPU Engine counters are read using English counter names; the
busiest valid engine is bounded to 0–100%. DXGI supplies process-local memory
usage and OS budget (node zero of enumerated non-software adapters). Values
remain optional; unavailable/invalid data is not a fabricated zero. Queries run
on the worker at 500 ms intervals. Sample copies a short mutex-protected value;
no OS queries, GPU waits or resource operations occur in UI/frame getters.
Sampler destruction wakes and joins its worker; native handles stay on that
worker. Both real backends initialize the sampler; fake backends do not start it.

Graphics depends privately on Platform; Render publishes the neutral copied
GpuStats alongside its existing compatibility percentage. Engine/stats expose
usage scope, local usage/budget bytes and sample sequence. Editor displays VRAM
and the profiler identifies process GPU/local memory explicitly. No Windows API
types escape Platform, and no GPU resource owner or retirement rule changed.

The first live capture exposed two adjacent footer defects. GPU time read the
unfinished frame's cleared legacy pass projection; it now aggregates the
completed graph snapshot with SumGraphGpuTimes, so new instances are included.
RightAlignNextItem positioned both sparklines at the window edge; each plot now
has its own reserved table column. Existing neutral tables provide allocation
and clipping without extending the UI backend or adding direct ImGui calls.

Metric value width contracts and viewport width determine cells. Data strings
and history readiness cannot resize them. Wide bars show separate plot cells;
smaller bars omit plots and use at most two readout rows. The footer reserves
44 logical pixels to contain both rows. Native geometry regression covers
1920/1280/640 widths, N/A-to-long-value transitions and non-overlapping plots.

The initial broad placement probe reported the common RenderBackend factory's
two pre-existing concrete-backend includes. The new telemetry delegation is
instead in common/gpu_telemetry.cpp; the final affected-path structural check
passes. Semantic review confirms measurement in Platform, lifetime in Graphics,
publication in Render/Runtime and presentation in Editor. No generic state bag,
filesystem loading, transport compiler or Editor dependency was added below UI.

## Files changed

- Platform: CMakeLists.txt, gpu_stats_sampler.h/.cpp and
  win/windows_gpu_stats_sampler.cpp.
- Graphics: CMakeLists.txt, backend/common/gpu_telemetry.cpp,
  backend/common/render_backend.h and both opengl/vulkan backend .cpp initializers.
- Render/Runtime: render_system.h/.cpp, render/editor/gpu_profiler_view.cpp,
  engine.cpp and stats/performance_stats_command_provider.h/.cpp.
- Editor/profile: editor_metric.h/.cpp, editor_builtin_metrics.h,
  editor_profile_metrics.cpp and editor_profile_bar.cpp.
- Tests: support/fake_render_backend.h; unit/editor/editor_profile_bar_test.cpp,
  unit/render/render_system_test.cpp and
  unit/runtime/performance_stats_command_provider_test.cpp.
- Records: this journal, docs/editor/PLANS.md and docs/status.md. The tracked
  mcp/command/index.json input fingerprint is refreshed for the stats provider
  source change; its 90 command definitions/semantic hash are unchanged.

## Validation — Level 3

```powershell
cmake --build build --config Debug --target KimPeanutEngine EditorProfileBarUnitTest ProfileTest PerformanceStatsCommandProviderTest RenderSystemTest GraphicsContractTest -- /m:1
ctest --test-dir build -C Debug -N -R '^(ProfileMetric|PerformanceStatsCommandProviderTest|RenderSystemLifecycleTest)\.'
ctest --test-dir build -C Debug -R '^(ProfileMetric|PerformanceStatsCommandProviderTest|RenderSystemLifecycleTest)\.' --output-on-failure
ctest --test-dir build -C Debug -N -R '^EditorProfileBarTest\.'
ctest --test-dir build -C Debug -R '^EditorProfileBarTest\.' --output-on-failure
build/engine/test/unit/graphics/Debug/GraphicsContractTest.exe
python tools/command/generate_catalog.py --generate
python tools/command/generate_catalog.py --check --audit
```

Debug builds and final incremental UI/test builds passed. The 33-case data set
initially had one failing new test: its fake OpenGL frame omitted
RecordPresentationTime, which intentionally owns completed-frame publication.
Corrected the fixture, rebuilt it and previewed/reran exactly that one case; it
passed. The other 32 results remain valid. All three final footer cases and 31
GraphicsContract cases passed: 67 unique affected C++ cases total. No full
repository CTest was run. The skill's scope checker passed the two affected
footer implementation files; the unrelated template/version-fetch quality suite
was not run under the repository's targeted-validation/cost policy.

Final placement, catalog audit (zero unresolved sites), native UI scope checks
and diff whitespace checks pass. Builds/tests were not used as performance
measurements; no RelWithDebInfo performance acceptance is claimed.

### Visible runtime evidence

Used MCP launch/status/commands/poll/UI snapshots/window captures/stop throughout;
no raw socket fallback. Rebuilt Debug, normal Vulkan validation enabled, selected
pipeline/raster.renderpipeline and level/r7_raster_fixture.level/startup camera.
Asset operations all completed without failure. Host checks verified the
process's GLFW30 window visible on Default; foreground matched false, so no
foreground-focus claim. Owned processes were stopped afterward.

- Final Vulkan PID 22568: at frame 528, usage 2.31%, local memory 704434176 bytes,
  budget 7528775680, sample sequence 88, viewport 1201×655. Actual mode was hybrid:
  PT false, ray-query shadows true. Wide snapshot showed numeric GPU time
  3.28 ms, GPU use 4%, VRAM 672 MiB; plots occupied distinct cells at x260/x1265.
- Window resize initially returned the old dimensions/applied=false; a subsequent
  UI snapshot established the actual 960×720 client. All eight readouts remained
  visible in two rows within the 44-pixel footer. Two completed spatial snapshots
  retained identical label x/y despite changing FPS, frame time and CPU/GPU
  numbers. Later display: GPU 2.46 ms, GPU use 3%, VRAM 504 MiB.
- OpenGL PID 37816: at frame 3136, usage 13.00%, local memory 461418496 bytes,
  budget 7528775680, sample sequence 243, viewport 1201×655; PT and ray-query
  shadows both false. The final capture showed GPU 1.32 ms, GPU use 8%, VRAM
  440 MiB and separate live sparklines. Differences between these spot samples
  are expected; they are availability/correctness evidence, not matched timings.

Final captures, excluded from commits:

- save/screenshots/validation/footer-vulkan-final-wide-20261129.png
- save/screenshots/validation/footer-vulkan-final-compact-20261129.png
- save/screenshots/validation/footer-opengl-final-20261129.png

Visually inspected final compact Vulkan and wide OpenGL captures; full-window
rendering and the required footer values are visible. No VUID/validation-error
or Error/Fatal text appeared in the checked final stdout/stderr logs. Existing
foreign-model compatibility warnings and narrow unrelated inspector clipping
were not altered by this footer fix.

## Limits and state

OS sampling is Windows-specific; unavailable providers retain N/A. Multi-node
linked GPU behavior, other driver vendors, high-DPI visual acceptance and matched
performance measurements were not exercised. Reported usage is process-wide,
not whole-machine load; local GPU usage/budget is not physical VRAM capacity or
an allocator estimate. The sampler has no per-pass attribution.

RG3.6 commit 983c923 is complete. This later footer fix is prepared as a separate
focused commit at the user's request; the seven unrelated MCP lifecycle files
remain preserved and outside this fix.
