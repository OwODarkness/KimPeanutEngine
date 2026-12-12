# Candle Dungeon and render discovery · 2026-12-12

[Sampling plan](../../docs/render/.plan/many-lights.md) · [Acceptance](../specs/render-many-lights.md) · [MCP contract](../../mcp/README.md#render-profiles)

## Question and boundary

Can an agent choose a renderer before launching, then prove which features
ran on a thousand-light fixture? Require offline choices, explicit rejection
of mismatches and unknown evidence, and a live case with all 1,001 lights
admitted. Preserve existing launch defaults and keep the proposed sampling
changes separate from this baseline.

## Ownership

- Inspected RenderSystem's submitted profile, graph observation, Shader Lab
  selection and command provider. Extended `render.lab.describe` using the
  immutable observation already passed to Shader Lab. The local decoder
  binds executed pass tokens to their metrics. No new readback, GPU object,
  thread, RHI API or per-frame scan. The report is computed on request.
- Inspected the generated command definitions, MCP catalog, server, bridge
  and pipeline workflow. The agent catalog owns launch recipes. The typed
  schema uses its keys. The bridge retains the selected key with the launch
  options. Startup stays nonblocking. Explicit readiness checks and live
  queries compare the native report with the recipe.
- The Render roadmap still described world GI as proposed. The GI module's
  implementation and open quality gates are now distinguished. Aurora GI
  is the feature name, `rtgi` the tool key and `aurora_gi` the pipeline
  document ID. The historical source filenames stay valid. Changes to IDs
  change document revisions. Refresh pinned offline tickets.
- The native index rejected water and transparency shader dependencies.
  Inspected PipelineWorkspace, SourceCapture and Runtime loading. Asset
  validates the declared sibling shader path only for the production
  pipeline workspace and the `shader_program` type. Components, custom
  workspaces and overlays retain their existing source boundaries.
- Authored [geometry](../../tools/validation/many_lights/prepare_dungeon.py)
  and the [rose window](../../tools/validation/many_lights/rose_window.py)
  offline. The normal asset path loads 34 reusable OBJ meshes (15,936
  triangles), 12 materials and 430 mesh instances. No external models.
  Shifted the hall inside the world probe volume and positioned lights above
  the wicks. The scene is static. Moving lights are a future workload.

## Evidence

Working tree on `40d70bad` with concurrent unrelated edits. Debug Vulkan,
Khronos validation loaded, Default desktop, scene3d, `crypt_view` at
(0, 1.68, 11.9), yaw −90°, FOV 59°, 1275 × 724, residency complete.
These are correctness observations. No performance measurements.

- The updated stdio MCP server exposed all eight profiles while disconnected.
  A conflicting ray flag failed before launch. An early Aurora GI frame
  requested mode 3 and ran mode 2 with fallback 3. The guard rejected it.
  After warm-up frame 40 had effective mode 3, fallback 0, 12,288 initialized
  world probes, ray-query shadows on and path tracing off. The same scene
  failed the path-tracing check. No path-traced run was requested.
- All 1,001 lights were admitted. 754 of 3,840 cluster cells overflowed in
  that frame. This is a cell count, not the fraction of shaded pixels. The
  first optimization question is how many foreground pixels enter the full
  list path and what fraction of their cost comes from visibility.
- Verified raster, ray-query shadows and Screen Probe GI on the dungeon.
  Verified transparency, water tank and underwater profiles on their default
  levels. The seven settled runs rejected the path-traced expectation.
  One synchronous capture returned a tool error. Repeated using
  MCP command polling and verified the exported images. Local captures
  `crypt-final-rtgi-8124.png` and `crypt-final-raster-13060.png` are under
  `save/screenshots/validation/`. Aurora GI shows warmer walls and darker
  arch joints. The two profiles also differ in shadow mode. These images
  cannot isolate indirect illumination. Vulkan logged existing vertex
  output interface warnings at location 7. No VUID errors observed.
- Sampling sanity check only. With replacement, 16 uniform draws miss one
  specified light out of 1,000 with probability 0.999^16 ≈ 98.41%. A
  synthetic two-draw enumeration over four proposal slots including
  zero weights recovered 10 + 2 + 6 = 18 in expectation. Neither result
  establishes the cost or quality of the planned shader.

## Checks and corrections

- Built Debug `KimPeanutEngine`, `KimPeanutPipeline`, `RenderSystemTest`,
  `RenderCommandProviderTest`, `RenderPipelineTest` and `PipelineWorkflowTest`
  via `cmake --build build --config Debug --target … -- /m:1`. A stale CPU
  helper initially rejected the existing TAA input port. Rebuilding the
  helper fixed it. Retried after a concurrent MSBuild tracking-file lock.
  While the editor launcher was being edited, a missing source temporarily
  blocked regeneration. Built the workflow target against its existing
  dependencies and confirmed a normal build once the source appeared.
- Previewed focused tests with `ctest --test-dir build -C Debug -N -R …`.
  Shader Lab, render commands, GI graphs, light assignment, deferred lighting
  and pipeline dependency checks passed. The workflow discovery test
  copied prior validation exports, finding 88 roots against an old
  expectation of nine. Its custom workspace now copies a bounded set of
  self-contained pipeline sources. A separate production index test checks
  every registered profile, including ones with sibling shader dependencies.
  All 14 workflow cases passed after the change, bringing the total
  to 63 distinct passing CTest cases across the focused runs.
- `.venv/Scripts/python.exe -B -m unittest discover -s mcp -p "test_*.py"`
  covered 33 tests. The native recipe test timed out during a busy run
  and passed on its own with `-k test_focused_recipes_validate_cpu_scope`.
  Python compilation, Ruff, `python -B tools/validation/many_lights/prepare_dungeon.py --check`,
  mesh winding and references, `tools/agent/placement.ps1` and
  `git diff --check` passed.
- Unverified here are live path tracing, OpenGL profile launches, motion
  quality and optimized timings. The proposed many-light estimator is
  still a design. The running MCP host must reload to pick up catalog edits.
