# Project Status

- **Candle particles (2026-12-12)** — Fixed-tick emitters feed an instanced HDR pass on Vulkan and OpenGL. Shader Lab checks wick placement, motion, replay and depth. A separate 1,000-candle dungeon supports comparisons against static flame meshes. [Evidence and limits](../.spec/journal/2026-12-12-gameplay-particles.md)

- **Animation viewer (2026-12-12)** — Run `--mode animation-viewer` to inspect rigged glTF, GLB and FBX files, play embedded clips, scrub poses and visualize joint weights. Includes a rigged robot with two clips. [Usage, validation and limits](../.spec/journal/2026-12-12-animation-viewer.md)

- **Transparency and underwater lighting (2026-12-12)** — Two opt-in render graphs exercise depth-tested alpha blending and an underwater Cornell box with moving waves, RGB dispersion and approximate caustics. [Run instructions and checks](../.spec/journal/2026-12-12-transparent-water.md)

- **Water tank (2026-12-12)** — Physics now drives a 192 × 192 GPU water simulation in an opt-in render graph. The same impact can be held for comparison on Vulkan and OpenGL. [Run instructions and evidence](../.spec/journal/2026-12-12-water-tank.md)

- **Camera approach and TAA history (2026-12-12)** — Shadow refreshes now preserve object IDs and submitted transforms in the shared uniform slot. Local AA refreshes coverage as surfaces approach. In the stepped 58° conveyor replay, moving band error fell 78% across five poses. Two of the four nearest decks still fell below the contrast target. [Evidence and corrected zoom measurements](../.spec/journal/2026-12-12-fast-conveyor-taa.md#approach-correction)

- **Distance-aware moving TAA (2026-12-12)** — Local filtering cut far-camera band fluctuation by 66%. Near slat contrast rose from 79% to 83% of the settled reference, with 3.8% more fluctuation across the overview. [Quality and GPU cost](../.spec/journal/2026-12-12-fast-conveyor-taa.md#distance-aware-moving-taa)

- **Local geometry coverage for moving TAA (2026-12-12)** — With ray queries active, moving thin geometry uses eight subpixel visibility samples. Tracking alternating faces also stabilizes same-object shading. Compared with the preceding fast TAA, matched error fell 28% and the interior banding measure fell 50%. Near-row softness remains. [Results and limitations](../.spec/journal/2026-12-12-fast-conveyor-taa.md#alternating-faces-at-full-resolution)

- **Fast conveyor TAA (2026-12-12)** — At a 0.24 m lateral camera step, mean per-conveyor error against the settled reference fell 16.5%. Five of 24 conveyors regressed and visible moiré remains. [Fast-motion measurements](../.spec/journal/2026-12-12-fast-conveyor-taa.md).

- **Moving conveyor TAA (2026-12-12)** — Motion-weighted local filtering and subpixel history validation reduced matched moving RMS on all 24 conveyors in the one-pose pilot. [Plan](../.spec/specs/2026-12-12-hybrid-moving-taa.md), [measurements](../.spec/journal/2026-12-12-hybrid-moving-taa.md).

- **Conveyor TAA/RTGI baseline (2026-12-11)** — Three parallel-slat models,
  24 conveyors and the accepted high camera provide a repeatable motion-shimmer
  fixture. Submitted unchanged-scene coverage accumulation improves static
  reconstruction; moving moiré/jagging is retained as a recorded baseline.
  [Fixture/motion evidence](../.spec/journal/2026-12-11-conveyor-baseline.md),
  [static investigation](../.spec/journal/2026-12-11-conveyor-static-taa.md),
  [per-object metrics and reference controls](../.spec/journal/2026-12-11-conveyor-alias-metrics.md).
  Native motion diagnostics and a frame-verified same-pose reference pilot are
  saved; the larger repeated reference sweep was interrupted and is not accepted.

- **Lightweight cluster geometry (2026-12-06; CG4 Animals baseline verified)** —
  GPU valid-cut selection, frustum filtering, bounded indirect bins and complete
  instance rescue work alongside CPU oracles. The 1 px Animals cut selects
  462,750 of 8,267,234 triangles in 3,970 clusters through eight API calls.
  Optimized GPU timed-pass sum falls 53.8%, while CPU recording increases and
  actual frame time remains about 9.5 ms. Matched full/traditional/cluster LOD
  views include PSNR/SSIM. Indexed graph checks remove excessive Debug CPU cost;
  normal cache paths no longer re-audit every cluster's geometry. Native Vulkan
  oracle/fault/budget recovery and focused consumer tests pass. CG5 integration
  and CG6 broader/cross-API acceptance remain open; native scope is Animals.
  The earlier forced Debug Editor presentation-recovery follow-up stays separate.
  -> [overview](render/cluster_geometry/overview.md),
  [roadmap](render/cluster_geometry/TODO.md),
  [CG4 evidence](../.spec/journal/2026-12-06-render-cg4.md),
  [Animals comparison](../.spec/journal/2026-12-06-animals-traditional-lod.md)

- **Real-time GI (2026-12-05; GI0–GI5 opt-in implementations)** — Authored
  emissive G-buffer, shared diffuse-source lighting, confidence composition,
  controls and diagnostics work with PT disabled. Both APIs preserve Sponza
  exactly at zero confidence with jitter fixed. Three optimized 300-frame pairs
  attribute the input-path costs. Conservative RG32F Hi-Z matches across APIs;
  optimized Vulkan static 1080p hierarchy p95 is 0.095232 ms. Opt-in GI2 adds
  bounded half-resolution diffuse screen traces and bilateral reconstruction.
  Cornell off identity passes on both APIs; three 1080p Sponza pairs measure
  graph GPU p95 11.89–12.74 ms versus 4.54–4.95 ms for GI1. This 8-ray tier
  exceeds the proposed GI3 cost budget. GI3 adds submitted irradiance history,
  motion/revision rejection and local Cornell RMS noise reduction of 75.8%.
  Three same-budget pairs add 0.315–0.376 ms in GPU graph p95; total GPU cost
  and 131.837 MiB conservative added logical payload exceed proposed budgets.
  Opt-in GI4 adds directional screen probes, masked fallback and recurrent
  filtered irradiance history. Matched local Cornell RMS improves by 31.5–58.5%,
  with a 5.5–13.8% decrease in mean irradiance. The first guarded optimized
  1080p Sponza pair regresses from 11.801 to 13.744 ms GPU p50; GI4 is not
  promoted as a performance win. Raising quality from 64/8 to 256 probe
  directions/16 fallback rays further reduces local wall/floor RMS by 61.2% /
  43.0%, with about 184.94 MiB conservative added logical texture payload.
  Vulkan Cornell uses finite-area ray-query
  shadows while PT remains off. The [GI4 review](render/realtime_gi/.review/GI4.md)
  corrections preserve history with bounded reuse during rigid motion, bound
  SH known energy with coverage, and skip unused AS preparation. GI5 adds
  independent PT-off Vulkan world probes with directional irradiance/distance
  atlases, unknown-screen transport fill, fixed-camera off-screen bounce,
  camera retention, OpenGL screen fallback and isolated rollback evidence.
  Sponza-259 admits the full light list. Current optimization adds bounded shared
  ray loops and independent half-resolution area visibility reconstruction;
  [checks and remaining acceptance](../.spec/journal/2026-12-05-render-rtgi-optimization.md).
  [1080p validation](../.spec/journal/2026-12-06-render-gi5-validation.md) confirms
  controlled shadow/isolation behavior and a 39% Cornell graph-GPU reduction
  versus original 64-query raster shadows. Matched Cornell GI5 costs 23% less
  graph GPU time than PT4, while PT1 remains cheaper and shading still differs;
  full-quality Sponza cost and area-tier payload still exceed proposed budgets.
  GI4/GI5 acceptance, full motion/response and
  physical thin-wall/reference quality remain open. SDF/multi-bounce are deferred. →
  [overview](render/realtime_gi/overview.md),
  [roadmap](render/realtime_gi/TODO.md),
  [GI0 evidence](../.spec/journal/2026-12-05-render-gi0.md),
  [GI1 evidence](../.spec/journal/2026-12-05-render-gi1.md),
  [GI2 evidence](../.spec/journal/2026-12-05-render-gi2.md),
  [GI3 evidence](../.spec/journal/2026-12-05-render-gi3.md),
  [GI4 evidence](../.spec/journal/2026-12-05-render-gi4.md),
  [GI5 evidence](../.spec/journal/2026-12-05-render-gi5.md)

- **Render graph RG6 (2026-12-04; bounded CPU consumer verified)** — CPU clustered
  local lighting, shared 1,024-light storage ABI and correct overflow/allocation
  fallback work on Vulkan/OpenGL. The added Sponza fixture retains original
  geometry/materials and adds 256 local lights. Both APIs match brute force;
  optimized Vulkan Sponza-259 lighting GPU p50 is 2.264 -> 0.813 ms across three
  paired windows. Moving-workload performance, normal-close and GPU-assignment
  gates remain open. -> [plan](render/render_graph/.plan/RG6.md),
  [evidence](../.spec/journal/2026-12-04-render-graph-rg6.md)

- **Render graph RG5 (2026-12-03; bounded consumer verified)** — Automatic opaque
  G-buffer instancing uses explicit shader ABI, exact state admission, scalar
  reservation/fallback and graph metrics. Vulkan/OpenGL images match scalar
  output; Vulkan Sponza RT runs pass in Debug and RelWithDebInfo. Matched Vulkan
  fixture CPU p50 is 1.307 → 0.540 ms with 512 → 14 draws; small/Sponza fallback
  costs pass. Interactive picking and normal-close checks remain unverified. →
  [plan](render/render_graph/.plan/RG5.md),
  [evidence](../.spec/journal/2026-12-03-render-graph-rg5.md)

- **Render graph RG4 (2026-11-29; scoped native transactions verified)** —
  Isolated renderer generations support bounded GPU trials, activation,
  last-good restoration, rollback and submission-safe retirement. Twenty warm
  OpenGL edits have retained evidence; final Debug Vulkan Sponza checks and
  90 targeted regressions pass. Extent changes invalidate rollback independently
  of epoch bumps. Shader/provider stress, automated recipe capture and final
  matched performance acceptance remain open. →
  [usage](render/render_graph/activation.md),
  [evidence](../.spec/journal/2026-11-29-render-graph-rg4.md)

- **Shader Sandbox (2026-12-12, pilot)** — [Shader Lab commands](render/.plan/SL1.md#command-loop)
  expose individual lighting and GI tests, frozen SSAO comparisons and linear
  GI measurements. [Render profiles](../mcp/README.md#render-profiles) verify
  submitted-frame features including [Aurora GI in Candle Dungeon](../.spec/journal/2026-12-12-render-many-lights.md)
  and [opt-in dense light sampling](../.spec/journal/2026-12-12-many-light-pilot.md)
  with raster or ray-query shadows on Vulkan.
  The [tool console](command/usage.md) follows experiments
  and shows live or held render graph observations alongside the CLI.
  [Validation](../.spec/journal/2026-12-12-render-shader-lab.md)
  and [remaining acceptance](render/TODO.md#shader-sandbox) are tracked separately.

- **Footer GPU telemetry/layout (2026-11-29; scoped correctness verified)** —
  Process GPU utilization and local memory now flow from a cached Platform
  sampler through Graphics/Render to the footer, inspector and stats. GPU time
  reads the completed graph snapshot; reserved cells prevent changing values
  from moving labels or overlapping sparklines. Native geometry tests and visible
  Vulkan/OpenGL checks passed. These follow-up fixes are separate from RG3.6
  commit 983c923. → [evidence](../.spec/journal/2026-11-29-footer-gpu-telemetry.md)

- **Render graph RG3.6 (2026-11-29; CPU workflow verified)** — Offline component
  discovery/consumer indexing, impact metadata, exact-input caching, immutable
  overlays and bounded background graph checks share one CLI/native-command/MCP
  contract. Twenty warm CPU edits passed without rebuilding or restarting the
  helper; live Vulkan inspection confirmed accepted graph continuity. GPU trial,
  activation/restoration now have scoped RG4 evidence; automated recipe capture
  and matched performance acceptance remain open. →
  [usage](render/render_graph/agent_workflow.md),
  [review](render/render_graph/.review/RG3.6.md),
  [evidence](../.spec/journal/2026-11-29-render-graph-rg3.6.md)


- **Render graph RG3.5 (2026-11-29; scoped correctness verified)** — Explicit
  renderer roots and typed feature fragments replace the shared monolith. Asset
  captures immutable source closures; inspection retains leaf/binding provenance.
  98 affected cases have passing evidence, including 1,024 access variants;
  Debug Vulkan/OpenGL and PT failure/recovery passed. An SSAO/TAA source-only
  trial added a measured instance with the executable unchanged. Edits activate
  at startup; RG3.6's agent loop and RG4 live publication remain open. →
  [usage](render/render_graph/declarations.md),
  [review](render/render_graph/.review/RG3.5.md),
  [evidence](../.spec/journal/2026-11-29-render-graph-rg3.5.md)

- **Render graph RG3 (2026-11-29; production migration verified)** — The required
  external asset now composes raster, hybrid, PT, histories and diagnostics;
  the former C++ topology and dispatch switch are removed. All 1,024 condition
  variants retain native access semantics. 136 affected cases have passing
  evidence, with Debug Vulkan/OpenGL rendering and PT failure/recovery. A source-
  only restart added an observed SSAO instance and changed a TAA parameter with
  the engine executable unchanged. Modular authoring and a warm focused test loop
  are now planned in [RG3.5](render/render_graph/.plan/RG3.5.md) and
  [RG3.6](render/render_graph/.plan/RG3.6.md); RG4 live publication remains open. →
  [checkpoint](render/render_graph/.review/RG3.md),
  [evidence](../.spec/journal/2026-11-29-render-graph-rg3.md)

- **Render graph RG2 (2026-11-29; current-consumer core implemented)** — Pass
  declarations automatically drive CPU/GPU/work metrics, outcomes, resource
  provenance, dynamic profiler rows and immutable inspection commands. Bounded
  retention preserves one-frame passes; delayed GPU results keep original frame
  identity. Initial 166 affected tests and final 41 regressions passed, with
  Debug Vulkan/OpenGL rendering and failure/recovery checks. Matched Release
  sampling showed no observed CPU regression; allocation-provider history and
  RG3/RG4 authoring integration remain open. →
  [review](render/render_graph/.review/RG2.md),
  [evidence](../.spec/journal/2026-11-29-render-graph-rg2.md)

- **Command C9 / domain naming (2026-11-29; scoped verification passed)** — All
  74 native definitions use module-owned macros and generated MCP shards; the
  source-shape audit has zero unresolved native sites. Applied 48 canonical
  renames, extracted Render/Level providers, and split rendered/window capture.
  Debug builds, 80 scoped native tests, 20 scoped Python tests and fresh MCP sessions
  against visible Vulkan Sponza and Audio Player passed. Audio's standalone
  startup-phase reporting remains a separate limitation. →
  [plan](command/.plan/C9.md),
  [roadmap](command/TODO.md#c9--macro-declared-commands-and-offline-catalog),
  [migration map](command/.plan/C9-naming.md),
  [evidence](../.spec/journal/2026-11-29-command-naming-ownership.md)

- **Render graph RG1 (2026-11-28; implemented, scoped correctness verified)** —
  Dependencies/storage ordering, stage intent, checked recording, submitted cache
  validity and transient lease cleanup now agree for current consumers. Targeted
  tests, native smoke and visible Vulkan/OpenGL rendering passed. Cornell archive,
  transient-buffer consumer and broader R5/performance gates remain open; further
  completion stages are tracked separately. → [review](render/render_graph/.review/RG1.md),
  [overview](render/render_graph/overview.md),
  [roadmap](render/render_graph/TODO.md#completion-program),
  [evidence](../.spec/journal/2026-11-28-render-graph-rg1.md)

- **Audio module / Editor icons (2026-11-11; scoped task closed)** —
  Player policy and presentation move to `module/audio`; Runtime Audio no
  longer builds a player-editor target. Audio Player and TTS share neutral
  `AudioEditorWidgets`, while `EditorIcons` reads built-in resource paths from
  `resouce/icon/setting.json` and owns CPU loading/borrowed masks, also reused
  by Asset Browser. Full Debug build, nine new contracts and visible Vulkan/
  OpenGL player checks passed. Full CTest passed 1,272/1,283; ordinary-environment
  rerun cleared two Settings access failures, leaving eight Asset and one
  Terrain failure. These limits do not close the wider ED6/P1 gates. →
  [scope](../.spec/specs/audio-module-editor-icons.md),
  [evidence](../.spec/journal/2026-11-11-audio-module-editor-icons.md)

- **Editor reconstruction (2026-11-10; ED6.0 baseline frozen, ED6.1 accepted)** —
  ED6 defines reusable UI/presentation, explicit workspace composition,
  feature-owned editor targets and removal of Runtime's concrete Editor
  dependency. ED6.1 shares content lifecycle across tab/floating hosts and
  separates optional layout participation from generic components. The baseline
  dependency/owner inventories, Debug Editor tests and a RelWithDebInfo UI timing
  sample are recorded. ED6.2 implementation has started with neutral UI targets,
  a recording backend and a Settings-fields pilot; its G1–G8 gates remain open.
  Typed standard controls now use stable string IDs and per-control validation.
  The feature-view migration has moved Log, TTS and Signal Lab to neutral UI;
  Signal Lab now uses neutral controls, windows, tables and shared Plot while
  retaining its theme and signal colors locally. Terrain's workspace uses
  neutral windows, controls, heightmap Canvas and target presentation. Live2D's
  viewer, tabs, profiler, log and target presentation also use neutral Editor UI.
  The new `EditorUiHostLib` now owns production ImGui presentation lifecycle;
  Audio, TTS, Signal Lab, Terrain, Live2D and the UI smoke use it without
  including SceneEditor `EditorUI`. Their feature libraries have no ImGui
  backend symbols. Audio now uses the independent `EditorWorkspaceLib` for
  region layout, tabs, floating panels and reopen actions; it no longer links
  `EditorUILib`. Splitter drag, persisted workspace state, floating-window
  occlusion, visible Canvas input and SceneEditor migration remain open, along
  with remaining tool ownership and visual acceptance. Console and Asset now
  draw through neutral UI views; Asset catalog capture runs outside UI frame
  drawing. Gameplay Outliner and Inspector now also use views in `GameplayEditor`;
  the Inspector host retains numeric drag capture. SceneEditor workspace and
  gizmo, startup and visual acceptance remain open; the main menu now draws
  through neutral `UiContext` menu roles. The viewport
  image, picking and gizmo overlay now use neutral Canvas; the backend owns
  native input and draw conversion, while SceneEditor supplies gizmo geometry
  from same-frame Canvas input. SceneEditor now composes its preset through
  `EditorWorkspaceLib`; the host owns dock/floating containers, focus, deferred
  close and effective visibility. Generic workspace dock/panel locks persist
  and appear in semantic snapshots. The shared profile footer now draws through neutral UI and
  generic Plot. Startup Profiler and Loading presentation now live in
  `EditorStartupLib`; both use neutral UI/Canvas, and Editor composition shares
  one startup snapshot per frame. Startup Profiler now draws inside a neutral
  Editor UI window container.
  Camera Settings, Viewport interaction and Transform Gizmo policy now live in
  `SceneEditorLib`; legacy Editor components only host them. Viewport input and
  drawing use neutral Canvas. Visible Vulkan/OpenGL interaction, startup
  acceptance and menu/workspace interaction checks remain open. SceneEditor
  now registers RenderEditor's Debug Viewer and Performance Profiler, injecting
  frame/UI timing and opaque image registration; Debug Viewer demand follows
  effective panel visibility. The unused extension registry that exposed the
  ImGui renderer has been removed; no in-tree registration callers existed.
  Audio Player now pilots agent-readable `editor.ui.session.list` and `editor.ui.session.snapshot` over
  immutable submitted-frame observations, workspace layout and declared themes;
  the semantic interface pins one completed frame across tree/detail/style
  queries, and backend geometry includes active clip intersections and visible
  state. Higher-window occlusion and resolved-style coverage remain partial.
  ED6.6 now removes Runtime's concrete Editor ownership and target dependency:
  Engine still schedules presentation through `IApplicationHost`, while the
  SceneEditor composition owns an Editor adapter. ED6.5 acceptance and ED6.7
  remain open. →
  [design](editor/.plan/ED6.md),
  [architecture review](editor/.review/ED6.md),
  [baseline](editor/.review/ED6.0.md),
  [ED6.2 execution record](../.spec/journal/2026-11-10-editor-ui-ed6-2.md),
  [UI snapshot implementation record](../.spec/journal/editor-ui-session-snapshot.md),
  [roadmap](editor/TODO.md#ed6--reusable-ui-and-editor-reconstruction)

- **Central settings (2026-11-10; SET2 complete, SET3 implementation present, SET1/SET3 acceptance follow-up open)** — RuntimeSettings
  has Reflection-backed schemas, project/user/session layer resolution and
  provenance, a versioned JSON store, and a per-section provider/edit lifecycle.
  Runtime resolves Render startup policy before device creation. Render owns
  typed path-tracing, SSAO, TAA and fog adapters; existing preference commands
  use the common edit path and report completion after safe-frame application.
  Debug Vulkan and OpenGL Sponza startup/captures pass. SET3 adds a searchable
  Editor Settings window over copied Runtime snapshots; visible backend checks
  cover window open, Render navigation, search/no-results, and startup restart
  messaging. Compact/keyboard interaction, live apply, save/reopen, visible
  failure states, and requested-versus-active reporting remain to verify.
  Host-owned launch configuration stays separate. →
  [architecture](settings/PLANS.md), [roadmap](settings/TODO.md),
  [SET3 spec](../.spec/specs/editor-settings-window.md),
  [SET3 journal](../.spec/journal/2026-11-10-editor-settings-window.md),
  [settings spec](../.spec/specs/runtime-settings.md)

- **Core Scene3D host ownership (2026-11-08)** — The built-in `Scene3DHost`
  lives in `engine/runtime/application`; Runtime's global registry installs
  it as core, while optional modes register from their modules. Debug editor
  build passes.
  → [host architecture](engine/PLANS.md), [roadmap](engine/TODO.md)

- **Signal processing lab (2026-11-08; SG1–SG3 accepted)** — Added the
  always-available headless Runtime `Signal` target, validated channel-major
  `SampleBlock` storage and borrowed read-only `SampleBlockView`, constant,
  impulse, sine, cosine, square and seeded uniform noise generation, composite
  periodic sources with harmonic distortion and reproducible additive noise,
  scalar statistics, and a Signal Lab multi-signal workspace with colored overlays and
  selected-signal measurements. The `signal-lab` shell stays behind
  `KPENGINE_ENABLE_SIGNAL` (OFF by default). Application hosts register by
  string ID in a global registry with declared presentation layout; Runtime
  provides the built-in `scene3d` host and optional modes register from modules.
  SG2 now adds a bounded simulated acquisition ring, triggered immutable
  captures, sample-clocked Auto/Normal/Single modes, adjustable timebase and
  holdoff, measured frequency with timing uncertainty, commands and scope UI.
  Headless checks cover capture values, edge modes, ring wrap and 30/60/144 Hz
  scheduling. SG2 passes 28/28 signal tests and visible Vulkan/OpenGL checks;
  `signal-sg2-final-opengl.png` records the OpenGL UI. A 1000×650 resize keeps
  generator controls, signal list, waveform, readouts and bottom log visible.
  DPI transition testing remains open. SG3 has bounded scalar DFT and radix-2
  FFT/IFFT references; seeded 8–256 point outputs match within declared error
  bounds. Periodic Hann/rectangular windows, coherent peak amplitude, one-sided
  PSD, DC/Nyquist scaling, Parseval, 7 kHz→1 kHz aliasing, and reduced off-bin
  Hann sidelobes are verified. Signal Lab now renders the selected signal's
  spectrum with an amplitude/PSD scale, window and FFT-size controls, and
  frequency-bin inspection. Naive unbandlimited sawtooth/triangle generation,
  expected harmonics and above-Nyquist aliases are verified; the lab provides
  selectable pair mixing and an XY/Lissajous phase view. SG3 is accepted.
  Filtering and compute dispatch remain future stages. →
  [architecture](signal/PLANS.md), [roadmap](signal/TODO.md),
  [SG1](signal/.plan/SG1.md), [SG2](signal/.plan/SG2.md),
  [SG2 journal](../.spec/journal/2026-11-08-signal-sg2.md),
  [SG3 DFT journal](../.spec/journal/2026-11-08-signal-sg3-dft.md),
  [SG3 FFT journal](../.spec/journal/2026-11-08-signal-sg3-fft.md),
  [SG3 spectrum journal](../.spec/journal/2026-11-08-signal-sg3-spectrum.md)

- **R7.5 combined raster checkpoint (2026-11-06)** — Fog now loads and
  blends into SceneHdr, removing a second HDR allocation. Vulkan combined
  storage is 30.94 MiB at 1094×631 and worst GPU p95 is 3.45 ms across
  shadow maps and hybrid ray queries. Vulkan/OpenGL image and terrain
  checks pass. R7.1 focused SSAO acceptance remains open. →
  [R7.5 review](render/.review/R7.5.md)

- **R7.4 exponential height fog (2026-11-06; accepted)** — A graph pass
  integrates opaque raster fog before TAA and tone mapping. Vulkan/OpenGL
  Sponza, indoor and terrain preview checks pass, including zero-density pixel
  identity, analytic sky transmittance and TAA recovery. Render/Graphics tests
  pass 260/260. Vulkan fog p95 is 0.024 ms; combined GPU p95 is 3.36–3.38 ms.
  The original combined allocation was 36.29 MiB at 1094×631.
  R7.1 focused SSAO acceptance remains separate. → [R7.4 review](render/.review/R7.4.md)

- **Sponza authored materials restored (2026-10-08)** — Canonical
  `sponza.level` now loads this checkout's reimported native products from the
  active content archive. Material path validation permits same-archive native
  textures. Debug Vulkan albedo, SSAO raster, and path-traced captures show the
  authored colors with settled residency; nine material tests pass. Rendering
  validation now requires the textured canonical scene alongside neutral
  fixtures. The broader suite retains 13 failures after an external retry;
  OpenGL and portable scene packaging remain unverified. →
  [repair evidence](../.spec/journal/2026-10-08-sponza-albedo-restoration.md)

- **R7 raster image quality (2026-10-22; R7.3 complete; SSAO/fog/core acceptance open)** —
  R7.0 is closed at the user's direction and R7.2 motion/history contracts are
  complete. R7.1 SSAO is implemented; its material-overlap and focused artifact
  acceptance remain open. R7.3 native raster TAA now passes camera-matched
  Vulkan/OpenGL quality gates against a 2× reference: shimmer error falls
  35.42% / 35.32%, with lower static and edge-gradient error. Full-window
  captures are upright on both APIs. Cut/resize/minimize/restore/reload,
  rigid-object disocclusion inspection, failed submissions, shader publication,
  allocation rollback, and PT exclusion/history preservation are checked.
  Three uncontended RelWithDebInfo Vulkan windows measure TAA p95 at
  0.099–0.102 ms and total GPU p95 at 3.215–3.340 ms. Measured active Vulkan
  allocation ranges are 30.94 MiB at 1094×631, under the 32 MiB cap; the old
  43.5 MiB estimate is superseded. Render/Graphics tests pass 251/251 and
  GraphicsSmoke passes six frames per API with clean Vulkan validation.
  Broad validation at that checkpoint retains nine unrelated Asset/Terrain
  failures. R7.5 combined acceptance remains; R5/R6 gates are independent.
  Reflection probes, SSR, and volumetric fog remain separate follow-ups. →
  [stage plan](render/.plan/R7.md), [roadmap](render/TODO.md),
  [R7.3 review](render/.review/R7.3.md),
  [spec](../.spec/specs/render-r7-raster-image-quality.md),
  [acceptance evidence](../.spec/journal/2026-10-03-render-r7-raster-image-quality.md#r73-acceptance--2026-10-22)

- **Standalone TTS editor (2026-10-03; TE1/TE2 implemented, runtime checked)** —
  `--mode tts` now has a separate TTS editor target, session dialog, voice
  presets, asynchronous generation, cancellation, and stream/buffer preview
  controls. Local server address, port, reference audio and reference text load
  from an auto-created, Git-ignored `config/tts/settings.json`. TE2 adds bounded
  immutable WAV capture, canonical PCM16 artifacts, restart-persistent dialogs,
  WAV import/export, duplicate/delete, and restored buffer preview. Focused
  Debug Audio/TTS/mode tests pass 81/81. The Debug Vulkan TTS mode loaded the
  local voice settings, completed a live Japanese stream, handled the missing-
  server failure, and shut down cleanly. Preview now shows the supplied Kurisu
  portrait and an artifact-derived waveform with playback progress and buffered
  seeking. The dialog list is compact, searchable, virtualized, shows WAV
  duration, and uses the Audio Player playlist's orange selected-row style.
  Wide and compact captures are saved; keyboard focus review remains.
  Synthesis pitch/emotion remain TE3. →
  [architecture](tts/editor/PLANS.md), [TE1](tts/editor/.plan/TE1.md),
  [TE2](tts/editor/.plan/TE2.md), [roadmap](tts/editor/TODO.md),
  [TE1 journal](../.spec/journal/tts-editor-te1.md),
  [TE2 journal](../.spec/journal/tts-editor-te2.md)

- **Audio Player P1 presentation (2026-10-02; partial)** — Player panels share
  the audio palette while Editor chrome retains its theme. Queue and Output Log
  share the bottom-center tab dock. The original transport strip lived in
  `EditorUILib` (now `AudioEditorWidgets`, see the 2026-11-11 entry), with stable
  IDs, explicit playback states, optional duration,
  disabled seeking for unknown-duration streams, and separate voice-stop/job-
  cancel intents. RelWithDebInfo engine and TTS builds passed; a visible Vulkan
  real-track capture confirms the composed music preview. A compact TTS
  consumer and its played-cursor snapshot remain future work. The queue has
  cyan names, white metadata, and an orange outlined selection, verified with
  six tracks at wide and compact Vulkan widths in RelWithDebInfo. →
  [playlist evidence](../.spec/journal/2026-10-02-audio-playlist-presentation.md),
  [accepted Playlists navigation](../.spec/journal/2026-10-02-audio-playlists-navigation.md),
  [music/play row icons](../.spec/journal/2026-10-02-audio-playlist-icons.md),
  [Library presentation and validation limits](../.spec/journal/2026-10-02-audio-library-presentation.md),
  [checkpoint](../.spec/journal/2026-10-02-audio-player-panel-theme.md),
  [P1 review](audio/.review/P1.md), [P1 roadmap](audio/TODO.md)

- **Audio player bloom corrections (2026-10-02)** — The played progress bar is
  fully orange and blooms across its played portion. Waveform time ticks and
  labels fade near the visible timeline edges. Reused Vulkan/OpenGL
  targets apply each lease's clear policy, and OpenGL attachment clears reset
  stale state.
  Real-music capture sequences show stable backgrounds on both APIs; broader
  GraphicsSmoke still fails Vulkan descriptor binding 5. →
  [evidence](../.spec/journal/2026-10-02-audio-progress-bar-color.md)

- **Editor UI bloom (2026-10-02; implementation in progress)** — The working
  tree contains a common Editor RHI adapter, copied explicit emission markers,
  bounded half-resolution filters, ordered halo composition, loading/status,
  selected-row, and Log text emitters, a global toggle, and frame-boundary shader
  publication.
  Debug builds and initial Vulkan/OpenGL captures completed; OpenGL's duplicate
  viewport V inversion is fixed. OpenGL UI color still differs from Vulkan, and
  selected-row visual, retirement, and matched RelWithDebInfo acceptance remain
  open. → [design](editor/.plan/ED5.md),
  [roadmap](editor/TODO.md)

- **3DGS module (2026-09-30; design only)** — Planned GraphDeco PLY import,
  backend-neutral CPU-sorted raster rendering and HDR mesh/splat composition,
  with optional CUDA/CUB or graphics-compute acceleration after profiling.
  The local GraphDeco checkout and gkNextEngine source were studied; no 3DGS
  implementation or runtime validation has begun. → [architecture](3dgs/PLANS.md),
  [roadmap](3dgs/TODO.md), [GS1](3dgs/.plan/GS1.md),
  [references](3dgs/references.md)

- **Terrain PCG (2026-09-30; TP1-TP3 first bake slice, TP4 erosion prototypes started)** — Added
  optional headless TerrainCore/TerrainGeneration targets, deterministic
  heightfield recipes and operators, derived fields, and a shared-renderer
  `terrain-viewer` with a seeded 256x256 default, seeded controls, field diagnostics, cancellation,
  per-node controls and performance profiling. Preview catalog replacement
  uses the existing Gameplay Actor/MeshComponent and RenderSystem path. Native
  model/material products and recipe provenance load through fresh normal
  Scene3D startup on Vulkan and OpenGL. Vulkan's sectionless mesh index count
  and OpenGL's equivalent mesh count both draw the terrain. The viewport uses a
  black background; capture requests remain valid after catalog replacement.
  Debug build, 15 Terrain contracts, 7 screenshot-service tests, resize,
  world-normal/material captures, invalid-generation retention, archive-commit
  recovery, and repeated replacement checks pass. TP4 now adds a normalized
  height remap, conservative talus relaxation and iteratively rerouted implicit
  stream-power incision as PCG postprocess nodes. TP4 now also has the first
  typed CPU virtual-pipe hydrology operator with water/sediment channels and
  budget diagnostics. A matched 256² Debug comparison changed terrain under
  both methods and closed hydraulic water/solid ledgers below 1.3e-10 relative;
  timestep convergence, broader fixtures and viewer method selection remain
  open. The 2026 stochastic transport model remains a research candidate, not
  an adopted implementation.
  Catalog-promotion fault injection and high-count lifecycle stress remain
  open; biomes/scatter, chunking and GPU acceleration remain future work. →
  [plans](terrain/PLANS.md),
  [roadmap](terrain/TODO.md), [source study](terrain/references.md),
  [spec](../.spec/specs/terrain-pcg-authoring.md),
  [TP1 journal](../.spec/journal/2026-09-29-terrain-pcg-TP1.md),
  [TP2 journal](../.spec/journal/2026-09-29-terrain-pcg-TP2.md),
  [TP3 journal](../.spec/journal/2026-09-30-terrain-pcg-TP3.md),
  [TP4 journal](../.spec/journal/2026-09-30-terrain-pcg-TP4.md),
  [hydrology comparison](../.spec/journal/2026-09-30-terrain-pcg-TP4-hydrology.md)

- **R6 interactive path tracing (2026-09-29; active)** — Three matched static
  RelWithDebInfo Vulkan Sponza windows establish 4-SPP/8-bounce total GPU
  median p50 at 48.00 ms. Earlier 1-SPP guided preview reduces the three-window
  total GPU median p50 to 16.80 ms, but p95 remains 21.26 ms and the image is
  visibly grainy. Independent preview sampling is implemented. An opt-in
  unbiased one-light-per-hit preview measured 13.76/15.25 ms total GPU p50/p95
  across three static windows with all three lights and eight bounces, 16.8% /
  16.9% below three matched all-light 1-SPP control windows. Its capture is
  noisier than the all-light output, so this remains an opt-in experiment rather
  than a quality or motion acceptance result.
  Fresh Nsight attribution, deterministic motion replay, guides, reprojection,
  and R6.2–R6.7 remain. Threshold-based adaptive SPP is now the default policy
  (fixed SPP remains selectable) and uses
  1 SPP while moving and, after eight stable frames, 4 SPP below 100 accumulated
  samples, 2 SPP from 100, and 1 SPP from 200. The tier thresholds and rates
  are settings. Variable-SPP dispatches preserve weighted history when a tier
  changes. A fresh visible Runtime reached 551 samples in the 1-SPP maintenance
  phase with reported thresholds 100/200; its adaptive profile measured
  16.62/17.84 ms total GPU p50/p95. The p95 remains above 16.67 ms, so this is
  not a 60-FPS acceptance result. During camera movement the adaptive policy
  selects configurable reconstruction, defaulting to a 9x9 normal/depth-guided
  spatial preview with HDR compression, local noise estimation and firefly
  suppression; after settling, it returns to raw progressive accumulation.
  Continuous-motion Debug Vulkan Sponza captures confirm moving state, 1 SPP,
  and active reconstruction mode 1, with visibly reduced speckling versus raw.
  Coarse mottling remains; temporal reprojection and temporal stability are
  unverified. A fresh rebuilt RelWithDebInfo Sponza run verified the stronger
  moving filter at 1 SPP and remains open. The earlier device loss did not
  reproduce in this run; its root cause and the new filter's performance remain
  open. Moving preview favors smoothing over texture detail as requested.
  The earlier mixed profile was 32.80/51.56 ms.
  The default Runtime policy is adaptive; fixed SPP remains selectable. The
  reconstruction mapping is now aligned: mode 1 selects guided preview, mode 2
  selects variance denoise. The
  adaptive RNG mode now stays constant across SPP tiers and advances by each
  dispatch's sample count, so crossing 200 preserves history and avoids seed
  reuse. Switching reconstruction preserves radiance history. Debug startup
  diagnostics reproduced resets at exactly 72 samples due to materials changing
  during texture residency; resident stationary accumulation passed 1,361 samples.
  Debug render-system and pass-scheduling tests passed 48/48 and 95/95.
  → [plan](render/.plan/R6.md),
  [implementation spec](../.spec/specs/render-r6-interactive-path-tracing.md),
  [journal](../.spec/journal/2026-09-29-r6-implementation.md)

- **R5.4 (2026-09-29; implementation and lifecycle acceptance complete)** — Moved
  Render uniform schemas out of common Graphics while preserving their member
  layout, replaced Graphics' Render-specific 13-pass constant with unique
  caller-supplied timing IDs and backend-local query slots, and audited Vulkan
  RT retirement. AS, binding sets, and address tables already retire by
  completed submission serial; pipeline/SBT cleanup is behind renderer
  `WaitIdle`. Decision: no private-owner split or new retirement path from the
  source audit. Combined-backend and OpenGL-only Debug builds pass; 224
  graphics/render tests pass. Vulkan rejection recovery, reload, and orderly
  close report zero RT objects at teardown. The injected-failure frame exposed
  an editor-composite sampled-image layout VUID, tracked for follow-up. →
  [plan](render/.plan/R5.4.md), [journal](../.spec/journal/2026-09-29-render-r5-4.md),
  [R5 map](render/.plan/R5.md)

- **R5.3 pass-family ownership (2026-09-28; source implementation complete, acceptance open)** — R5.3.1 moves
  frame-local draw recording/cache state, shared fullscreen mesh/sampler,
  environment bindings, path-tracing GPU schemas, shader hashing, and
  shadow fitting/cache-stamp utilities and pass-specific constants into
  explicit owners/contracts. R5.3.2 now puts all shadow scheduling/recording,
  cache state, pipeline, samplers, and cleanup in `ShadowPass`; graph order
  stays in the facade. R5.3.3 source ownership now places environment-binding
  state and the frame-light binding under `DeferredLightingPass`; its behavior
  has not been tested. `RayTracingScene` source ownership has also
  been extracted and builds, while its focused/runtime acceptance is open.
  `ToneMapPass`/`CaptureViewPass` own their recording code, tone-map policy now
  belongs to `ToneMapPass`, and `PathTracingPass` owns PT pipeline/history/cache/
  dispatch state; the affected Debug target builds, but these new owner paths
  were not tested or run.
  Earlier visible Vulkan Sponza stats show all three shadow passes and a
  point-shadow cache hit, including after a viewport resize. `GraphicsSmoke`
  still fails at a GBuffer descriptor validation check. R5.3.1–R5.3.7 source
  ownership and the facade audit are complete; owner lifecycle/correctness,
  cross-backend/runtime acceptance, diagnosis of the existing `GraphicsSmoke`
  validation failure, and the R5.2 prerequisite remain open. →
  [plan](render/.plan/R5.3.md),
  [journal](../.spec/journal/2026-09-28-r5-3-pass-family-ownership.md),
  [review](render/.review/R5.3.md)

- **R5.2 implementation (2026-09-28; in progress)** — typed physical groups,
  common Graphics AS preparation, executor-owned transitions, attachment and
  profiling brackets, transient leases, external-terminal failure outcomes,
  access-checked pass context, immutable prepared-build snapshots, and typed
  finalization are implemented. Cornell Debug Vulkan PT and screenshot export
  pass; retained AS build/retirement evidence, forced rebuild, cross-configuration
  parity, and the full acceptance matrix remain. →
  [R5.2](render/.plan/R5.2.md), [R5.0 exit review](../.spec/journal/2026-09-28-r5-0-exit-review.md),
  [R5.3](render/.plan/R5.3.md), [R5.2 risk review](render/.review/R5.2.md)

- **Cornell PT area light (2026-09-28)** — Ceiling now uses a scene-authored
  1.3 × 1.05 rectangular emitter at intensity 10. General finite-area sampling
  restores soft shadows; equal-power small-emitter control confirms the
  penumbra depends on source size. Debug Vulkan Beauty verified with trace-ray
  and inline-query visibility. Full Debug build and all 999 tests pass.
  Raster still uses a center-point approximation. →
  [journal](../.spec/journal/2026-09-28-cornell-area-light.md)

- **Cornell Beauty recovery (2026-09-28)** — Historical level/camera/material
  settings remained intact; PT packing incorrectly replaced scalar colors with
  white when a fallback texture existed. Removed that redundant override and
  captured restored red/green/neutral Beauty. Per user instruction, Cornell's
  point-light intensity was set to 10 before its area-light conversion; a fresh Debug Vulkan Beauty
  capture verify the updated fixture. All 165 render tests pass. →
  [journal](../.spec/journal/2026-09-28-cornell-beauty-recovery.md)

- **Sponza PT wall surface parity (2026-09-28)** — PT treated blended dirt
  decals as opaque walls, while raster skipped them. Render now excludes
  blended sections and retains original section-to-material mapping, with BLAS
  sharing keyed by the retained subset. Fully resident Debug Vulkan captures
  reduce a clear stone patch's linear RGB error from 0.128 to 0.006; perfect
  whole-image parity and transparent transport remain open. →
  [journal](../.spec/journal/2026-09-28-sponza-pt-surface-parity.md)

- **Sponza environment-light recovery (2026-09-28; Vulkan runtime verified)** —
  Raised the fixture's authored IBL intensity from zero to `0.35`. Raster
  deferred lighting can now use its existing split-sum environment IBL, and
  path tracing can receive the environment on ray misses. Also removed the
  deferred-lighting rule that suppressed IBL whenever ray-query shadows were
  selected. Debug Vulkan captures verify environment contribution with all RT
  disabled and with PT off / ray-query shadows active. A PT capture is backed
  by Runtime stats showing PT active and environment enabled at `0.35`. The
  2026-09-27 R5.0 captures still describe the previous zero-intensity fixture. →
  [journal](../.spec/journal/2026-09-28-sponza-environment-light.md)

- **R5.1 settings, demand and failure (complete 2026-09-28)** — Added a
  frame-boundary snapshot for validated path-tracing settings, kept legacy probe
  commands as adapters, exposed requested/effective policy in profiler stats,
  scoped Editor Debug Viewer demand, and propagated required graph failures to
  dependent outputs. Debug engine build and focused contracts pass.
  Runtime verifies Vulkan Sponza Beauty/Primary-Albedo, settings transitions,
  explicit diagnostics, and simultaneous Base Color readback with a live World
  Normal Viewer preview. Distinct capture and Viewer targets now feed separate
  graph passes. R5.0 PT graph outcomes and exit review remain open. →
  [stage plan](render/.plan/R5.1.md), [R5 map](render/.plan/R5.md),
  [execution spec](../.spec/specs/render-r5-render-configuration-graph-ownership.md),
  [journal](../.spec/journal/2026-09-27-r5-1-settings-demand-failure.md)

- **R5.0 baseline freeze (2026-09-27; raster baseline established, exit review open)** — Reconciled the R4.8
  label without relabeling R4.7, inventoried Render/Graphics owners and reuse
  keys, and froze existing Vulkan Sponza PT/cache evidence plus comparison
  budgets. Fresh Vulkan/OpenGL Cornell RT-off captures now provide a usable
  raster reference; the dark Sponza fallback is explained by zero authored IBL
  and no raster indirect bounce. Indexed current PT graph outcomes and the R5.0
  exit review remain open. → [plan](render/.plan/R5.0.md), [R5 map](render/.plan/R5.md),
  [execution spec](../.spec/specs/render-r5-render-configuration-graph-ownership.md),
  [source recheck](render/.review/R5.md#baseline-refresh--2026-09-27),
  [journal](../.spec/journal/2026-09-27-r5-0-baseline-freeze.md)

- **R4.7.8 measured GPU direction (2026-09-27; diagnosis/design only)** —
  Controlled RelWithDebInfo Sponza experiments identify default World Normal
  viewing as an extra ~4.43 ms GBuffer workload. Scene Color-only viewing plus
  existing query visibility measured 26.25 ms total GPU p50 versus the initial
  32.65 ms diagnostic-active baseline; four SPP/eight bounces remain active.
  One-SPP preview without raster diagnostics measured 9.47 ms p50/10.15 ms p95,
  with an explicit sample/filter tradeoff. Compact payload, Beauty specialization
  and primary re-tracing did not produce an acceptable gain. All temporary source
  changes were restored, RelWithDebInfo rebuilt, and the investigation engine
  closed. No optimization default was implemented. →
  [review](render/.review/R4.7.8.md#controlled-gpu-investigation--2026-09-27),
  [chosen strategy](render/.plan/R4.7-gpu.md#measured-direction-after-the-gpu-trace),
  [journal](../.spec/journal/2026-09-27-r478-controlled-gpu-strategy.md)

- **R4.7.11–R4.7.13 GPU path-tracing experiments (2026-09-27)** — Added an
  opt-in inline ray-query visibility mode (three Sponza windows: PT p50 −5.38%,
  total GPU p50 −4.54%), an opt-in ray-cone texture LOD experiment (PT p50
  regressed 1.47% after the final cone-propagation fix, so it is not a default),
  an opt-in guided one-SPP preview (total GPU p50 11.09 ms versus 27.09 ms for
  4-SPP Beauty; this changes sample work), and a separate four-SPP
  `beauty_denoise` mode using centered luminance variance with a normal/depth-
  guided 5x5 à-trous filter. RelWithDebInfo Sponza captured raw Beauty at
  5,228 samples and denoised Beauty at 6,148 samples in the same fixture and
  configuration; visual comparison shows reduced grain, though counts are not
  exactly matched. Debug and RelWithDebInfo builds plus direct GLSL compilation
  passed. Cornell/another
  scene, motion/edit, disocclusion, equal-count image-error, and query-disabled
  RT portability checks remain open. → [R4.7.11](render/.review/R4.7.11.md),
  [R4.7.12](render/.review/R4.7.12.md),
  [R4.7.13](render/.review/R4.7.13.md),
  [journal](../.spec/journal/2026-09-27-render-r4-7-stages11-13.md),
  [GPU strategy](render/.plan/R4.7-gpu.md)

- **R4.7.9 / R4.7.10 independent review (2026-09-27; initial review state)** — Rechecked shader/AS
  source, six Sponza timing windows, captures and failed-startup logs. R4.7.9
  supports a provisional 3.04% PT gain but lacks required correctness and exact
  quality/provenance evidence. At that review point, R4.7.10 had consistent
  sizing/build flags but no candidate runtime result. Its later matched result
  is recorded below. Graphics queue-submit errors now preserve and log
  `VkResult` in the working tree, and RelWithDebInfo rebuild passes; the earlier
  driver failure remains unexplained. Neither stage is complete. →
  [R4.7.9](render/.review/R4.7.9.md), [R4.7.10](render/.review/R4.7.10.md)

- **R4.7.10 static-BLAS traversal policy candidate (2026-09-27)** — Added
  Vulkan `PREFER_FAST_TRACE` only to non-updatable bottom-level AS builds, then
  measured three RelWithDebInfo Sponza windows per variant. The candidate
  regressed PT GPU p50 by 5.2% and total GPU p50 by 5.0%; the flag was removed
  and the no-preference build passes. Candidate AS memory, in-window clock data,
  image equivalence, Debug validation and scene-lifetime checks remain open, so
  R4.7.10 is not complete and no preference is retained. →
  [review](render/.review/R4.7.10.md),
  [journal](../.spec/journal/2026-09-27-r410-blas-policy.md),
  [GPU strategy](render/.plan/R4.7-gpu.md)

- **R4.7.9 closest-hit position candidate (2026-09-27)** — Vulkan shader and
  Sponza runtime checks pass. Three matched RelWithDebInfo windows show PT GPU
  p50 down 3.04% and total GPU p50 down 2.44%; near-matched captures show no
  visible regression. Cornell startup failed before PT activation, and
  large-coordinate/grazing/mirrored/nonuniform/thin-surface offset cases remain
  open, so the stage is not complete. →
  [review](render/.review/R4.7.9.md),
  [GPU strategy](render/.plan/R4.7-gpu.md)

- **R4.7.8 profiler groundwork (2026-09-27)** — Added an Advanced GPU section
  with query freshness, GPU timing percentiles, optional backend utilization,
  RT workload/AS/table metrics and tracked texture residency. JSON/text exports
  carry the same context. A delayed Nsight Graphics 2026.3.1 Vulkan trace on the
  RelWithDebInfo Sponza run sampled raygen/closest-hit and measured about 34%
  RT Core, 25% SM, 41% L2 and 63% DRAM throughput. Exact ray counts,
  per-pass/register attribution and the follow-up matched candidate comparison
  remain open. →
  [review](render/.review/R4.7.8.md),
  [journal](../.spec/journal/2026-09-27-r478-gpu-attribution.md),
  [plan](render/.plan/R4.7-gpu.md)

- **R4.7.5 CPU record reuse and graph-required shadow preparation (2026-09-27)** —
  Added RenderWorld and MaterialSystem revisions so unchanged CPU scene records
  avoid section/material traversal, table packing and address-patch generation.
  The compiled graph now selects whether shadow maps need preparation; capture
  graphs retain those consumers. Debug reload/transform edits invalidate the
  cache, and static frames report zero records packed/uploaded. Three fully
  resident RelWithDebInfo Vulkan Sponza windows show candidate medians of
  24.568 ms PT GPU p50, 28.610 ms total GPU p50 and 28.258 ms CPU total p50,
  versus 25.173/29.339/29.310 ms for R4.7.4. The PT GPU also moved, so the CPU
  cache's isolated benefit is unproven. RT-off disables PT and submits raster
  draws, but the capture is mostly black; material/residency, recovery and
  no-capture graph checks remain open. →
  [review](render/.review/R4.7.5.md), [plan](render/.plan/R4.7.md),
  [performance journal](../.spec/journal/2026-09-27-render-r4-7-performance-plan.md)

- **R4.7 GPU strategy (2026-09-27)** — Added GPU attribution,
  hit-shader/live-state reduction, conditional AS/coherence experiments and
  separate filtering/reconstruction tracks after the measured ~34 FPS result.
  R4.7.11–R4.7.13 now have candidate implementations and Sponza measurements;
  their acceptance limits remain in the matching reviews. →
  [plan](render/.plan/R4.7-gpu.md)

- **R4.7.4 source review and correction (2026-09-27)** — Exclusive geometry
  uploads now execute on the graphics queue family with a copy-write to
  consumer-read memory barrier; CPU scene-table packing and GPU table uploads
  have separate counters and packing time. Three matched RelWithDebInfo Sponza
  windows completed without new Vulkan/device-loss log errors. Median PT GPU
  p50 is 25.173 ms versus the 23.974 ms R4.7.3 baseline (+5.0%), so the reuse
  objective is met but no speedup is claimed. The upload defect's connection to
  the earlier driver reset remains unproven. →
  [source review](render/.review/R4.7.4.md), [R4.7 review](render/.review/R4.7.md),
  [performance journal](../.spec/journal/2026-09-27-render-r4-7-performance-plan.md)

- **R4.7.2 RT runtime blocker correction (2026-09-27)** — Fixed visibility
  miss-record stride and a secondary null-recorder crash during failed-frame
  cleanup. Corrected Debug Vulkan Cornell and fully resident Sponza now export
  valid Beauty captures with active PT. Startup zero records were transient.
  Two fully resident RelWithDebInfo Sponza windows measure PT GPU p50 median
  24.754 ms versus the prior 34.548 ms baseline median. More performance
  repeats, quality equivalence and lifecycle gates remain open. →
  [review](render/.review/R4.7.2.md),
  [journal](../.spec/journal/2026-09-27-r472-runtime-failure-correction.md)

- **R4.7 path-tracing optimization (2026-09-27)** — R4.7.0 now exposes
  fence/acquire/present durations, fresh GPU queries, scene/history/texture
  state, RT table uploads, descriptor, AS lifecycle and AS storage counts.
  R4.7.4 uses immutable Graphics-owned scene tables and frame-slot/history
  parity binding caches. Debug Vulkan validation covered steady frames, resize,
  a rejected dispatch and Sponza reload; steady per-frame allocations fell
  from one 64 KiB table upload, one descriptor pool/set and 904 table records
  to zero. The post-correction R4.7.4 candidate completed three matched
  120/300 RelWithDebInfo Sponza windows, with median PT GPU p50 of 25.173 ms
  versus 23.974 ms baseline; total GPU p50 regressed 4.2%. R4.7.3 measured one
  TLAS fast-trace candidate at 24.813 ms PT GPU p50 and
  786,098,560 B AS storage versus 23.974 ms and 728,189,952 B with neither
  preference; no preference is retained. Static-BLAS sampling stopped on
  `VK_ERROR_DEVICE_LOST`, leaving that comparison open. Earlier three-window
  baseline: median PT GPU p50 34.548 ms. →
  [review](render/.review/R4.7.md), [plan](render/.plan/R4.7.md),
  [roadmap](render/TODO.md)

- **R4.6 Sponza RT-enabled performance comparison (2026-09-27)** — Current
  Debug Vulkan measured 100.344 ms CPU p50 / 166.957 ms p95; current
  RelWithDebInfo measured 38.998 / 42.123 ms at 1094×619. Both report active
  path tracing after 120 warm-up and 300 samples. Debug validation is enabled;
  RelWithDebInfo validation is disabled, so this is diagnostic rather than a
  compiler-only comparison. → [matched comparison](render/.review/R4.6.md#matched-rt-enabled-debug-and-relwithdebinfo-runs--2026-09-27)

- **R4.6 Sponza frame-performance review (2026-09-26)** — Matched Vulkan
  Debug runs of original renderer source (`b35deba`) and current full RT-off
  source measure 26.6 and 26.3 FPS at 1094×619; CPU recording is 26.2 and 26.7 ms.
  Historical source is also slow when rebuilt without CPU optimization today.
  Current RelWithDebInfo measures 101 FPS. The earlier 80–90 FPS binary's
  compiler settings remain unknown; an optimized build is plausible, not proven.
  Diagnosis only; no performance fix applied. →
  [Debug-to-Debug review](render/.review/R4.6.md#debug-to-debug-follow-up--2026-09-26)

- **R4.6 Sponza startup performance review (2026-09-26)** — Removed redundant
  full-file hashing from logical Model path resolution; native loading still
  verifies product content and embedded integrity before Asset publication.
  A fresh Debug Vulkan run loaded 127 Assets in 46.018 seconds, versus 60.380
  and 91.000 seconds in diagnostic runs; historical runs vary down to 30.807
  seconds, so controlled repeated timings remain open. →
  [measured startup review](render/.review/R4.6.md#measured-sponza-startup-bottleneck-and-history--2026-09-26) ·
  [correction journal](../.spec/journal/2026-09-26-sponza-startup-bottleneck.md#verification-correction)

- **R4.6 Sponza / optional RT review (2026-09-26)** — Cornell acceptance
  remains fixture-specific. Latest source/captures use section textures and
  four diffuse bounces; the earlier uniform-magenta result is historical.
  A fresh RT-active capture at 2,008 pre-capture samples and the user's
  downsampled reference are both 768×435. The shaded interior remains almost
  black. Current scene disables environment illumination; continuation is
  diffuse-only despite GGX direct lighting. General indirect PBR remains open. →
  [reference-sized indirect review](render/.review/R4.6.md#reference-sized-indirect-light-review--2026-09-26-2013)
  · [general scene RT design](render/.plan/R4.6-general-scene.md)

- **Runtime Gameplay Actor commands (2026-09-26)** — Runtime now exposes
  `actor.list`, `actor.query`, and `actor.transform.set` through its generic command
  transport. Gameplay owns Actor names, bounded filtered value summaries,
  transform query, and root-transform mutation; Runtime only adapts the
  commands. All 987 CTest cases pass; live list/query/control and post-control
  screenshots were verified on `pbr_showcase`. →
  [GP9 plan](gameplay/.plan/GP9.md) ·
  [journal](../.spec/journal/2026-09-25-gameplay-gp9-runtime-commands.md)

- **Live2D semantic behavior contract (2026-09-16)** — L2D8.0 defines a
  versioned, SDK-free emotion/body-language vocabulary and validates authored
  motion/expression bindings against Product V2/V3 data. L2D8.1 now resolves
  intent deterministically into authored behavior references. L2D8.2 now
  publishes copied snapshots, terminal results, and bounded transition history.
  L2D8.3 adds deterministic fallback/transition/interruption/recovery replay,
  a copied viewer state graph, and command-report evidence on OpenGL and Vulkan.
  →
  [L2D8 plan](live2d/.plan/L2D8.md) ·
  [journal](../.spec/journal/2026-09-16-live2d-l2d8-3.md)

- **Live2D speech bubble (2026-09-15)** — the character can now say something. A
  manga-style bubble hangs beside the model, hugs its text, carries a tail aimed
  at it, pops in when the text is set, and appears in the same image as the model.
  It lives in the Live2D module because a speech bubble is a
  character-presentation element, and it **consumes the panel module** for its
  text — a character system using a display, not a display knowing about
  characters. Three findings shaped it. **A second render pass erases the model**:
  both backends re-apply the target's `load_op` clear on every pass begin, so the
  bubble's draws are appended to the model's own pass rather than given one of
  their own — a naive second pass validates cleanly, renders, and leaves an image
  containing only the bubble, which is a failure that looks like success.
  **The bubble is drawn, but its content is a display**: the outline is a signed
  distance field rather than a pattern of dots, because a bubble should read as
  drawn, while the interior is a cell-and-bezel grid so its background reads as a
  matrix too — three colours, and a grid whose pitch comes from the text's own dot
  count so characters land inside cells rather than across them. Because the shape
  provides transparency natively, the mask stays one bit per dot and the dot
  matrix's stamping and alignment invariant are untouched. **Placement is a matrix,
  not a viewport**: OpenGL and Vulkan measure a viewport's `y` from opposite ends,
  so a sub-rect placed that way would be mirrored between them; the pop-in rides
  the same matrix, so the shape is always drawn finished and the transform does the
  growing. Three defects were found in the host, which has no test — a data race, a
  mask that was never re-uploaded, and a shutdown crash that **also destroyed its
  own log**, because the logger flushes at shutdown and the crash prevented it. Two
  reported findings were false alarms and both were mine: a cross-backend
  divergence that was a comparison against a stale capture (the capture service
  suffixes rather than overwrites), and an aspect bug that was a diagnostic firing
  on frame one. Same-code captures differ by **131 channel samples of 2,764,800,
  maximum 1/255** — blend rounding, not a divergence. Full suite 914/915, the one
  failure the pre-existing `LevelLoaderTest` fixture. →
  [L2D8 speech bubble plan](live2d/.plan/L2D8-speech-bubble.md) · [PLANS](live2d/PLANS.md) · [journal](../.spec/journal/2026-09-15-live2d-l2d8.md)

- **Panel renders and captures on both backends (2026-09-15)** — the panel module
  became visible. P0 gave it a dot-matrix representation and P1 gave it real
  glyphs baked from a TrueType face, but nothing drew them; P2 adds an offscreen
  render path, a standalone `panel-viewer` host, and a PNG capture, so content
  now reaches an image. The panel draws as **one quad sampling a dot-mask
  texture**, which is not only the simplest option but the only one in contract:
  the generic submission permits indexed, non-instanced draws only, so a quad per
  character cell is unavailable. That turns out to be a gift — the mask is one
  texel per dot and the sampler is NEAREST, so drawing the quad larger than the
  mask *is* the chunky LED look, with no per-dot arithmetic. Geometry is static
  (four clip-space positions, six indices, nothing uploaded per frame) because
  the content lives in the texture, and a content change recreates the mask
  rather than updating it, since the backend exposes no in-place upload; the
  previous handle is released only after `WaitIdle`. **OpenGL and Vulkan captures
  of identical content are byte-identical** for both `OvO` and `OvO 中文` — a
  stronger result than Live2D ever produced, and expected here: a flat colour with
  NEAREST sampling leaves the backends nothing to disagree about. Decoding a
  capture back to its dot grid confirms the two `O`s identical, the `v` distinct,
  and the text upright rather than mirrored. Three supporting changes are worth
  recording. `BytesPerPixel` in Core now sizes `R8_UNORM`, without which a
  single-channel payload is rejected outright; the allocation-only path is
  unaffected because `TextureManager` checks it before validation, and a test
  pins that boundary. The panel got **its own application mode** rather than being
  loaded by the Live2D viewer, because that would make one module depend on the
  other — and its first run crashed on exactly the hazard that creates: `Engine`
  enumerated `Live2DViewer` as the standalone viewer in three separate branches,
  so the mode was named once as `IsStandaloneViewerMode` instead of adding a third
  entry to each list. The panel's `OriginAt` places one run per row; two
  independent runs on one row, per-character colour, effects, and world-space
  placement are all deferred with their reasons recorded. **The first capture was
  correct and did not look like a display**: five lit dots in a row fused into one
  solid bar, so the panel read as a low-resolution image rather than a matrix of
  elements. The fix is a bezel, and it is a *display* concern rather than a data
  one — the representation keeps one bit per dot and knows nothing about gaps,
  because a gap stored as content would have to be carried by every glyph, effect,
  and test. The fragment shader now leaves a dark margin inside each dot, taken
  from `fract` in dot space so the gap is a fraction of a dot rather than a pixel
  count and survives any zoom. It needed a second change to be visible at all:
  the render target is now sized to the **panel** rather than to the window,
  because at the original two pixels per dot even a correct bezel is sub-pixel.
  Five adjacent dots went from one fused slab to five distinct cubes. The panel's
  look is now settable rather than compiled in: `panel.appearance.configure` changes the
  dot gap and both colours, applying only the fields a caller sets and rejecting a
  value the shader would clamp, so a success never means something other than what
  was asked. Colours turned out to need a colour space — the target is sRGB and
  the hardware *encodes on store*, so a hex literal has to be linearised before it
  reaches the shader or it comes out lighter than requested. The planner does that
  conversion, which is why callers speak the display space a person picks in, and
  a capture taken with `#FFB000` decodes to exactly `(255, 176, 0)`. Two gaps were
  found while proving it and are recorded rather than fixed: **the viewer has no
  on-demand capture** — `render.screenshot` belongs to the Scene3D command path,
  so a standalone viewer can only capture at startup, which is the whole reason
  `--panel-text` and `--panel-dot-color` exist — and **the viewer window shows
  nothing**, because the panel draws to its own offscreen target and nothing
  presents it. The panel can also run a colour ramp from the dot colour to an
  accent colour, optionally animating — no new data, just fragment arithmetic — and
  its **span had to be the lit extent rather than the panel**: measured, a ramp
  across the panel moved the colour only from `(255,106,0)` to `(239,133,105)`
  across a short line, because the text occupied a twelfth of the width. Spanning
  the measured extent, the same text ramps to `(42,227,252)` at its centre. Writing
  that exposed **two defects shipped in the previous commit and found by neither
  of its test suites**: the appearance commands assigned render-thread state from
  the game thread — a data race, now queued and applied by the frame loop the way
  `window.resize` already worked — and `RefreshDotMask` was only called at
  startup, so `panel.text.set` changed the panel and **never re-uploaded it**.
  Both lived in the host, which had no test; that is the gap worth remembering.
  Full suite 878/879, the one failure the pre-existing `LevelLoaderTest` fixture. →
  [P2 plan](panel/.plan/P2.md) · [PLANS](panel/PLANS.md) · [journal](../.spec/journal/2026-09-15-panel-p2.md)

- **Spatial BVH stage 2 declined on measurement (2026-09-14)** — wiring
  `LinearBVH` into render-world culling was measured and then **not** shipped,
  because the measurement says it would be a slowdown rather than a speedup.
  A per-call build costs 57–70× the linear scan it would replace at every tested
  size (738 packets, sponza's scale, through 32768) and the ratio *worsens* with
  scale, so no threshold exists that makes it a win — the plan that assumed one
  was wrong. Traversal alone only beats a flat scan below roughly 10% survival
  (30× faster at 0.1%), and at sponza's 39% G-buffer survival it is 1.08×
  *slower*, because it then tests the frustum at every node and every primitive
  while the flat scan rejects on the first plane. The stakes are also small:
  sponza's entire G-buffer filter is 29.5 µs/frame, 0.18% of a 16.6 ms frame,
  while the measured 2.87 ms `section_packet_build_cpu_ms` sits in
  `BuildSectionCandidates`, which deliberately takes no frustum (the shadow
  schedulers need every caster) and so cannot be helped by a BVH at all. Two
  further findings reshaped the stage: `BuildVisibleProxies` and the `MeshProxy`
  overload of `BuildVisibleSections` are **dead in production** and called only
  by unit tests, and the cost is per-section rather than per-proxy — sponza is
  one proxy with 405 primitives, so little can be rejected once its aggregate
  bounds touch the frustum. A predicate-query entry point was added for the
  frustum case and then removed once that case was declined, because ray tracing
  would use `IntersectRay`/`IntersectRayAll` and nothing else called it; the
  public API is back to exactly what has a consumer. `scene_visibility.cpp` is
  unchanged and render culling is byte-identical to before. Full suite 751/752,
  the one failure the pre-existing `LevelLoaderTest` fixture. →
  [spatial-bvh spec](../.spec/specs/spatial-bvh.md)

- **Spatial BVH structure (2026-09-14)** — the engine's first spatial
  acceleration structure landed in `runtime/core/spatial/linear_bvh.h`/`.cpp` as a
  `LinearBVH` over `spatial::AABB` primitives, with no Render or Gameplay consumer
  yet. `LinearBVH` is not a template, so the implementation is in the `.cpp` and
  the `Spatial` target moved from INTERFACE to STATIC — the module's first
  source file. It indexes primitives by their position in the caller's array
  and stores only an index permutation, so `RenderWorld` keeps its `MeshProxy`
  array and Gameplay keeps its actors; the type stays `Math`-only and free of
  render policy, with `QueryOverlap` taking an `AABB` rather than a frustum. The
  build is binned SAH on the widest centroid axis with an equal-count fallback,
  which is what makes coincident-centroid input terminate rather than recurse
  forever, and `max_depth` is a hard cap so query stacks are fixed-size and
  allocate nothing. Malformed boxes are repaired rather than dropped — a swapped
  min/max pair is recovered exactly by swapping — with the affected indices
  reported so a caller can apply its own visibility policy. Note that
  `AABB::ExpandToInclude` silently ignores a NaN corner, which is why bounds are
  sanitized before they enter the tree. 25 new cases pass, the core being
  property tests against brute-force scans using the existing
  `IntersectRayAABB`. Wiring into `SceneVisibility` and `PickActor` is stage 2,
  deliberately separated so the structure is proven first; the two linear scans
  it replaces are O(n) today. Full Debug builds clean and the suite is 751/752,
  the one failure the pre-existing `LevelLoaderTest` fixture whose checked-in
  level references a model missing from the loose archive. →
  [spatial-bvh spec](../.spec/specs/spatial-bvh.md)

- **Asset AP1.5c range-aware residency reads (2026-09-14)** — AP1.4
  package/TOC work is explicitly deferred until the engine has a
  publish/shipping consumer. On the current loose `.archive` development path,
  Asset type descriptors now declare loader concurrency; built-in stateless
  readers use four bounded loader slots, legacy/custom readers remain
  serialized by default, independent dependency branches load concurrently,
  and ordinary concurrent root requests share an in-flight result. Native
  textures can commit a six-level tail view, finish a bounded background full
  read, and promote Render bindings with deferred GPU retirement; RGBA16F IBL
  inputs stay complete. The Asset regression set remains green at 139/139;
  the texture import suite is green at 11/11 including tail-mip commit, and
  the checked-in `level/performance_profile.level` remains the runtime
  validation fixture. Initial texture reads now fetch only the header,
  directory, and resident tail; complete hash/archive verification remains in
  the lazy background full-resolution task. In-place GPU mip upload remains
  open. →
  [AP1.5 plan](asset/.plan/AP1.5.md),
  [AP1.5c journal](../.spec/journal/2026-09-14-asset-ap1-5b.md)

- **C++20 module migration pass (2026-09-14)** — Core hash/cache/database/texture
  inputs, Asset product readers, Render snapshots/light data, Graphics buffer
  upload boundaries, Gameplay editor snapshots, and image-I/O memory inputs now
  use bounded spans or C++20 atomic shared-pointer specialization where the
  synchronous ownership contract permits it. Queued data remains owning and
  serialized formats are unchanged. Focused module tests pass; full Debug is
  still blocked by the pre-existing MSVC 14.34 `AssetImport` C1001 at
  `matrix4.tpp:533`, and the full CTest inventory has one known fixture failure
  plus unbuilt blocked/optional test executables. → [C++20 checklist](cpp20-migration-checklist.md)

- **Runtime core math C++20 pass (2026-09-14)** — scalar interpolation and
  angle conversion helpers are constrained with `std::floating_point` and are
  `constexpr`; vectors accept fixed-extent `std::span` inputs, matrices expose
  bounded row views, and invalid matrix initializer sizes are rejected. Vector
  indexing no longer crosses unrelated members with pointer arithmetic, and
  zero-quaternion normalization now returns identity. Focused Math tests pass;
  legacy vector raw-data APIs are removed, and `AssetImport` still exposes a pre-existing MSVC 14.34 internal compiler error
  in `Matrix4::MakeOrthProjMatrix`. → [C++20 checklist](cpp20-migration-checklist.md)

- **Editor ED3 magnetic placement (2026-09-13)** — a tool-row panel can now be dragged across
  the workspace, previewed against a dashed free region, and released there to pin it: it
  leaves the strip and is drawn inside that region's rectangle, with "Dock to tool row" and
  the **View** menu bringing it back. Placements persist to `save/editor_layout.json` under a
  new `placements` map, with version 1 files still read. The destinations are created by the
  TODO's third bullet — the Debug Viewer and Performance Profiler became tool-row panels, so
  their two regions are now free — and **a drop never displaces a panel**, which is what kept
  the stage from having to move panel ownership between the row and the component tree. Every
  rule is a pure tested function; the destination set, the region hit test (half-open, so
  tiling regions do not fight over their seams), and the whole drop rule are covered. Three
  defects were fixed during validation: invisible drop targets (a 1 px dashed outline at half
  alpha read as a rendering hole); a release over nowhere that never cleared the drag, which
  left the next click resolving a drop the user had not started; and a **View menu hardcoded to
  the two original panels**, which left the two new tabs with no entry and a closed one
  unrecoverable — the menu is now generated from the row, so a new panel cannot be forgotten.
  The placement path is
  verified through the command transport by writing the layout file and relaunching, which is
  the evidence ED1 could not produce. Editor tests 43/43 in both model targets; the full suite
  is 685/686, the one failure a pre-existing unrelated fixture. Both backends smoke-captured.
  → [ED3 journal](../.spec/journal/2026-09-13-editor-magnetic-placement.md),
  [ED3 plan](editor/.plan/ED3.md), [Editor TODO](editor/TODO.md)
- **Editor ED2 layout model (2026-09-13)** — panel geometry now comes from one layout
  model: named regions in a declarative splitter tree, resolved to rectangles once per
  frame, with draggable seams and persistence to `save/editor_layout.json`. Panels declare
  a slot and carry no geometry literal; `imgui.ini` no longer holds workspace geometry at
  all (verified: with the file deleted the workspace renders identically). Two pre-existing
  bugs were fixed as a consequence — the GPU Profiler overflowed the work area by 4% and
  drew over the Profile bar, and the tool row's band disagreed with the bar by a gap or an
  overlap depending on window height — because both were three hardcoded ratios describing
  one edge. All the arithmetic is ImGui-free and tested, including a tiling assertion
  swept over six window sizes that would catch either regression. 31 new tests pass; the
  full suite is 654/655 with one pre-existing unrelated fixture failure. Both backends
  smoke-captured, and the resize path is verified through the transport by writing a layout
  and relaunching. A follow-up defect was also closed: closing a panel was still terminal
  for the six region panels and two self-placing windows, because ED1's fix only re-routed
  the close for windows with a bound visibility. `HasCloseButton()` now defaults to false on
  the rule that a close button is a promise the window comes back; nothing in the editor
  overrides it, and tool-row tabs are the closable surface. → [ED2 journal](../.spec/journal/2026-09-13-editor-layout.md),
  [ED2 plan](editor/.plan/ED2.md), [Editor TODO](editor/TODO.md)
- **Editor ED1 tabbed tool row (2026-09-13)** — the Editor's bottom band is now one
  tabbed row instead of overlapping windows. The Log and Console are hosted as tabs
  with close buttons; a tab can be isolated into a standalone window and re-docked
  from its context menu; a new **View** menu shares one visibility state with the tab
  strip. Three latent defects were fixed on the way: closing a panel window was
  terminal (ImGui's close flag latched `is_open_` forever, so nothing could reopen a
  panel), `MenuItem::selected` was never read, and the Console skipped `EndChild` when
  a child region was clipped. The Console also drained deferred command results while
  hidden, which the row preserves through a pump hook for panels it does not draw. The
  new ImGui-free model is covered by 20 headless tests; editor tests pass 44/44 and the
  full suite 623/624 with one pre-existing unrelated fixture failure. Vulkan and OpenGL
  smoke captures show the row, the View menu, and the hosted Log tab. Interactive tab
  switching, isolate, and drag preview could not be scripted — the command transport
  has no input injection — and remain unverified by a live frame. ED2 and ED3 have since
  landed. → [ED1 journal](../.spec/journal/2026-09-13-editor-tool-row.md),
  [ED1 plan](editor/.plan/ED1.md), [Editor TODO](editor/TODO.md)
- **Asset Browser AB1.1 catalog snapshot provider (2026-09-13)** — added
  `ModelArchiveDatabase::ReadCatalog()` as one strict read-only enumeration
  transaction, a pure `detail/asset_catalog_builder` that joins that inventory
  with a bounded copy of live `AssetManager` state, and
  `AssetCatalogSnapshotProvider` implementing `IAssetCatalogSnapshotSource` in
  two disjoint phases so no Asset lock outlives capture. `AssetManager` gained
  only a friend declaration; no public enumeration API was added. Archive
  failure, limits, failed sources, and missing endpoints all yield valid
  `Partial` snapshots. The new tests found and fixed a builder defect that
  silently dropped every live record. Focused tests pass: archive 14/14,
  builder 25/25, provider 8/8; the asset-domain sweep is 276/277, the single
  failure a pre-existing missing-fixture case. AB1.2–AB1.4 remain open. →
  [AB1.1 journal](../.spec/journal/2026-09-13-asset-catalog-provider.md),
  [AB1.1 plan](asset/asset-browser/.plan/AB1.1.md)
- **Asset Browser AB1.2 read-only browser (2026-09-16)** — completed the
  imported-content metadata boundary, immutable Editor snapshot model, icon-first
  tile/table presentation, search/filter/sort/selection behavior, explicit refresh,
  synchronized View-menu/tab visibility, and the unbound AB1.3 reference callback
  seam. Validation used the test-level Editor fixture rather than Sponza; focused
  Asset and Editor tests passed, and the Vulkan startup smoke opened and listed the
  browser through the Runtime command path. AB1.3 reference traversal and AB1.4
  dual-backend integration remain open. → [AB1.2 closeout journal](../.spec/journal/2026-09-16-asset-ab1-2-closeout.md),
  [AB1.2 plan](asset/asset-browser/.plan/AB1.2.md)
- **Asset Browser AB1.3 reference viewer (2026-09-16)** — added the Editor-only
  forward/reverse adjacency projection, bounded dependency tree, deterministic
  Text export, shared/cycle/missing/unknown/truncation rows, and the requested
  horizontal connected-card tree presentation. Browser root opening, View-menu visibility, Copy,
  rerooting, and Locate in Browser remain read-only. Direct opening now roots at
  Runtime's currently loaded level identity, resolved through the immutable
  catalog snapshot, while an explicit browser selection remains authoritative.
  Focused reference-model tests pass 8/8, and a test-level Vulkan smoke showed
  the loaded level dependency tree through the panel command path. AB1.4 still
  owns checked-in Sponza and dual-backend evidence.
  → [AB1.3 journal](../.spec/journal/2026-09-16-asset-ab1-3.md),
  [AB1.3 plan](asset/asset-browser/.plan/AB1.3.md)
- **Asset Browser AB1.0 catalog contract (2026-09-13)** — added the value-only
  `AssetCatalogSnapshot` graph, the `IAssetCatalogSnapshotSource` provider
  boundary, four frozen `asset-catalog-v1/` stable-key builders,
  `CanonicalizeAssetCatalogSnapshot`, `ValidateAssetCatalogSnapshot`, and a
  Sponza-shaped fixture with a shared texture, an unresolved reference, and a
  deliberate cycle. The contract carries no payload, cache, database, or lock
  reference and adds no archive enumeration, manager capture, or UI. Asset tests
  pass 85/85; the 21 new catalog tests cover golden keys, dense-ID remapping,
  order independence, availability/coverage combinations, and partial failure.
  AB1.2–AB1.4 remain open. → [AB1.0 journal](../.spec/journal/2026-09-13-asset-catalog-contract.md),
  [AB1.0 plan](asset/asset-browser/.plan/AB1.0.md)
- **Live2D L2D7.2 instance behavior baseline (2026-09-13)** — added SDK-free secondary behavior configuration and canonical `AdvanceFrame` updates for deterministic blink, caller-driven gaze, breath, optional Product V3 physics, and pose. The legacy `AdvancePlayback` API remains a compatibility wrapper, invalid frame input is rejected before mutation, and the existing renderer/deferred pipeline is untouched. Focused and full Live2D tests pass (52/52). → [L2D7.2 journal](../.spec/journal/2026-09-13-live2d-l2d7-2.md), [L2D7 plan](live2d/.plan/L2D7.md)
- **Live2D L2D7 secondary behavior closeout (2026-09-16)** — L2D7.0–L2D7.5 are implemented: Product V3 behavior closure, instance-local secondary controllers, immutable user-data/hit queries, lifecycle/capability reporting, and viewer debug controls. The Live2D suite passes 56/56, SDK-off build passes, and existing OpenGL/Vulkan Product V3/control-deck captures show clean shutdown. Repository-wide ctest reached 935/936; the single failure is the unrelated LevelLoader fixture missing `model/rock1-bl/rock2` from the checked-in archive. → [L2D7 closeout journal](../.spec/journal/2026-09-16-live2d-l2d7-closeout.md), [L2D7 plan](live2d/.plan/L2D7.md)
- **Live2D L2D7.1 Product V3 import baseline (2026-09-13)** — added typed immutable physics/pose bytes, ordered hit areas, and user-data values with bounded backward-compatible serialization; model3 import now validates and retains the complete behavior closure before publishing the native product. Product V1/V2 remain readable, and runtime pose loading accepts both the new typed field and the legacy compatibility path. OpenGL/Vulkan viewer smoke and focused Live2D tests pass. → [L2D7.1 journal](../.spec/journal/2026-09-13-live2d-l2d7-1.md), [L2D7 plan](live2d/.plan/L2D7.md)
- **Live2D L2D7.0 phase reconciliation baseline (2026-09-13)** — split the
  L2D6 playback transaction into explicit pre-expression and post-expression
  contributor phases so future deterministic blink can execute before
  expression, while pose remains after expression and before the single Core
  update. Public playback behavior and module boundaries are unchanged; Product
  V3 and secondary controllers remain in L2D7.1–L2D7.4. → [L2D7.0 journal](../.spec/journal/2026-09-13-live2d-l2d7-0.md),
  [L2D7 plan](live2d/.plan/L2D7.md)
- **Live2D L2D6.4 playback hardening and L2D7 handoff (2026-09-16)** — closed
  Product V1/V2 compatibility, retained-resource lifetime, SDK-off, and
  full-duration authored-motion evidence. The standalone viewer now registers
  the existing screenshot command through a deferred service resolver; OpenGL
  and Vulkan runs crossed the Hiyori motion boundary, exported validation
  captures, and shut down cleanly. Focused screenshot/Live2D tests pass 20/20;
  the full Live2D suite remains green at 56/56. → [L2D6.4 journal](../.spec/journal/2026-09-12-live2d-l2d6-4.md),
  [L2D6.4 plan](live2d/.plan/L2D6.4.md)
- **Live2D L2D6.3 deterministic playback transaction (2026-09-16)** — closed the
  playback hardening gate with two-instance Mao replay, priority and same-name
  expression restart coverage, authored-fade cancellation, invalid-delta
  atomicity, and deterministic active/pending transition capacity failures. The
  full Live2D suite passes 56/56 and the SDK-off runtime build passes; authored
  motion-user-event records remain a named L2D6.4 fixture follow-up. →
  [L2D6.3 journal](../.spec/journal/2026-09-12-live2d-l2d6-3.md),
  [L2D6.3 plan](live2d/.plan/L2D6.3.md)
- **Live2D L2D6.2 instance-local clip library (2026-09-12)** — runtime instance
  construction now parses Product V2 motions and expressions with pinned Cubism
  consistency checking, applies authored fades and EyeBlink/LipSync IDs, owns
  managers/clips per instance, and assigns non-reused instance serials. Public
  lookup remains SDK-free; playback/update semantics stay in L2D6.3. →
  [L2D6.2 plan](live2d/.plan/L2D6.2.md)

- **Live2D L2D6.1 typed animation product/import (2026-09-12)** — Product V2
  now preserves authored motion groups/indexes, optional fade overrides, opaque
  motion sound bytes, expression names/bytes, and parameter-target groups while
  retaining V1 read compatibility. The importer validates referenced JSON,
  extensions, names, IDs, bounds, and asset-root containment before publishing
  native textures; provider metadata is version 2. → [L2D6.1 plan](live2d/.plan/L2D6.1.md)

**Snapshot: 2026-09-12.** This is the agent's source of truth for *what state the world is in* — update it as work lands so a future session doesn't re-derive it. Per-module detail lives in the module docs ([asset](asset/asset_module.md), [graphics](graphics/graphics_module.md), [render](render/overview.md), [resource](resource/resource_module.md), [reflection](reflection/PLANS.md)); this page is the one-line-per-item index.

**Current release: v1.3.0.**

- **Runtime window resize command (2026-09-12)** — new `window.resize`
  Runtime command taking `width`/`height` (1–16384) and resizing the active
  window's client area. It works in **every** host mode including the
  standalone Live2D viewer, which resolves its own window through the
  `IApplicationHost` window resolver because the viewer owns its window rather
  than using Runtime's shared window system. This supersedes L2D5's frozen
  contract #2, which had refused `--agent-port` in viewer mode. The command is
  `MutatesState`, so the Agent transport only accepts it when `--agent-port` is
  passed; the parser grants `CommandCapability::Mutating` in that case. It
  *records* the request and reports `data.applied = false`, because it runs on
  the Game lane and the window is applied on the window thread at its next
  frame boundary — `success` does not mean "already resized". Verified by unit
  tests and by both backends observed through `--agent-port` in viewer mode. →
  [`window.resize`](command/built_in_commands.md#windowresize)

- **Live2D L2D5.3 fixture, blend coverage, and reference disposition
  (2026-09-12)** — closed V1 acceptance item 9 from fixture data: the SDK's
  Mao (262 drawables, 239 normal / 15 additive / 8 multiplicative) is asserted
  through a new read-only `live2d.model.report` Runtime command contributed by
  the viewer host, identical on OpenGL and Vulkan, with a Hiyori negative
  control proving the report discriminates rather than always answering true.
  L2D4's fixture exercises no additive or multiplicative drawable at all, so
  the item-9 claim previously had no fixture behind it. Added a `--live2d-model`
  launch option so a locally provisioned fixture can be selected for a run
  without editing tracked config, and fixed V1 importer defect #1 from the
  L2D6.0 characterization (an expression's display `Name` was resolved as a
  file path), which had made any model shipping expressions unimportable.
  Item 11 is recorded as an **accepted limitation**: the official sample needs
  GLEW 2.2.0, which the SDK does not ship and this environment cannot fetch
  (GitHub unreachable; GLEW absent from the machine). `tools/kp.ps1` gained a
  Live2D rule, and a pre-existing crash in that script — an empty collection
  bound to a mandatory parameter, which made `validate` fail for *every* file
  before reaching a build — was fixed. →
  [L2D5.3 journal](../.spec/journal/2026-09-12-live2d-l2d5-3.md)

- **Live2D L2D5.4 V1 closeout and L2D6 handoff (2026-09-12)** — items 8–10
  pass; official R5 comparison is an accepted limitation because GLEW 2.2.0 is
  unavailable. The landed viewer is the live2d-viewer IApplicationHost mode of
  KimPeanutEngine.exe; the L2D6 entry gate is checked and product/lifetime/
  submission boundaries are unchanged. →
  [L2D5.4 plan](live2d/.plan/L2D5.4.md)

- **Live2D L2D4.5 submission hardening and cross-backend parity (2026-09-11)**
  — split submission execution from frame services behind a new
  `RenderSubmissionFrame` seam, so the executor is testable without a graphics
  backend and every failure path now fails before publishing work
  (structurally invalid work rejected up front, exhaustion records zero passes,
  a rejected bind or target begin closes the active target and flags
  `partial_output`). `Live2DRenderer` resizes transactionally and rejects
  snapshots whose revision, topology, or frame sequence does not match its
  proxy. The two backends now derive the sRGB transfer from the attachment
  format instead of a shader-side `#if`: the Vulkan-only encode was removed,
  the product target is `RGBA8_SRGB` on both APIs, OpenGL's clear enables
  `GL_FRAMEBUFFER_SRGB`, and readback gates on "is 8-bit RGBA" rather than
  SRGB-only, which had made the Vulkan product target unreadable. Normal blend
  now publishes its own coverage (`a = src.a + dst.a*(1-src.a)`) so a
  transparent-clear capture shows blend coverage. New `--capture-view`,
  `--capture-alpha`, and `--exit-after-capture` launch options plus
  [tools/compare_capture_regions.py](../tools/compare_capture_regions.py)
  compare the two backends per region: all four regions (non-edge opaque,
  partial alpha, transparent background, filtered edge) are inside the frozen
  L2D4.0 tolerances, with the transparent background matching at exactly 0.
  `--exit-after-capture` made the shutdown path reachable, which is how a
  dangling Cubism framework-option pointer was found and fixed — the four
  viewer runs now exit 0 having reached `CubismFramework::Dispose() is
  complete.` Focused suites 63/63; full run 508/509 with one pre-existing
  archive-content failure. →
  [L2D4.5 journal](../.spec/journal/2026-09-11-live2d-l2d4-5.md)

- **D5 Vulkan/OpenGL silhouette gate (2026-09-10)** — corrected the smoke
  comparator to flood-fill border-connected background before measuring model
  topology. Dark shadowed pixels are no longer misclassified as missing
  geometry; the strict translation, missing-feature, and bounded-edge probes
  remain active. Fresh `GraphicsSmoke` now passes both APIs. →
  [D5 comparator journal](../.spec/journal/2026-09-10-d5-silhouette-comparator.md)

- **Live2D L2D4.3 generic submission and unmasked planning (2026-09-10)** —
  Render now owns an API-neutral ordered submission protocol and executor for
  frame-local uniforms, sampled textures, geometry uploads, targets, and
  indexed draws. Live2D compiles SDK-free snapshots into that protocol with
  stable drawable order, visibility/opacity policy, blend/culling pipeline
  selection, and explicit position/UV/index streams. Masked drawables fail
  before publication until L2D4.4. Focused submission/planner tests and the
  existing Live2D, Render, and schedule tests pass. →
  [L2D4.3 journal](../.spec/journal/2026-09-10-live2d-l2d4-3.md)

- **Live2D L2D4.4 packed mask planning and generic pass emission (2026-09-11)**
  — added an SDK-free packed RGBA mask-atlas planner with deterministic
  context sharing, active-consumer bounds, 5% expansion, 36-slot assignment,
  and model-to-mask/sample matrices. Live2D now compiles clipping into an
  ordinary mask-source pass followed by the existing color pass; unmasked
  drawables continue using the L2D4.3 pipelines. Focused CPU/planner and
  generic executor tests pass. Native Live2D shader/resource creation and
  backend readback remain the next integration gate. →
  [L2D4.4 journal](../.spec/journal/2026-09-11-live2d-l2d4-4.md)

- **Live2D concrete renderer preview (2026-09-11)** — added renderer-owned
  shader/pipeline/resource creation, packed-mask target setup, generic Render
  submission, Live2D capture, and the minimal camera-only
  `level/live2d_test.level` fixture. `config/live2d.json` now selects an
  offline native `.live2d` product; runtime no longer imports Hiyori source or
  writes a temporary product closure. Hiyori now renders correctly through
  both configured OpenGL and Vulkan paths. OpenGL now applies pipeline blend
  state explicitly; the Live2D Vulkan uniform binding exposes the fragment
  stage as required by the shader interface. →
  [renderer journal](../.spec/journal/2026-09-11-live2d-renderer.md)

- **Engine MODE1.1 host composition seam (2026-09-11)** — Runtime now owns a
  neutral `ApplicationMode`/`IApplicationHost` contract and provider registry.
  The application parses `--mode scene3d|live2d-viewer`, keeps `scene3d` as
  the default, and rejects viewer mode until a concrete provider is registered.
  No Live2D dependency was added to Runtime and the existing scene/PBR startup
  path is unchanged. → [engine host plans](engine/PLANS.md),
  [MODE1.1 journal](../.spec/journal/2026-09-11-engine-mode1-1.md)

- **Engine MODE1.2 scene-host isolation (2026-09-11)** — added the built-in
  Runtime `Scene3DHost` lifecycle shell and made module composition mode-aware.
  The original `scene3d` Gameplay/RenderWorld/DeferredRenderer/editor path is
  still the active implementation, while Live2D module, viewer panel, and
  render extension registration are excluded from scene mode. Vulkan/OpenGL
  `GraphicsSmoke` remains passing. → [MODE1.2 journal](../.spec/journal/2026-09-11-engine-mode1-2.md)

- **Engine MODE1.3 standalone Live2D viewer (2026-09-11)** — added lazy scene
  service construction and a Live2D-module-owned `Live2DViewerHost`. Viewer
  mode owns its GLFW window, RHI backend, frame contexts, Cubism system, Hiyori
  asset, and renderer without constructing `RenderWorld`, `DeferredRenderer`,
  level state, or editor UI. Generic render submissions can now target the
  backend-owned presentation attachment; OpenGL viewer startup and first-frame
  smoke pass. Vulkan startup/capture evidence was completed in MODE1.4. →
  [MODE1.3 journal](../.spec/journal/2026-09-11-engine-mode1-3.md)

- **Engine MODE1.4 startup validation and viewer capture (2026-09-11)** — launch
  parsing now rejects scene-only options in `live2d-viewer` mode and supports a
  viewer-only one-shot `--capture` path. The standalone host captures the
  presented Hiyori image at the correct OpenGL/Vulkan presentation boundary,
  resizes its feature-owned target with the backend extent, and asserts that
  Scene3D services remain absent. OpenGL and Vulkan captures use aligned
  presentation color encoding, show the widened Hiyori framing, and remain
  isolated from the deferred/PBR scene path. →
  [MODE1.4 journal](../.spec/journal/2026-09-11-engine-mode1-4.md)

- **Engine MODE1.5 extension retirement (2026-09-11)** — removed the temporary
  `IRenderExtension` registration seam from `RenderSystem` and deleted the
  obsolete scene-side Live2D module/editor preview path. `Live2DViewerHost`
  now owns `Live2DRenderer` directly. The standalone viewer now reads its
  presentation backdrop from `config/settings.json`'s separate
  `window_background_color` setting and submits that color through the
  API-neutral presentation contract; the generic RenderSubmission executor
  and deferred/PBR scene path remain unchanged. →
  [MODE1.5 journal](../.spec/journal/2026-09-11-engine-mode1-5.md)

- **Live2D standalone ImGui viewer shell (2026-09-11)** — the dedicated viewer
  now presents Hiyori through an ImGui-style workspace with a central Live2D
  panel, OutputLog, and a Live2D/backend performance profiler. Live2D renders
  into an offscreen target before ImGui composition; scene services and the
  deferred/PBR editor path remain excluded. OpenGL and Vulkan captures show the
  same configured viewer backdrop. →
  [Live2D module guide](live2d/README.md),
  [MODE1.5 journal](../.spec/journal/2026-09-11-engine-mode1-5.md)

- **Live2D L2D4.2 SDK-free model extraction (2026-09-10)** — added retained,
  ordered Texture payloads, value-only static topology and frame snapshots,
  canonical mask-source contexts, topology revisions, finite/range validation,
  and atomic extraction tests. Two instances now share immutable model/texture
  payloads while keeping independent Cubism state; the imported Hiyori fixture
  remains valid after its Asset wrapper is unregistered. →
  [L2D4.2 plan](live2d/.plan/L2D4.2.md),
  [L2D4.2 journal](../.spec/journal/2026-09-10-live2d-l2d4-2.md)

- **Live2D L2D4.1 common streaming geometry (2026-09-10)** — corrected the
  API-neutral buffer/geometry-view contract, immutable and per-frame buffer
  storage on OpenGL and Vulkan, explicit UInt16/UInt32 indexed geometry with
  topology, index-view offsets, base-vertex support, observable bind failures,
  and a six-frame two-stream runtime smoke sequence. `GraphicsContractTest`
  passes 19/19 and `RenderPassScheduleTest` passes 100/100. The full
  `GraphicsSmoke` executable reaches both backends and the new path, and now
  passes the D5 Vulkan/OpenGL silhouette gate after the comparator fix.

- **Live2D L2D4.0 render contract freeze (2026-09-09)** — froze the R5
  conformance policy for linear shader math, premultiplied RGBA8 sRGB output,
  stable equal-order drawing, compatible normal/additive/multiplicative
  blending, inverse packed-mask storage, and one 256² RGBA8 mask atlas with
  36 active contexts. Added an SDK-free CPU contract test and a value-only
  `Live2DRenderFeatureReport` with stable unsupported-feature diagnostics.
  Official image capture remains blocked by the external-only sample fixture
  and the absence of a built official sample executable; synthetic cases are
  the CI evidence until redistribution is approved. →
  [L2D4.0 plan](live2d/.plan/L2D4.0.md),
  [L2D4.0 journal](../.spec/journal/2026-09-09-live2d-l2d4-0.md)

- **Live2D L2D1 SDK integration (2026-09-08)** — added an optional Cubism 5
  Native R5 build boundary, enabled by default for development, using the
  external SDK at configuration time,
  backend-neutral Framework runtime sources, allocator/log/lifecycle guards,
  three focused Core/model tests, and an editor aspect-fit animated placeholder
  panel. The application composition root creates an Engine-owned
  `Live2DModule`; the module owns `Live2DSystem`/Cubism lifetime and registers
  the placeholder through the generic editor extension registry;
  `EditorUILib` has no Live2D dependency.
  SDK-off and SDK-on main-engine builds pass; Asset import and custom rendering
  remain Asset AX1 and Live2D L2D2–L2D5 work. →
  [Live2D roadmap](live2d/TODO.md),
  [L2D1 journal](../.spec/journal/2026-09-08-live2d-l2d1.md)

- **Live2D L2D2 Asset integration (2026-09-08)** — added the module-owned
  `Live2DModelResource`, custom type `0x1000`, bounded versioned `.live2d`
  product codec/loader, and database-free `.model3.json` importer. The Hiyori
  package under `asset/live2d` is covered by deterministic import, traversal,
  malformed-product, ordinary AssetManager texture-dependency, and
  Cubism-backed instance-isolation tests. Later rendering remains open. →
  [L2D2 plan](live2d/.plan/L2D2.md),
  [L2D2 journal](../.spec/journal/2026-09-08-live2d-l2d2.md)

- **Live2D L2D3 offline import command (2026-09-08)** — connected the
  module-owned `.model3.json` provider to `KimPeanutAssetTool import-live2d`.
  The command stages and validates immutable Texture products, publishes the
  sibling `.archive`, and writes the `.live2d` root last. →
  [Live2D roadmap](live2d/TODO.md),
  [L2D3 journal](../.spec/journal/2026-09-08-live2d-l2d3.md)

- **Asset AX1.0 baseline characterization (2026-09-08)** — pinned current
  built-in `AssetType` values, `AssetID` packing, suffix routing, typed payload
  lifetime, dependency-protected unload, owned-child rollback, and load
  observation behavior. → [AX1 plan](asset/.plan/AX1.md),
  [AX1.0 journal](../.spec/journal/2026-09-08-asset-ax1.md)

- **Asset AX1.1 polymorphic payload core (2026-09-08)** — replaced the
  top-level built-in resource variant with `std::shared_ptr<IAssetPayload>`;
  built-in resources now report their type through the common interface, and
  typed access uses `std::dynamic_pointer_cast` while preserving payload
  lifetime, built-in IDs, routing, and cache transactions. Generic loader
  registration and the reserved custom type range remain AX1.2 work. →
  [AX1 plan](asset/.plan/AX1.md),
  [AX1.1 journal](../.spec/journal/2026-09-08-asset-ax1-1.md)

- **Asset AX1.2 generic type/loader registry (2026-09-08)** — added explicit
  descriptor registration and one-way sealing, routed runtime suffixes through
  registered loader callbacks, preserved built-in `AssetType` values, and
  reserved `0x1000..0xEFFF` for module-owned custom types. Payload/type
  mismatches are rejected before cache publication; the registry contains no
  Live2D knowledge. →
  [AX1 plan](asset/.plan/AX1.md),
  [AX1.2 journal](../.spec/journal/2026-09-08-asset-ax1-2.md)

- **Asset AX1.3 offline importer registry (2026-09-08)** — added the
  database-free `AssetImportRegistry` with explicit provider selection,
  longest compound suffix matching, typed polymorphic provider results, and
  model/texture adapters. AssetImport owns texture publication and model
  archive transactions; the registry builds without AssetRuntime and runtime
  loading remains archive-read-only. → [AX1 plan](asset/.plan/AX1.md),
  [AX1.3 journal](../.spec/journal/2026-09-08-asset-ax1-3.md)

- **Asset AX1.4 extension hardening (2026-09-08)** — added isolated fake-module
  coverage for malformed payloads, throwing loaders, dependency rollback,
  concurrent same-path deduplication, serialized loader access, unload, and
  direct registration validation. Async observations now resolve custom types
  through the generic registry; the public registration contract documents the
  custom range and pre-first-load sealing rule. Live2D remains a consumer of
  this generic contract, not an Asset special case. → [AX1 plan](asset/.plan/AX1.md),
  [AX1.4 journal](../.spec/journal/2026-09-08-asset-ax1-4.md)

- **AssetTool AT1.3 bounded pipeline implementation (2026-09-10)** — added
  metadata-first texture estimation, memory-budgeted worker cooking, bounded
  completion backpressure, coordinator-only staging/publication, cancellation,
  and operation-scoped cleanup while preserving the root-last archive
  transaction. CLI policy controls and regression coverage are in place;
  focused/full tests pass, three-run RelWithDebInfo Sponza samples show a
  2.095× default-worker speedup over one worker, and fresh Vulkan/OpenGL Sponza
  captures match. Closure-growth memory stress and the complete injected-
  failure matrix now pass, including blocked-producer and blocked-memory
  cancellation cleanup.
  → [AT1.3 plan](asset/.plan/AT1.3.md),
  [AT1.3 journal](../.spec/journal/2026-09-10-assettool-at1-3.md)

- **AssetTool AT1.4 CPU compression (complete 2026-09-10)** — the allocation-free
  `ReferenceV1` path, versioned encoder/quality identity, diagnostics, quality
  checks, and pinned `rgbcx` comparison are landed. The lifetime cleanup moves
  decoded pixels and releases intermediate CPU mip data. `ReferenceV1` remains
  the accepted production default; `rgbcx` is diagnostic-only after failing
  the throughput gate. →
  [AT1.4 plan](asset/.plan/AT1.4.md),
  [AT1.4 journal](../.spec/journal/2026-09-10-assettool-at1-4.md)

- **AssetTool AT1.5 fast no-op import (complete 2026-09-10)** — routine cache
  hits now hash recorded source dependencies and check product metadata without
  reading or deserializing native product bytes. Missing/truncated products
  still rebuild; same-size replacement and full archive corruption remain the
  explicit `integrity` audit's responsibility. Cache-probe counters and byte
  telemetry are printed by AssetTool. →
  [AT1 plan](asset/.plan/AT1.md),
  [AT1.5 journal](../.spec/journal/2026-09-10-assettool-at1-5.md)

- **AssetTool AT1.6 integration performance gate (2026-09-10)** — added a
  transactional dependency metadata cache that reuses recorded source hashes
  when size/write-time identity is unchanged. Three fresh RelWithDebInfo
  Sponza samples measured 60.49–61.03 s cold and 0.031–0.035 s no-op, with
  2.107 GB written and approximately 750 MB peak working set; one-worker and
  default-worker archives were byte-identical and passed integrity. The
  current GraphicsSmoke executable now passes the D5 Vulkan/OpenGL silhouette
  comparison; the cross-backend gate is closed. → [AT1 plan](asset/.plan/AT1.md),
  [AT1.6 journal](../.spec/journal/2026-09-10-assettool-at1-6.md)

- **Local MCP engine bridge (2026-09-08)** — added a stdio MCP server and
  machine-readable command catalog for launching or attaching to the live
  Runtime agent endpoint. Typed tools expose GPU/CPU/combined profiler data,
  command discovery, async polling, and scene/normal/depth captures while
  preserving C++ Runtime ownership of command policy, thread dispatch, and
  render synchronization. → [MCP bridge](../mcp/README.md)
- **Render issue-9.7 Sponza quality/throughput (2026-09-17)** — Stage 0
  instrumentation, the Stage 1 runtime mip path, the Stage 2 portable native
  texture importer/cooker, and the Stage 3 Vulkan frame-slot descriptor-pool
  arena slice, the Stage 4 section-visibility/static-shadow slice, and the
  Stage 5 front-to-back G-buffer ordering slice are landed; post-startup
  before/after profile capture remains pending. The
  remaining failures are texture-minification speckle and approximately 30 FPS,
  with the resolved black-frame defect excluded. Earlier verified pressure
  included missing mip chains, a 72×4K RGBA8 texture closure, Vulkan pool-per-
  draw descriptors, whole-model visibility, and unconditional static-shadow
  redraw. The pool lifetime, section visibility, and shadow-cache mechanisms
  are landed, but a supplied post-Stage-5 profile
  attributes the frame to CPU submission: 28.12 ms record versus 10.98 ms GPU.
  Stage 6.0 telemetry now publishes those subphase timings and counters, Stage
  6.1 now stamps effective directional-shadow fits so inside-fit camera motion
  reuses the map, Stage 6.2 now reuses stable geometry/material binding sets
  with dynamic uniform offsets, and Stage 6.3 now suppresses redundant native
  recorder state work while sharing one lean section-packet source per frame;
  Stage 6.4 now bounds OpenGL uniform uploads to dirty written ranges; repeated
  unchanged editor viewport-size requests no longer reset the cache. The
  fixed-window Stage 6.0 proof is now recorded on Vulkan Debug, Vulkan
  RelWithDebInfo, and OpenGL RelWithDebInfo with per-pass CPU/GPU measurements
  and preserved SceneColor captures. Stage 6.5 re-profiling remains open before
  larger submission redesign. →
  [issue](render/issue/issue-9.7.md), [plan](render/.plan/issue-9.7.md),
  [review](render/.review/issue-9.7.md)
- **MI1.7-R1 Asset build boundary (2026-09-06)** — split the database-free
  product/native layer, runtime AssetManager, archive database, and offline
  importer into explicit CMake targets. `AssetImport` no longer depends on
  `AssetRuntime`; `Core` no longer exports `Database`; legacy Assimp runtime
  loading is controlled by `KPENGINE_ENABLE_FOREIGN_MODEL_COMPAT`. MI1.7
  remains open for the later material-resolution, rollback, packaging, and
  integration-validation findings. → [MI1.7 plan](asset/.plan/MI1.7.md),
  [model-import journal](../.spec/journal/model-import.md)
- **MI1.7-R2 native material selection (2026-09-06)** — native Model ordered
  Material dependencies now participate in LevelInstance section selection;
  dense Level overrides take precedence, followed by Model slots, authored
  fallback, and the engine-owned magenta error Material. Native Levels may
  omit `material`; legacy foreign Levels remain strict. → [MI1.7 plan](asset/.plan/MI1.7.md)
- **MI1.7-R3 transactional native Model registration (2026-09-06)** —
  `NativeModelLoader` is declaration-only; AssetManager now resolves external
  dependencies before registering and binding the inline Mesh child, commits
  Model/child ownership together, rolls back failed parent registration, and
  retires owned children on parent unload. Missing/corrupt dependencies and
  concurrent duplicate loads no longer leave unreachable Mesh assets. →
  [MI1.7 plan](asset/.plan/MI1.7.md), [model-import journal](../.spec/journal/model-import.md)
- **Readable Level model references (2026-09-06)** — Levels may now expose a
  logical model key such as `model/brickwall/floor`; Level parsing resolves it
  through a read-only archive lookup to a verified hash-named native Model.
  Native product loading remains database-free, and missing/ambiguous/corrupt
  mappings fail without importing or mutating project content. →
  [MI1 plan](asset/.plan/MI1.md), [MI1.7 plan](asset/.plan/MI1.7.md)
- **MI1.7-R5 archive product verification (2026-09-06)** — Native Models and
  generated Materials under `.archive` now require canonical `models`/
  `materials` layout and a lowercase SHA-256 filename matching the complete
  product bytes before parsing. Invalid native products fail without SQLite
  access or foreign fallback; authored non-archive Materials remain valid. →
  [MI1.7 plan](asset/.plan/MI1.7.md),
  [model-import journal](../.spec/journal/model-import.md)
- **MI1.7-R6 bounded foreign compatibility (2026-09-06)** — OBJ, FBX, GLTF,
  and GLB runtime loading is explicitly transitional, compile-time gated, and
  emits stable enabled/disabled diagnostics. STL remains offline-import-only;
  native failures never auto-import or fall through to foreign loading. →
  [MI1.7 plan](asset/.plan/MI1.7.md),
  [model-import journal](../.spec/journal/model-import.md)
- **MI1.7-R7 runtime integration seam (2026-09-06)** — added a checked-in
  multi-material fixture contract and composed `AssetManager::LoadSync` test.
  It verifies canonical native Model/Material dependency ordering, recursive
  shader/texture loading, reverse references, concurrent deduplication, and
  owned-Mesh cleanup. Product packaging and Vulkan/OpenGL capture remain MI1.8
  evidence. → [MI1.7 plan](asset/.plan/MI1.7.md),
  [model-import journal](../.spec/journal/model-import.md)
- **MI1.7-R8 Level integration seam (2026-09-06)** — the native runtime
  fixture now registers its readable logical model key in the archive and
  loads the checked-in Level through `AssetManager`, including the implicit
  error-material fallback. This verifies the Level lookup boundary in addition
  to direct Model loading; immutable package promotion and backend captures
  remain MI1.8 evidence. → [MI1.7 plan](asset/.plan/MI1.7.md),
  [model-import journal](../.spec/journal/model-import.md)
- **MI1.8 authoring tool slice (2026-09-06)** — added the standalone
  `KimPeanutAssetTool` for import/reimport, source status, logical Model
  inspection, archive integrity checks, and diagnostics. Generated Materials
  can be promoted to authored paths with rebased references and explicit
  archive overrides without mutating immutable products. All checked-in Levels
  now use extensionless logical keys backed by native `.model` products;
  PBR Showcase material overrides were corrected and captured on Vulkan/OpenGL;
  broader cross-backend coverage remains open. →
  [MI1.8 plan](asset/.plan/MI1.8.md),
  [model-import journal](../.spec/journal/model-import.md)

## Done

- **Render graph R3 closed through R3.7 as a gate (2026-09-18)** — R3 is
  complete through R3.6: the compiled plan schedules passes, is authoritative
  for resource state, and declares its transients, with the executor owning the
  attachment boundary, portable usage requirements reaching Graphics as intents
  rather than native layouts, and `SceneHdr` served by a Graphics-owned pool
  with serial-quarantined reuse. R3.7 lists five extensions — subresources,
  aliasing, async compute, parallel recording, acceleration structures — and
  none had a consumer when the gate closed: the pool held one transient, the
  engine had no compute shaders, no ray-tracing work was planned, and R3.4
  measured recording as not the binding constraint. It is therefore closed as
  a gate with recorded unlock criteria rather than started, and that closure is
  accepted: the render graph roadmap has no open R3 item. Ray tracing is now
  proposed separately as R4, so this historical closure is not reopened. R4.0
  has now selected ray-query directional hard-shadow visibility with the existing
  directional shadow-map fallback, and the Vulkan smoke path fails on captured
  validation errors after orderly cleanup. →
  [R3 plan](render/.plan/R3.md), [R4 plan](render/.plan/R4.md),
  [render graph TODO](render/render_graph/TODO.md)

- **GPU pass timing reaches the profiler on Vulkan (2026-09-18)** — Vulkan had
  written per-pass timestamps since issue-9.7, but the profiler reported no GPU
  time at all: the backend read the whole frame's query range in one call, and a
  pass that was skipped — a cached directional shadow, a conditional capture
  view — writes no timestamps, which makes a whole-range read answer
  `VK_NOT_READY` and discards every pass in the frame. Reads now ask for
  per-query availability and gate each pass on its own. The same frame shows the
  matching defect on OpenGL, where a skipped pass reported the previous frame's
  value as current, so OpenGL now gates a pass on whether it issued a counter
  that frame. Both backends therefore report a numeric time for a pass that ran
  and `null` for a pass the plan skipped. Measured on the sponza editor fixture,
  Vulkan: G-buffer 3.65 ms, lighting 0.13 ms, tone map 0.06 ms, 4.03 ms total,
  with the cached shadow as `null`; forcing a shadow cache miss (window resize)
  reported 4.56 ms for that pass. OpenGL reported 3.76 ms G-buffer and `null`
  for the cached shadow where it previously showed a stale 21.9 ms. →
  [deferred-PBR roadmap](render/deferred_pbr/TODO.md),
  [profiler command contract](command/built_in_commands.md)

- **Render graph R3.4 and the frame-rate investigation (2026-09-17)** — The
  compiled graph plan is now the only authority for pass order and logical
  resource flow: `DeferredRenderer` compiles one plan per frame-start condition
  set and executes each frame from it, and the fixed pass sequence, its executor,
  and the parity scaffolding that justified the switch were removed. The switch
  was proven by per-frame comparison of both schedulers on Vulkan and OpenGL
  before removal. Separately, the low frame rate reported against the G-buffer
  turned out not to be the renderer: the game lane paced itself with a sub-frame
  `Sleep()`, which Windows rounds up to its ~15.6 ms timer granularity, and the
  lock-stepped render lane inherited that period and spent a third of every frame
  waiting. Holding 1 ms timer resolution for the run removed the wait. G-buffer
  per-section re-resolution was also memoized. Measured together on the sponza
  fixture, OpenGL, 1094x619: 48 fps and 22.5 ms of render work before, 83.6 fps
  and 11.9 ms after. →
  [R3.4 review](render/.review/R3.4.md),
  [R3.4c journal](../.spec/journal/2026-09-17-render-graph-r3-4c.md),
  [frame loop and lane pacing](engine/PLANS.md)

- **Model-import MI1.6 transactional importer (2026-09-06)** — Asset now
  exposes a standalone `ModelImportService` that runs without AssetManager or
  the engine application. It probes recorded dependencies before Assimp,
  validates native model/material/image products, publishes immutable
  hash-named files with create-if-absent coordination, and commits the source
  root last. Five focused importer tests cover cache hits, stale dependencies,
  rollback, shared products, concurrency, immutable collisions, and path escape
  rejection. →
  [MI1.6 plan](asset/.plan/MI1.6.md),
  [model-import journal](../.spec/journal/model-import.md)

- **Model-import MI1.5 native Material conversion (2026-09-06)** — Added a
  standalone converter for deterministic V2 `.material` bytes, memory image
  decode/encode, content-addressed embedded-image products, packed
  metallic-roughness channel metadata, alpha-mask/blend semantics, and Render
  sampling support. Emissive textures fail precisely until the G-buffer gains
  emissive output; publication remains MI1.6. → [MI1.5 plan](asset/.plan/MI1.5.md)

- **Model-import MI1.4 native Model V1 (2026-09-06)** — Added a canonical
  little-endian, chunked `.model` product with version/features, bounds,
  geometry, ordered typed Material hashes, integrity verification, defensive
  parsing, and a read-only native loader that declares Material dependencies.
  Foreign Assimp loading remains available for the pre-MI1.7 migration path.
  → [MI1.4 plan](asset/.plan/MI1.4.md)

- **Model-import MI1.2 archive core (2026-09-06)** — Asset now owns stable
  SHA-256/source-closure/import-key hashing and canonical product paths, plus a
  SQLite-backed `.archive` repository with schema checks, foreign keys, WAL,
  bounded busy handling, short checked transactions, immutable product metadata,
  and source/product probe diagnostics. Native product serialization remains
  MI1.4–MI1.8. → [Asset roadmap](asset/TODO.md),
  [MI1.2 plan](asset/.plan/MI1.2.md)

- **Model-import MI1.3 pure decoder (2026-09-06)** — Assimp parsing now returns
  an Asset-owned value document with mesh topology, baked transforms, inverse-
  transpose normals, material/image descriptions, embedded bytes, external
  sidecars, and stable source-scoped diagnostics. The legacy loader is only an
  Asset registration adapter; archive publication and native serialization
  remain later MI1 stages. → [MI1.3 plan](asset/.plan/MI1.3.md)

- **Multi-section static-mesh submission (2026-09-06)** — Assimp now preserves
  each imported section's material index, Render caches API-neutral section
  ranges, and scene/shadow recording emits one indexed draw per non-empty
  section on both OpenGL and Vulkan. Triangle metrics now include all sections;
  Gameplay can now provide optional material-asset overrides indexed by section
  material slot, with the source's material asset retained as fallback.

- **Nanosuit render fixture (2026-09-06)** — Added six local Standard PBR
  materials and a camera/light level for the supplied Nanosuit OBJ; bootstrap
  now selects `level/nanosuit.level` as the current startup level.

- **Cornell-box render fixture (2026-09-06)** — Added four local Standard PBR
  material variants and `level/cornell_box.level` for the existing multi-section
  Cornell-box OBJ. The fixture uses the importer’s default material slot at
  index 0, maps the four authored slots explicitly, and includes an interior
  camera plus ceiling point light for renderer validation.

- **Assimp GLTF/GLB static import (2026-09-06)** — Model dispatch now accepts
  `.gltf` and `.glb`; the loader bakes accumulated static node transforms,
  inverse-transpose transforms normals, preserves section/material-slot
  topology, and retains source PBR material and texture-path metadata. Engine
  `.material` assets remain explicit; automatic GLTF material conversion,
  packed ORM channel handling, embedded-image extraction, skins, and animation
  remain follow-up work.

- **Editor translate gizmo first slice (2026-09-06)** — `EditorTransformGizmo`
  is defined under Editor and consumes immutable reflection snapshots. It
  renders screen-space X/Y/Z arrow handles and a center pivot over the selected
  actor, captures axis drags, streams the latest value-only location edit through
  the asynchronous editor bridge, and flushes the final value after pending work
  is consumed. Render exposes only `ProjectScenePoint()` for camera projection;
  camera ownership, gizmo policy, hit testing, and drag state remain separated.

- **Editor selection highlight post-process (2026-09-06)** — selected mesh
  state now reaches Render through copied source flags, the depth-tested G-buffer
  writes a single-channel selection mask, and ToneMap composites a screen-space
  amber outline only into SceneColor, preserving the selected material fill. The Debug Viewer now
  exposes the raw mask, and Vulkan direct G-buffer sampling applies the required
  source-Y correction so the outline stays aligned with SceneHdr. This keeps the
  effect cross-backend and occlusion-correct without a second depth buffer.

- **Output log follow-latest control (2026-09-06)** — the editor log now exposes
  an optional `Follow latest` toggle and a `Latest` jump button, while retaining
  virtualized rendering and snapshot-based log reads.

- **Editor viewport spatial selection foundation (2026-09-06)** — Core Spatial
  now provides reusable ray/AABB intersection, Render exposes the active scene
  camera ray, and Runtime resolves copied viewport-pick requests on the
  Gameplay thread against the nearest visible mesh bounds. Editor left-click
  selects the resolved Actor and logs its generated identity; right-click now
  toggles viewport mouse capture for camera control. Triangle-accurate picking
  remains follow-up work.

- **Gameplay GP8 — light transform alignment (2026-09-05)** — point and spot
  lights now publish world-transform positions, directional and spot lights
  derive direction from the shared `+X`-forward Camera convention, and all
  light transform changes coalesce through `OnTransformChanged()`. Factories
  preserve the existing level position/direction schema at their boundary and
  reject invalid directions. Focused tests cover attachment, world changes,
  coalescing, and conversion failure. This lands before Reflection RF2 so
  lights can reuse the common Transform property family. → [Gameplay roadmap](gameplay/TODO.md),
  [GP8 plan](gameplay/.plan/GP8.md)

- **Third-party debug-symbol packaging (2026-09-05)** — GoogleTest now builds
  from its upstream source submodule through a parent-owned CMake wrapper, so
  each configuration produces matching symbols. The exact miniaudio Debug PDB
  from `D:\library` is packaged beside its imported `.lib`. Release-specific
  miniaudio packaging remains a follow-up.

- **Third-party CMake target boundary (2026-09-05)** — dependency details now
  live in per-library wrappers under `third_party/`, while the central file only
  orchestrates them. Prebuilt libraries are represented as imported targets,
  source/header-only libraries expose namespaced `KP::` targets, and engine
  modules no longer link the transitional `ThirdPartyLib` aggregate. CMake
  configure and C++17 EnTT/Reflection syntax checks pass. The MSVC build remains
  blocked before compilation by the machine's denied Windows SDK probe. →
  [third-party manifest](../third_party/README.md)

- **Runtime Reflection RF1 — contracts and EnTT adapter (2026-09-05)** — a
  dedicated `Reflection` target now owns engine-neutral IDs, scalar/string
  values, immutable descriptors, structured diagnostics, owner-thread object
  references, and catalog/access interfaces. `EnttReflectionRegistry` owns an
  explicit `entt::meta_ctx`; `ReflectionSystem` publishes only after
  transactional registration and deterministic freeze. Duplicate names,
  identifier collisions, read-only properties, conversion failures, setter
  rejection, failed-init rollback, isolated contexts, shutdown, object/type
  validation, numeric boundaries, and owner-thread enforcement are covered by
  six focused tests. MSVC configuration
  succeeds; the target build is blocked before compilation by the machine's
  denied Windows SDK probe, while a MinGW C++17 build and test run pass 6/6.
  → [reflection roadmap](reflection/TODO.md),
  [RF1 plan](reflection/.plan/RF1.md),
  [RF1 journal](../.spec/journal/2026-09-05-runtime-reflection-rf1.md)

- **Runtime Reflection RF2 — Gameplay registration (2026-09-05)** — Reflection
  descriptors now carry validated UI-neutral metadata and the EnTT registrar
  accepts static/free-function adapters. Gameplay owns a `GameplayReflection`
  satellite that registers flat transform, mesh, light, and camera properties;
  Runtime initializes the frozen catalog before presentation and tears it down
  after Gameplay. MinGW C++17 syntax checks and the focused Reflection test
  pass 8/8. The Gameplay and Runtime focused targets are configured, but the
  MSVC build remains blocked before compilation by the denied Windows SDK probe.
  → [reflection roadmap](reflection/TODO.md),
  [RF2 plan](reflection/.plan/RF2.md),
  [RF2 journal](../.spec/journal/2026-09-05-runtime-reflection-rf2.md)

- **Runtime Reflection RF3 — Gameplay editor bridge (2026-09-05)** — Actors now
  assign stable per-instance component IDs; Runtime owns a bounded bridge that
  publishes immutable copied snapshots and applies value-only property edits on
  the game thread with identity/type/access revalidation and readback. The
  bridge-focused MinGW executable passes 12/12. MSVC and Runtime native execution
  remain blocked by the machine's denied Windows SDK probe. →
  [reflection roadmap](reflection/TODO.md),
  [RF3 plan](reflection/.plan/RF3.md),
  [RF3 journal](../.spec/journal/2026-09-05-runtime-reflection-rf3.md)

- **EnTT dependency foundation (2026-09-05)** — the local EnTT 3.16.0 source is
  vendored under `third_party/entt/` with its license and upstream README, and
  exposed through an isolated `EnTT::EnTT` header-only target. EnTT follows
  the engine's C++17 baseline; Gameplay has not
  migrated to ECS or reflection. `EnTTUnitTest` covers registry storage and a
  reflected property read. MSVC configuration succeeds; the target build is
  currently blocked before compilation by the machine's denied Windows SDK
  probe, while a MinGW C++17 syntax check passes. → [gameplay roadmap](gameplay/TODO.md)

- **Gameplay GP7.1 — level asset review risks resolved (2026-09-01)** — the
  Asset-owned V1 `*.level` schema, strict loader, typed dependency requests,
  transactional unregister revalidation, integer `lod_bias`, path-qualified
  diagnostics, and repeated-reference deduplication coverage are complete.
  The rebuilt focused suite passes 14/14 and the full Debug build plus CTest
  pass 197/197. GP7.3–GP7.5 are now complete and GP7 is closed. → [GP7.1 plan](gameplay/.plan/GP7.1.md),
  [GP7 journal](../.spec/journal/2026-09-01-gameplay-level-asset.md)

- **Gameplay GP7.2 — static-mesh level instantiation and rollback (2026-09-01)**
  — Runtime now owns a dormant non-copyable `LevelInstance` that preflights
  Asset dependency indices, maps model geometry to validated mesh/material
  payloads, creates static-mesh Actors in authored order, and retains only
  generational authored-ID mappings. Creation rollback and unload destroy in
  reverse order, reclaim immediately, retire copied Render sources, and leave
  Asset residency untouched. Focused RuntimeLevel (6/6) and GameplayWorld
  (19/19) tests, full Debug build, and complete CTest (204/204) pass. Bootstrap
  startup remains unchanged until GP7.4. → [GP7.2 plan](gameplay/.plan/GP7.2.md),
  [GP7 journal](../.spec/journal/2026-09-01-gameplay-level-asset.md)

- **Gameplay GP7.3 — heterogeneous level actors and environment source (2026-09-01)**
  — `LevelInstance` now transactionally creates static meshes, directional/point/spot
  lights, and cameras through a closed typed factory set. A Render-owned,
  single-source environment registry accepts only a texture `AssetID` and IBL
  intensity; Render resolves ready texture data at the frame boundary with
  complete fallback preservation and derived-binding reuse. Environment
  registration is last and unload retires it first. Focused GP7.3 tests pass
  40/40; full Debug build and complete CTest pass 220/220; GraphicsSmoke passes
  on Vulkan and OpenGL; and rebuilt-runtime SceneColor captures were exported
  for both backends under `save/screenshots/validation/`. → [GP7.3 plan](gameplay/.plan/GP7.3.md),
  [GP7 journal](../.spec/journal/2026-09-01-gameplay-level-asset.md)

- **Gameplay GP7.4 — startup-level migration and validation fixtures (2026-09-02)**
  — Bootstrap V2 now selects only `level/pbr_showcase.level`; Asset loads the
  complete level/model/material/shader/texture/environment closure, and Render
  resolves authored materials by dependency identity with Render-owned default
  texture warmup. Runtime commits the level instance and possesses its authored
  preferred camera through a ready/commit-or-abort startup handshake. Legacy
  bootstrap scene plumbing and hard-coded startup Actors are removed. The PBR,
  point-shadow, and spot-shadow fixtures launch and capture on Vulkan/OpenGL.
  Full Debug build and CTest pass 222/222; GraphicsSmoke passes on both APIs.
  → [GP7.4 plan](gameplay/.plan/GP7.4.md),
  [GP7 journal](../.spec/journal/2026-09-01-gameplay-level-asset.md)

- **Gameplay GP7.5 — runtime evidence and handoff (2026-09-02)** — the final
  audit added the missing full load→instantiate→unload→unregister dependency
  contract, rebuilt and passed the complete 229-test suite, passed Vulkan and
  OpenGL GraphicsSmoke, and visually inspected fresh PBR, point-shadow, and
  spot-shadow captures on both backends. Bootstrap was restored to the PBR
  level and GP7 is closed. → [GP7.5 plan](gameplay/.plan/GP7.5.md),
  [GP7 journal](../.spec/journal/2026-09-01-gameplay-level-asset.md)

- **Render R1.1 — characterization and transactional lifecycle (2026-09-01)**
  — `RenderSystem` now accepts an injectable factory for the existing
  `RenderBackend` contract, reports initialization diagnostics, rolls back
  partial initialization, and enforces explicit `Uninitialized`, `Ready`,
  `FrameActive`, and terminal `ShutDown` states. Shutdown is idempotent and
  releases frame/target/pass/resolver state before backend cleanup. The new
  `RenderSystemTest` characterizes current target/pass order, conditional
  SceneColor capture, resize waiting, editor terminal composition, rollback,
  and teardown order. Focused lifecycle/render tests and `RuntimeLib` build
  pass. R1.2 extraction is complete; GP7 has since closed.

- **Render R1.2 — deferred renderer and pass-owned state (2026-09-02)** —
  extracted the concrete `DeferredRenderer`, pass-owned targets/state/handles,
  recording and capture conversion from `RenderSystem`, with transactional
  initialization and ordered cleanup. Review findings for partial resource
  retries, ownership probes, stale facade helpers, and the misleading frame
  result were fixed. Focused tests, full Debug build, 239-test CTest, direct
  Vulkan/OpenGL smoke, and fresh startup-level captures passed. → [R1.2 review](render/.review/R1.2.md), [R1.2 journal](../.spec/journal/2026-09-02-render-system-r1-2.md)

- **Render R1.3 — fixed pass declaration/execution unification (2026-09-02)**
  — one immutable eight-entry typed sequence now drives validation and
  deferred-renderer dispatch through a consuming per-frame cursor. Canonical
  ordinal validation and moved-from cursor tests close the review findings;
  full Debug build, 244-test CTest, dual-backend smoke, and fresh PBR,
  point-shadow, and spot-shadow captures passed. → [R1.3 review](render/.review/R1.3.md),
  [R1.3 journal](../.spec/journal/2026-09-02-render-system-r1-3.md)

- **Render R1.4 — ready asset ingestion and Render bootstrap removal (2026-09-02)**
  — Runtime now validates and publishes a selected-API immutable prepared asset
  catalog before Render initialization. The catalog rejects unready or
  mismatched shader artifacts, invalid program/dependency bindings, and
  ordinally drifted built-in roles; const consumers cannot recover mutable
  payloads. An injectable preparation seam covers both backends and
  transactional missing-dependency, built-in, shader, and environment failures.
  Full Debug build and CTest pass 253/253; six PBR/point/spot startup captures
  pass and were inspected. GraphicsSmoke still reports the strict D5
  cross-backend silhouette comparator difference. → [R1.4 review](render/.review/R1.4.md),
  [R1.4 journal](../.spec/journal/2026-09-02-render-system-r1-4.md)

- **Render R1.5 — facade hardening and R1 closure (2026-09-17)** — the stable
  `RenderSceneCoordinator`, typed Graphics-owned Editor bridge, borrowed target
  view, Runtime failed-begin policy, and transactional Editor initialization
  are landed. The comparator now bounds edge/structural differences and rejects
  translated silhouettes and removed thin features with synthetic probes.
  Focused lifecycle tests, full Debug validation, dual-backend GraphicsSmoke,
  and six inspected captures pass. Native orderly Vulkan/OpenGL application
  close was verified through the real GLFW window-close path; both processes
  exited with no remaining process or stderr output. →
  [R1.5 review](render/.review/R1.5.md),
  [R1.5 implementation journal](../.spec/journal/2026-09-04-render-system-r1-5.md),
  [closeout evidence](../.spec/journal/2026-09-17-render-r1-5-stage6-0-evidence.md)

- **Editor live debug viewer (2026-09-04)** — the Viewport keeps the normal
  Scene Color image at 80% width, while a separate 20%-width Debug Viewer
  window shows a small live preview with a selector for world normal, linear
  depth, base color, material parameters, and spot/point shadow diagnostics.
  Both images preserve aspect ratio. Its title bar provides the standard lock
  control: locked keeps the split layout, unlocked allows moving/resizing.
  Render drives the selected conversion view at the frame boundary and Editor
  borrows its target view; no readback or backend type crosses the seam.
  RenderSystem and Editor lifecycle tests pass, the Debug application builds,
  and the OpenGL startup smoke remains alive.

- **Editor profile metrics (2026-09-05)** — the bottom status bar now reports
  render resolution, submitted G-buffer triangle count, and an optional
  backend GPU-utilization percentage; the old debug-output and shader-count
  readouts were removed. GPU utilization remains `N/A` until a backend supplies
  telemetry through the API-neutral `RenderBackend` capability.

- **Asset loading progress screen LO1–LO3 (2026-09-05)** — Asset observation,
  staged Runtime startup, loading-first Editor presentation, transactional
  workspace promotion, failure handling, and Vulkan/OpenGL validation are
  complete. The loading tree consumes copied Runtime snapshots and transitions
  exactly once to the normal Editor UI without a blank or mixed frame. →
  [asset roadmap](asset/TODO.md), [LO2 plan](asset/.plan/LO2.md),
  [LO3 plan](asset/.plan/LO3.md)

- **Asset AP1.0 startup profiler first slice (2026-09-09)** — the loading tree
  now includes a movable Startup Profiler window. It consumes copied Asset
  observations and reports phase costs, source/decoded bytes, cache-hit
  evidence, per-type totals, and every completed operation in a completion-
  indexed ledger sortable by index/time/source/memory. Durations at or above
  one second use seconds, and sampled peak process memory remains visible. The
  small `level/performance_profile.level` fixture contains the bunny and
  Cerberus; Sponza remains the later stress baseline. →
  [AP1 plan](asset/.plan/AP1.md), [AP1.0 journal](../.spec/journal/2026-09-09-asset-ap1-0.md)

- **AssetTool AT1.0 import attribution (accepted 2026-09-10)** — model imports now
  return and print bounded stage timings, process CPU/peak working-set
  measurements, source/product byte counts, texture binding/cook counts, and
  staging-write amplification. The Debug Sponza run completed at the user-
  observed 1,509.4 seconds. The available baseline evidence is accepted for
  AT1.0; detailed evidence remains in the journal. → [AT1 plan](asset/.plan/AT1.md),
  [AT1.0 journal](../.spec/journal/2026-09-09-assettool-at1-0.md)

- **AssetTool AT1.1 import amplification removal (2026-09-09)** — fresh
  imports now retain only cooked product bytes, move those buffers into the
  publication list, validate newly serialized Model/Texture containers
  structurally without decoding payloads, and stage each product exactly once
  before atomic hard-link publication. The focused 16-test asset suite passes;
  Sponza post-change timing evidence remains open for AT1.6. →
  [AT1 plan](asset/.plan/AT1.md),
  [AT1.1 journal](../.spec/journal/2026-09-09-assettool-at1-1.md)

- **AssetTool AT1.2 unique cook graph (2026-09-09)** — material texture
  conversion now memoizes typed source/semantic/settings jobs, shares packed
  metallic-roughness bindings and equivalent material references, and feeds
  portable/block encoders from one prepared mip chain. Focused AssetTool tests
  pass; a cold Debug Cerberus import measured 15.574 seconds with one decode
  and one preparation for its unique texture job. → [AT1 plan](asset/.plan/AT1.md),
  [AT1.2 journal](../.spec/journal/2026-09-09-assettool-at1-2.md)

- **Asset AP1.1 single-verification native loading (2026-09-09)** — native
  Texture and Model products now compute their content hash and
  digest-with-zeroed-range hash without cloning the product buffer. The loader
  reuses those hashes for archive filename verification and structural decode,
  removing the redundant post-decode hash and `BuildIntegrityInput` allocation
  while preserving malformed, truncated, filename, and embedded-digest
  rejection. → [AP1 plan](asset/.plan/AP1.md),
  [AP1 journal](../.spec/journal/2026-09-09-asset-ap1-0.md#ap11-product-verification)

- **Asset AP1.2 GPU-native texture product slice (2026-09-09)** — native
  Texture V2 now cooks deterministic BC3/BC4/BC5 products by semantic, validates
  block-sized mip payloads, maps them through the common Graphics contract to
  Vulkan/OpenGL compressed uploads, and reports per-format backend capability.
  Portable RGBA products remain available. Material V2 now publishes portable
  and BC alternatives, and Runtime selects exactly one supported profile before
  Asset dependency loading. The Sponza compressed closure and Vulkan/OpenGL
  validation are accepted; BC7/ASTC remain future work. →
  [AP1 plan](asset/.plan/AP1.md),
  [AP1.2 journal](../.spec/journal/2026-09-09-asset-ap1-0.md#ap12-gpu-native-texture-compression)

- **Asset AP1.3 compact native Model profile (2026-09-09)** — native Model V3
  now quantizes positions, octahedrally encodes normal/tangent data, stores
  half UVs and bitangent handedness, uses 16-bit indices when possible, and
  reorders/removes vertices by first use. Runtime decodes into the existing
  CPU mesh ABI; V1/V2 products remain readable. After the bounds-serialization
  fix, the three Sponza products are V3, approximately 45% smaller, decode
  faster, and have no reported Vulkan/OpenGL visual regression. AP1.3 is
  accepted. →
  [AP1 plan](asset/.plan/AP1.md),
  [AP1 journal](../.spec/journal/2026-09-09-asset-ap1-0.md#ap13-acceptance)

- **Runtime shutdown progress presentation (2026-09-09)** — the render-thread
  teardown path now keeps the existing loading panel alive while RuntimeContext
  releases gameplay, level, reflection/scripting, renderer, prepared assets,
  input, and window resources. Each boundary publishes copied progress and a
  stage label before the corresponding release work begins; ImGui is closed
  after the visible early stages and before renderer-bridge destruction.

- **Deferred PBR D6.4 — bounded point-light shadow atlas (2026-09-01)** —
  point shadow intent/handle lifetime, deterministic slot-2 selection, a fixed
  six-face 1536×1024 D32 atlas, deferred point PCF consumption, and point depth
  and visibility diagnostics are implemented. The temporary point-only fixture
  was captured and inspected on Vulkan/OpenGL, then normal bootstrap lighting
  was restored. A one-shot Render profile records per-face/total draws and CPU
  recording time; the fixed D32 target is 6,291,456 bytes and GPU timestamps are
  not available. (Superseded 2026-09-18: per-pass GPU timestamps do reach the
  profiler on both backends — see the GPU pass-timing entry above.) The
  follow-up warm sessions recorded identical six-face work
  on Vulkan/OpenGL (`[2,3,1,0,0,6]`, 12 total draws, 2 empty faces, 6
  candidates; 307/177 µs CPU recording), and stable seam-free visibility
  captures. The fixed atlas remains the baseline; true cube resources are
  closed without implementation until a measured benefit appears. Focused tests,
  full Debug build, complete CTest (188/188),
  dual-backend GraphicsSmoke, and rebuilt-engine captures all pass.

- **Deferred PBR D6.3.1–D6.3.4 — bounded spotlight shadow path (2026-09-01)** —
  spot authoring now carries copied `casts_shadow` intent with private
  generational shadow-handle retirement. Render deterministically selects one
  valid `Spot2D` at slot 1, owns a fixed 1024² sampled D32 target, fits a
  perspective light frustum, and records depth casters through the shared
  shadow pipeline. Directional slot 0 and spot slot 1 coexist in the unchanged
  `LightGpuData` stride; deferred lighting applies independent receiver bias
  and 3×3 PCF. Spot depth/visibility capture semantics and runtime command
  names are wired. Spot depth/visibility captures were exported and inspected
  on Vulkan and OpenGL; visibility shows deterministic occlusion while
  perspective depth is near-white after RGBA8 conversion. Focused translation
  and shader syntax checks pass. The normal MSBuild test rebuild remains blocked
  by the environment's denied Windows SDK probe. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Bootstrap textured PBR scene fixture (2026-08-31)** — the floor now uses
  the oak PBR base-color, normal, roughness, and AO textures. The startup scene
  also includes the Stanford bunny with a quartz material and the teapot with
  a rusted-iron material, plus the Cerberus FBX with its supplied albedo,
  normal, metalness, roughness, and AO maps. This gives the deferred path
  distinct textured material inputs across six render sources. The live
  Vulkan SceneColor capture shows the floor, bunny, teapot, Cerberus, gold
  sphere, and rock rendering together.

- **Deferred PBR D5.7 — environment IBL (2026-08-31)** — the Resource
  pipeline now derives cosine-convolved irradiance, GGX roughness-prefiltered
  radiance, and a BRDF LUT from the Asset-owned RGBA16F HDR panorama; Render
  alone resolves and owns their GPU bindings. The deferred shader keeps visible
  sky radiance separate and applies split-sum diffuse/specular IBL to PBR
  surfaces. A 2D roughness atlas is intentional: current Vulkan common upload
  does not correctly populate cubemap faces/mips. Focused processor/cache tests,
  Debug builds, and dual-backend GraphicsSmoke pass; inspected live Vulkan and
  OpenGL captures show the forest reflected by the gold sphere. Bootstrap's
  optional `environment_intensity` scales material IBL independently of visible
  sky radiance (default `0.25`) to retain directional-shadow contrast. →
  [deferred PBR roadmap](render/deferred_pbr/TODO.md#d57--environment-ibl-landed-2026-08-31)

- **Deferred PBR D5.6 — OpenGL depth-clear state isolation (2026-08-31)** —
  the live OpenGL over-occlusion came from a color-only pipeline leaving
  `GL_DEPTH_WRITEMASK` disabled before the next frame's sampled shadow target
  Clear load-op. `BeginRenderTarget` now enables depth writes for that clear,
  while the subsequently bound pipeline still owns draw state. `GraphicsSmoke`
  primes the stale-state transition as a regression fixture. Full build,
  171/171 tests, direct dual-backend smoke, and inspected live final-color plus
  shadow-visibility captures pass; Vulkan and OpenGL now match. →
  [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D5.5 — HDR environment background (2026-08-31)** — the
  bootstrap scene now preloads `HDR_041_Path.hdr` through Asset. ImageIO emits
  linear RGBA32F for Radiance sources; Asset converts/caps it to 4096-wide
  RGBA16F; Render owns the cached GPU binding and samples the equirectangular
  panorama for clear-depth pixels into `SceneHdr` before the one tone-map pass.
  Vulkan and OpenGL live SceneColor captures both show the forest environment.
  At landing this was background radiance only; D5.7 later added the derived
  irradiance/specular/BRDF IBL path. Full build, 171/171 tests, and direct
  cross-backend GraphicsSmoke pass. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D5.4 — runtime diagnostic capture routing (2026-08-31)** —
  Render now resolves SceneColor directly and conditionally converts linear
  depth, world normal, base color, material parameters, and shadow visibility
  into an owned RGBA8 `CaptureOutput` before backend readback. Requests enqueue
  only after the relevant frame work is recorded; Runtime exposes all six
  semantic names and `--graphics-api vulkan|opengl`. Both APIs produced all six
  live PNGs with upright G-buffer/depth views. The new evidence also isolates a
  remaining runtime-only OpenGL shadow regression: its live shadow view is
  fully occluded although the isolated cross-backend D5 smoke remains correct.
  D5 therefore stays open for comparable live final-color proof; HDR/EXR
  capture remains deferred. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Gameplay GP6.1 — camera data and source contract (2026-08-30)** —
  `CameraComponent` is a transform/lens component with validated perspective
  and orthographic values plus cached world-space basis vectors. It publishes
  copied camera values through a generational `CameraSourceRegistry`; Render
  selects one enabled source by priority and applies it to its private
  `RenderCamera` before culling, shadow fitting, and deferred lighting. The
  GameplayWorld injects the non-owning sink, shutdown clears it safely, and no
  Gameplay type owns matrices, GPU handles, or backend objects. Gameplay and
  Render contract tests pass. Local controller/input traversal is recorded in
  the GP6.2 entry below.

- **Gameplay GP6.2 — local camera traversal (2026-08-30)** — `GameplayWorld`
  now owns one local `PlayerController`; runtime startup creates and possesses
  an active root free camera under the `Gameplay` input context. Keyboard and
  mouse callbacks enqueue copied logical camera actions into a mutex-protected
  frame snapshot, which the game-thread controller consumes for basis-relative
  movement, raw mouse look, pitch/yaw limits, and FOV zoom. Input and Gameplay
  unit tests pass; GP6.3 extends this path with gamepad samples and render smoke
  proof.

- **Gameplay GP6.3 — controller/gamepad expansion and proof (2026-08-30)** —
  Window/GLFW now emits copied platform-neutral gamepad samples once per poll;
  InputSystem selects one active pad, translates sticks/triggers/buttons, and
  applies radial dead-zone, inversion, and sensitivity processing. The local
  PlayerController consumes those logical values on the game thread, including
  disconnect release/zero transitions; InputContext binding lookup/unbind is
  protected across callback and teardown access. Gameplay remains free of GLFW,
  native controller, matrix, GPU, and backend types. `GameplayUnitTest` and
  `InputSystemTest` cover the handoff, dead-zone policy, disconnect behavior,
  stale possession, pitch limits, and unbind. `GraphicsSmoke` drives
  deterministic keyboard/mouse traversal through the camera-source boundary
  and passes on Vulkan and OpenGL.

- **Gameplay GP6.4 — editor viewport camera capture (2026-08-30)** — the scene
  viewport toggles a platform-neutral mouse-capture mode: the first left click
  over the scene hides the cursor and enables camera control, and the next left
  click releases capture and stops camera input. The editor sends only an
  `ISceneCameraControlSink` notification; `RuntimeContext` applies the atomic
  request on the game thread before `GameplayWorld::Tick`. Cursor tracking is
  reset at mode changes, and controller-gating coverage verifies no movement,
  look, or zoom occurs while released. Active input-context processing is also
  gated immediately, preventing stale cursor/key/gamepad actions during a fast
  capture transition.

- **Deferred PBR D5.3 — directional shadow consumption (2026-08-30)** — the
  scheduled `Directional2D` job now promotes only its matching light/shadow
  identities into the GPU frame record. Deferred lighting binds the sampled
  D32 target, frame-local light matrix, clamp sampler, and bias/texel constants,
  then applies 3x3 PCF to direct Cook-Torrance light. Its fixed first fit
  follows the active camera's forward scene focus. Vulkan G-buffer/shadow
  producers now translate shared engine clip depth to Vulkan's range; deferred
  reconstruction handles the backend viewport orientation. The smoke scene
  includes a floor receiver, and Vulkan/OpenGL pass with visually matching cast
  shadows. Portable raster depth bias and explicit shadow capture routing stay
  deferred. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D5.2 — directional Cook-Torrance lighting (2026-08-30)** —
  `DeferredLightingPass` now samples the three G-buffer attachments plus D32,
  reconstructs world position with backend-correct NDC depth, consumes the
  versioned frame-light UBO, and evaluates directional GGX/Smith/Schlick into
  RGBA16F `SceneHdr` before tone mapping. Exact std140 size/offset assertions
  lock the CPU/shader ABI; point/spot contribution remains a later slice and
  D5.3 now consumes the directional shadow fields. D5.2.2 moved Y-origin
  normalization from the shared perspective matrix to Vulkan's negative-height
  viewport and normalized OpenGL capture rows. Both APIs now cull the interior
  and render matching exterior/final-lighting captures, providing a valid D5.3
  baseline. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D4 — directional shadow depth family (2026-08-30)** —
  `casts_shadow` remains authored Gameplay state while `LightSourceRegistry`
  resolves it to a render-private `ShadowHandle`. `RenderSystem` schedules one
  enabled `Directional2D` job from the immutable light snapshot and records it
  first into a fixed 2048² sampled D32 target using camera-centred orthographic
  light constants and `visible && casts_shadow && opaque && ready` casters.
  The generic depth pipeline consumes only frame-local view/projection and
  model bindings; neither Asset nor Gameplay sees a target, descriptor, or
  native API value. Missing jobs leave the clear-depth map; the existing
  SceneColor debug conversion samples it as a fourth panel. `GraphicsSmoke`
  now validates real depth write → sampled read → capture/resize/teardown on
  Vulkan and OpenGL. Portable depth bias and final shadow-factor evaluation
  remain D5. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D3 — Material Asset V2 + opaque PBR G-buffer (2026-08-29)** —
  material assets version to 2 (`kMaterialVersion = 2`, V1 unlit still loads,
  `standard_pbr` rejected in V1, version 3 rejected); the render resolver
  builds a canonical 10-param `StandardPbr` template (base_color vec4@0,
  metallic f@16, roughness f@20, occlusion f@24, emissive vec4@32; samplers at
  bindings 2/5/6/7/8, binding 4 reserved for D5) with per-texture color-space
  intent (`Srgb`/`Linear`, typed texture cache key `{AssetID, color_space}`),
  texture-wins-over-scalar normalization, and two new 1×1 default PNGs
  (`default_white`, `default_flat_normal`). StandardPbr asset loading now
  rejects unknown semantics, type mismatches, non-finite values, and invalid
  numeric ranges. Tangent audit landed: the canonical
  5-attribute layout (pos/normal/uv/tangent/bitangent, 56-byte `data::Vertex`,
  Assimp `CalcTangentSpace`), world TBN `transpose(inverse(mat3(model)))` with
  `mat3(T,B,N)` and `rgb*2-1` decode, with pre-normalization zero guards and
  fragment-stage TBN orthonormalization. The
  G-buffer target is 3-color + D32 — albedo RGBA8_UNORM (linear, {0,0,0,0}),
  normal RGBA16F (raw world-space, {0,0,1,0}), material RGBA8_UNORM (metallic
  R/roughness G/occlusion B, {0,1,1,0}), D32 clear 1.0. `MaterialPass::{Scene,
  ShadowDepth, GBuffer}` threads through pipelines/bindings/proxies/draw lists;
  `RenderSystem` schedules `GBufferPass` (opaque draw lists) →
  `GBufferDebugViewPass` (fullscreen three-panel albedo/normal/material inspection into SceneColor) →
  `EditorCompositePass`, replacing the unlit `ScenePass` (unlit stays green in
  smoke). `GraphicsSmoke` proves the full V2 path on both APIs — real
  `rock_pbr.material` → GBuffer pipeline → write → composite →
  `save/screenshots/validation/graphics-smoke-d3-{vulkan,opengl}.png` with the
  rock framed (camera near=1/far=2000) and non-uniform verified pixels. 148/148
  tests. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Bootstrap brick surface scene fixture (2026-08-29)** — the bootstrap scene
  now accepts additional mesh/material objects with position, rotation, and
  scale, while preserving the existing primary scene entry. The live scene
  adds the supplied brick-textured `floor.obj` beneath the rock through a
  StandardPbr material; the runtime still only publishes ordinary Gameplay
  static-mesh actors and does not implement shadow rendering. Bootstrap and
  cross-backend smoke validation pass.

- **Deferred PBR D2 — attachment-capable common graphics contract
  (2026-08-29)** — the common RHI now describes multiple named color
  attachments, optional/opt-in-sampled depth, depth-only targets, and
  deterministic target↔pipeline format compatibility. D2 is explicitly
  single-sample until a real multisample/resolve contract exists.
  `RenderTargetDesc` = `std::vector<RenderTargetColorAttachment>` + optional
  `RenderTargetDepthAttachment` (load/store/clear, `shader_readable`);
  `PipelineDesc` semantics relax to empty-color = depth-only and UNKNOW-depth =
  no depth, with the Vulkan auto-fill removed. Both backends translate N
  attachments (Vulkan dynamic rendering `colorAttachmentCount=N`; OpenGL
  `glNamedFramebufferTexture(GL_COLOR_ATTACHMENT0+i)` + `glDrawBuffers` /
  `glDrawBuffer(GL_NONE)`) and now derive depth test/write from the pipeline's
  depth format (no-depth pipelines no longer discard fragments). `RenderBackend`
  exposes per-attachment color/depth accessors without leaking native handles;
  sampled depth requires an explicit opt-in accessor and sample-usage validation.
  Render's `RendererFrameTargets` rebuilds the named `SceneColor` target for one
  extent/format policy (`RebuildForExtent` waits idle, `Cleanup` releases) and
  `RenderSystem` runs init/capture/extent/pass/shutdown through it. `GraphicsSmoke`
  proves multi-attachment (RGBA8+RGBA16F+D32) → sampled readback → depth-only
  lifecycle on Vulkan and OpenGL. Its temporary fullscreen `cull_mode = NONE`
  workaround was retired by D5.2.2 after projection/viewport winding was fixed.
  144/144 tests, engine boots with the migrated viewport. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Deferred PBR D1.4 — frame lighting ABI (2026-08-29)** — Render packs its
  immutable `LightWorld` snapshot into a bounded version-1 `LightGpuData` UBO
  for every active frame. The 64-record ABI carries directional, point, and
  spot payloads plus enabled/layer data; unscheduled shadows deliberately
  encode as `Unshadowed`. It reserves common set 0/binding 4 for the future
  deferred-lighting pipeline without changing the current unlit descriptor
  layout. Runtime also composes the first default directional `LightActor`
  beside its bootstrap mesh actor. → [deferred PBR roadmap](render/deferred_pbr/TODO.md)

- **Backend-owned command recording (2026-08-29)** — `RenderBackend` remains
  the backend/frame scheduler and resource-service façade, while both backends
  now own a short-lived per-active-frame `CommandRecorder`: the existing
  `VulkanCommandRecorder` and new `OpenglCommandRecorder`. The OpenGL encoder
  borrows only target, pipeline, mesh, descriptor, uniform-upload, and
  bindless services; it does not receive an `OpenglBackend` back pointer.
  Recorder-local target/binding state is invalidated before presentation and
  teardown. → [ownership plan](graphics/command_recording_ownership_plan.md)

- **Command system C0 (2026-08-29)** — added the standalone `RuntimeCommand`
  target with API-neutral structured command types, metadata/schema, origin and
  execution-lane vocabulary, deterministic listing, structured execution, and
  move-only registration tokens. It has no Editor, ImGui, Lua, Render, or
  Graphics dependency; user `~`, agent/headless, and Lua entry points remain
  later frontend work. → [command system plan](command/command_system.md)

- **Command system C1 (2026-08-29)** — the registry now reports duplicate
  providers, exposes built-in `help` and `commands.list`, supports deterministic
  descriptor enumeration, and has explicit shutdown semantics that clear
  registrations and reject future work. Pending domain operations remain owned
  by their handlers. → [command system plan](command/command_system.md)

- **Command system C2 (2026-08-29)** — added the standalone typed parser and
  schema validator for boolean, signed/unsigned integer, float, string, and
  enum values. Text and structured calls now share defaults, required/enum
  validation, stable diagnostics, formatted help, and deterministic completion;
  invalid calls are rejected before handlers run. → [command system plan](command/command_system.md)

- **Command system C3 (2026-08-29)** — command descriptors now declare an
  execution lane, wrong-lane render/async calls are rejected, and Game-lane
  calls from other callers enter a Runtime-owned FIFO. Deferred calls receive
  request IDs with exactly-once callbacks and pollable terminal results;
  development/editor/origin/mutating/destructive policies are enforced, and
  shutdown completes queued requests as `Shutdown`. → [command system plan](command/command_system.md)

- **Command system C4 (2026-08-29)** — Runtime registers
  `render.screenshot` through a separate screenshot command provider. The
  provider runs through the Runtime game-thread queue, keeps path validation and
  PNG export in `RuntimeScreenshotService`, and translates final capture/export
  state into structured command data. Agent/test callers can use the registry
  without Editor, ImGui, or direct Render/Graphics access; shader reload,
  and debug-view commands remain deferred until their services are real.
  → [command system plan](command/command_system.md)

- **Performance stats command provider (2026-09-08)** — Runtime now registers
  `stats.gpu`, `stats.cpu`, and combined `stats` after scene startup. Each reads
  a Render-published completed-frame snapshot, accepts an explicit `--json`
  text flag (or structured `json: true`), and returns the stable
  `kimpeanut.profiler.v1` fields through the existing JSON-lines transport.
  The small `performance_profile.level` fixture uses the HDR environment and
  existing Stanford bunny model for repeatable command validation. → [built-in
  command catalogue](command/built_in_commands.md)

- **Command system C5 (2026-08-29)** — Runtime now binds WindowSystem key,
  mouse, cursor, and scroll dispatchers into InputSystem. Editor owns a
  detachable ImGui command console toggled by `~`; it uses the Runtime text
  adapter, bounded de-duplicated history, prefix/schema completion, and
  structured pending/final result display. The console is only a frontend:
  command handlers remain in Runtime providers and its input listener is
  removed before Runtime shutdown. → [command system plan](command/command_system.md)

- **Command-system lifecycle hardening (2026-08-29)** — queued Game-lane
  requests now retain and verify their original registration identity, so a
  provider replacement cannot receive stale work. `Pending` requires a
  registry completion sink, shutdown terminally completes every outstanding
  registry request, and the screenshot adapter retains shared service ownership
  for accepted dispatch. → [command system plan](command/command_system.md)

- **Command system C6 foundation (2026-08-29)** — RuntimeCommand now exposes
  the Editor-free `CommandAgentEndpoint` with typed discovery/execution,
  polling, caller-driven cancellation, and JSON-lines transport. The
  `KimPeanutCommand` headless harness hosts built-ins without ImGui; a future
  Runtime-only bootstrap must register graphics-native commands for headless
  capture. → [command system plan](command/command_system.md)

- **Command system C6.1 (2026-08-29)** — Engine now optionally owns a
  loopback-only JSON-lines transport, enabled with `--agent-port <port>`. Its
  dedicated worker transfers bounded requests/responses only; `Engine::GameTick`
  executes commands through the existing Agent endpoint and registry. Startup,
  local-user limits, and teardown are documented, with an automated live-socket
  GameTick-handoff test. A live `render.screenshot` smoke run returned and
  visually verified the active-frame PNG. → [command transport](command/agent_transport.md)

- **Runtime startup-level selector (2026-09-02)** — the executable now has a
  tested `--startup-level level/<fixture>.level` override with strict Asset-path
  validation, duplicate/unknown/missing-option rejection, CLI-over-Bootstrap
  precedence, and no Bootstrap-file mutation. The selector composes with
  `--graphics-api` and `--agent-port`, so agents can launch a chosen fixture and
  use the existing `render.screenshot` transport workflow. → [startup-level
  override plan](gameplay/.plan/STARTUP_LEVEL_OVERRIDE.md), [agent transport](command/agent_transport.md)

- **Command system C7 (2026-08-29)** — `Script` now owns
  `LuaCommandBridge`, which exposes `engine.command.list/help/execute/poll/cancel`
  on the Game/Lua thread. It validates Lua tables through the shared registry,
  enforces `LuaAllowed`/capabilities, removes closures before VM shutdown, and
  leaves `RuntimeCommand` Lua-free. Lua unit tests cover pending screenshot
  completion and shutdown cancellation. → [command usage](command/usage.md)

- **Final engine-window capture (2026-09-04)** — Full-window capture now uses
  `window.screenshot` (formerly `capture.screenshot view=engine_window`) and completes at the final presentation
  boundary (before OpenGL swap, after Vulkan present) on the
  render thread. Window owns the Win32 client-area capture, including the
  Editor/ImGui composite, while diagnostic views retain the existing GPU
  readback path. → [render usage](render/usage.md)

- **Render capture service contract (C1, 2026-08-28)** — Render now exposes a
  callback-only `IRenderCaptureService` returning owned CPU image values, while
  private `RenderCaptureService` accepts one pending SceneColor request,
  reports reserved debug views as `Unavailable`, and cancels pending work on
  render shutdown. `RenderSystem` owns only the service lifetime; RuntimeContext
  forwards the borrowed service interface. Actual GPU readback remains C2/C3.
  → [capture plans](render/render_capture/PLANS.md)

- **ImageIO codec boundary (C1.4, 2026-08-28)** — the ImageIO Runtime target
  owns normalized RGBA8 CPU image decode and lossless PNG encoding behind one
  stb implementation boundary. Asset calls ImageIO directly, then retains
  texture identity and sRGB format policy; future screenshot export consumes
  the PNG writer without depending on Asset or Render. `ImageIOUnitTest`
  covers buffer validation and a lossless round trip. → [ImageIO module](image_io/image_io_module.md)

- **Runtime screenshot export (C1.5, 2026-08-28)** — `RuntimeScreenshotService`
  composes Render's owned-pixel callback with ImageIO PNG export. It owns UTC
  default names under `save/screenshots/`, restricts explicit outputs to the
  validation directory, and reports file-export completion separately from
  Render. GPU SceneColor capture is still C3 work.

- **Common render-target readback contract (C2, 2026-08-28)** — Graphics owns
  the validated CPU RGBA8 `CapturedImage`, opaque render-target readback
  request/result callbacks, and legal queued/submitted/terminal state
  transitions. It exposes no native image, staging memory, or request handle.
  Vulkan/OpenGL integration is deferred to C3.

- **SceneColor readback on both APIs (C3, 2026-08-28; ownership split
  2026-08-29)** — each backend owns a private service that implements the
  common `IRenderTargetReadback` contract and exposes only its borrowed
  interface. `VulkanRenderTargetReadback` owns image layouts, staging buffers,
  mapped-memory lifetime, pending requests, and callbacks (copy recorded
  pre-submit, collected after the matching frame fence, cancelled before
  resize/shutdown destruction); `OpenglRenderTargetReadback` owns the
  equivalent request/callback state and performs a synchronous
  `glGetTextureSubImage` read at the next frame boundary. `GraphicsSmoke` now requests a
  post-resize SceneColor capture on each API, drains frames until the
  completion callback, and validates the owned RGBA8 image metadata and
  non-uniform pixels; it passes on Vulkan and OpenGL. Visual PNG smoke
  evidence is C4 (below).

- **Runtime PNG export + visual smoke evidence (C4, 2026-08-28)** —
  `GraphicsSmoke` requests the post-resize SceneColor screenshot through
  `RuntimeScreenshotService::RequestScreenshot` with an explicit
  `save/screenshots/validation/graphics-smoke-<api>.png` path, pumps frames
  until the export callback, and validates the written PNG on disk: signature,
  IHDR extent, a decode round trip, and non-uniform pixels. The generated
  `save/` tree is git-ignored. Both backends produce a visually inspectable
  1600x1024 SceneColor PNG and the smoke target fails if capture cannot
  complete.

- **Editor render-capture command (2026-08-28)** — `EditorUI` adds a
  `Tool > Capture Screenshot` menu item bound to `RuntimeScreenshotService`
  (built from `RenderSystem::GetRenderCaptureService`, which targets the scene
  render target). Clicking saves a UTC-named PNG under `save/screenshots/`
  through the runtime export path; success/failure is reported to the editor
  log. `MenuItem` gained an `on_click` command binding (items previously had
  no event binding).

- **Asset module** — two-tier ownership (unique_ptr wrappers, ref-counted payloads), thread-safe (load → state mutex order), content-addressed `path_index`. Refactor complete. → [asset_module.md](asset/asset_module.md)
- **Shader identity + artifact pipeline** — `ShaderProgramLoader` (`.shader` meta → per-stage `ShaderResource`), `ShaderProcessor` + `SPIRVCompiler` (GLSL → SPIR-V, content-addressed cache), `PreprocessOperation` (GLSL → preprocessed source, no cache). Per-API artifact via `ShaderProcessor::keep_source_` → `ShaderData` `byte_code` (Vulkan) or `source` (OpenGL). Wired end-to-end by the asset example; the render module is not — see below.
- **RHI** — Vulkan + OpenGL backends behind `RenderBackend::CreateGraphicsBackEnd`; cross-API handles, `PipelineDesc`, `TextureManager`/`MeshManager`/`SamplerManager`. → [graphics_module.md](graphics/graphics_module.md)
- **Editor UI build boundary (2026-08-26)** — `EditorLib` is now the backend-agnostic editor-tool layer, while `EditorUILib` owns ImGui, GLFW WSI, and the OpenGL/Vulkan ImGui renderers. VulkanSDK, glad, and ImGui are private `EditorUILib` dependencies; the Vulkan bridge remains confined to that module. → [editor module](editor/editor_module.md)
- **Graphics build encapsulation (2026-08-26)** — `Graphics` now keeps its
  backend include root plus `glad`, GLFW, and `VulkanSDK` private; consumers no
  longer inherit native SDK include/link requirements. `USE_OPENGL` and
  `USE_VULKAN` select source lists and factory availability; an OpenGL-only
  `Graphics` build succeeds. `EditorUILib`'s deliberate Vulkan ImGui bridge
  links Vulkan directly. → [graphics module](graphics/graphics_module.md)
- **Common graphics capabilities (2026-08-26)** — `RenderBackend` publishes
  immutable, common-RHI `GraphicsCapabilities` after initialization. Vulkan
  and OpenGL expose their sampled-texture-stage limit without leaking native
  properties; bindless textures deliberately report unavailable until one
  common resource-table contract enables them. → [graphics module](graphics/graphics_module.md)
- **Vulkan bindless sampled-texture table (B2, 2026-08-27)** — Vulkan now
  enables only the descriptor-indexing subset required by the common V1 table,
  when available. Graphics privately owns per-frame descriptor sets, deferred
  slot/resource retirement by completed submission serial, and global set-1
  binding; unsupported devices retain the ordinary bound-resource path. The
  smoke test exercised allocation, frame-boundary update, binding, retirement,
  and Vulkan/OpenGL fallback. → [graphics module](graphics/graphics_module.md)
- **OpenGL bindless sampled-texture table (B3, 2026-08-27)** — OpenGL now
  enables the V1 table only with `GL_ARB_bindless_texture` plus GPU 64-bit
  shader support. The backend owns resident handles in a private SSBO and uses
  a frame fence for deferred non-residency/reuse; unsupported drivers retain
  ordinary texture-unit bindings. → [graphics module](graphics/graphics_module.md)
- **Bindless material adoption (B4, 2026-08-27)** — Material templates can
  opt a compatible shader into the V1 texture-table convention. The resolver
  owns per-instance common slots and falls back atomically to ordinary bindings
  on unavailable capability or allocation failure; `FrameContext` supplies
  the table indices in its material UBO prefix. → [graphics module](graphics/graphics_module.md)
- **Bindless validation and rollout evidence (B5, 2026-08-27)** — The shader
  processor selects target-specific bindless declarations without exposing
  native APIs above Graphics; templates can select a bindless program while
  retaining their ordinary fallback program. `GraphicsSmoke` renders two
  textures through both bindless and bound material variants on Vulkan and
  OpenGL, asserting mode selection and slot coverage. → [graphics module](graphics/graphics_module.md)
- **Runtime bindless selection (2026-08-27)** — The bootstrap scene uses one
  shader-program asset containing ordinary and bindless compile variants.
  Render selects the bindless material path strictly from effective backend
  capability, retaining bound materials as the fallback. → [graphics module](graphics/graphics_module.md)
- **RHI shader/pipeline seam (2026-08-15–20)** — shaders reach the backends as `data::ShaderData`: `PipelineDesc` holds `data::ShaderData*` directly (no `graphics::Shader` wrapper — `Shader`/`ResourceShader`/`ShaderLoader` retired); `CreatePipelineResource(PipelineDesc)` bakes caller-built descriptions into independently destroyable `PipelineHandle`s, while `RenderBackend::Initialize(WindowHandle)` only creates backend/frame state. The path-keyed `ShaderManager` (+ `shader_factory`, `vulkan_shader`, `opengl_shader`) is **retired and deleted**. The `rhi_example` creates two pipeline handles after runtime shader baking. The build-time `glslc` step and the `ShaderModule` seam landed retired 2026-08-16 ([TODO](graphics/TODO.md)). → [vulkanbackend.md](graphics/vulkanbackend.md)
- **Render-owned pipeline warmup (Phase 2 slice, 2026-08-20)** — `RenderSystem` now owns `RenderBackend`, initializes it with the runtime window/resize dispatcher, drives `BeginFrame`/`EndFrame`, and owns a fixed-default pipeline builder/cache. Bootstrap shader programs flow `LoadSync` → `ProcessShader` → `BuildDefaultPipelineDesc` → `CreatePipelineResource`; the cache keys packed program `AssetID`s and retains `PipelineHandle`s until render shutdown. Material-driven states and API-neutral recording remain next. → [render overview](render/overview.md)
- **Static GPU-resource ownership (Phase 3.1, 2026-08-20)** — `RenderBackend` now exposes common mesh/texture/sampler create/destroy APIs; its private managers and Vulkan/OpenGL upload details remain hidden. `RenderSystem` caches handles for queued mesh, model, and texture assets; each `RenderCacheEntry` exposes one type-safe result variant rather than a loose collection of optional handles. `RenderScene` accepts borrowed static resource handles and no longer loads assets, uploads GPU data, or destroys those resources. Vulkan descriptor/command code remains in the scene until Phases 3.2–3.3. → [TODO.md](graphics/TODO.md)
- **Vulkan upload service extraction (Phase 6.3, 2026-08-24)** — `VulkanUploadContext` now owns synchronous staging-buffer creation, one-shot command recording, queue submission/wait, and staging release for buffer and texture uploads. `VulkanBufferManager`/`VulkanMemoryManager` remain the sole allocation owners; the common RHI surface is unchanged. → [TODO.md](graphics/TODO.md)
- **Vulkan editor presentation bridge (Phase 6.4, 2026-08-24)** — `VulkanEditorBridge` now owns only the frame-scoped external ImGui pass: swapchain UI transitions, dynamic-rendering begin/end, and present-layout fallback. `EditorImguiVulkanRenderer` receives initialization data and records via that bridge without calling `VulkanBackend` or retrieving general Vulkan resources; backend ownership of device/swapchain/frame submission is unchanged. → [TODO.md](graphics/TODO.md)
- **Vulkan native escape hatches closed (Phase 6.5, 2026-08-24)** — `VulkanBackend` no longer publishes contexts, queues, pipeline resources, managers, or native command buffers. Vulkan mesh/texture adapters receive direct private buffer-upload/image-memory services through `VulkanContext`; render code remains Vulkan-free and editor Vulkan is confined to the approved ImGui bridge. `GraphicsSmoke` passes Vulkan/OpenGL rendering, resize, and shutdown. → [TODO.md](graphics/TODO.md)
- **Render explicit pass scheduling (Render Phase 1, 2026-08-24)** — `RenderSystem` now owns a validated `ScenePass` → terminal `EditorCompositePass` schedule. The logical `SceneColor` write/read dependency is render-owned and RHI-free; the engine supplies the immediate ImGui callback after input polling, preserving the Render → Graphics dependency direction. `RenderPassScheduleTest` covers accepted ordering and invalid dependency/terminal cases; `GraphicsSmoke` remains green on Vulkan and OpenGL. → [render overview](render/overview.md)
- **Common resource bindings (Phase 3.2, 2026-08-20)** — `RenderScene` now describes its two uniform buffers and sampled texture through handle-only `ResourceBindingSetDesc`s. `DescriptorSetHandle` hides the native implementation: Vulkan privately allocates/updates/binds descriptor pools/sets through `VulkanDescriptorSetManager`; OpenGL stores equivalent binding state. Raw pipeline/mesh draw commands remain Phase 3.3. → [TODO.md](graphics/TODO.md)
- **Minimal cross-API command recorder (Phase 3.3, 2026-08-20)** — `CommandRecorder` exposes pipeline/mesh/resource binding, viewport/scissor, and indexed draw intents during an active frame. Vulkan emits native `vkCmd*`; OpenGL emits equivalent state/draw calls. `RenderScene::Record` now depends only on common handles and the recorder; no Vulkan types or native commands remain in the scene. Phase 3.4 next introduces `FrameContext` for per-frame transient UBO and binding-set lifetime. → [TODO.md](graphics/TODO.md)
- **Frame contexts for transient render data (Phase 3.4, 2026-08-20)** — `RenderSystem` owns one `FrameContext` per backend frame slot and schedules registered scenes inside `BeginFrame`/`EndFrame`. A context owns a 64 KiB aligned uniform arena plus frame-local descriptor sets, recycling both only after the backend waits for that slot’s prior GPU work. `RenderScene` now owns only logical camera/renderable/material state and static RHI handles; UBO ranges and binding sets exist only during its supplied frame context. → [TODO.md](graphics/TODO.md)
- **OpenGL legacy demo ownership removed (Phase 4.1, 2026-08-20)** — `OpenglBackend` no longer loads assets, uses hard-coded demo paths, creates demo UBOs/descriptors, or animates camera/object state. It retains only RHI resource management and `CommandRecorder` translation. → [TODO.md](graphics/TODO.md)
- **OpenGL common execution path (Phase 4.2, 2026-08-20)** — the standalone graphics example creates the same caller-owned `RenderScene`, static resources, and `FrameContext` workflow for Vulkan and OpenGL. `OpenglBackend` validates caller-provided pipeline/resource bindings and translates them through its common command recorder path; API-only differences remain internal. → [TODO.md](graphics/TODO.md)
- **Vulkan/OpenGL parity smoke (Phase 4.3, 2026-08-20)** — the `GraphicsSmoke` executable runs the shared one-object scene for three frames on each API, dispatches a resize event on frame two, exercises Vulkan frame-slot reuse, and completes frame/static/backend/window shutdown with exit code zero. It verifies the no-crash contract, not pixel output. → [TODO.md](graphics/TODO.md)
- **Scene render target + editor viewport (2026-08-21)** — `RenderSystem` owns a render-level `RenderTarget`, backed by API-private offscreen color/depth textures through `RenderBackend`, and brackets every registered scene with `BeginRenderTarget`/`EndRenderTarget`. `RenderTargetView` provides a borrowed, non-owning presentation token for the color attachment; `EditorViewportComponent` consumes it through the `IEditorImguiRenderer` seam. OpenGL displays the texture through `ImGui::Image`; Vulkan presentation still needs its ImGui descriptor bridge. The final swapchain composite remains next. `GraphicsSmoke` exercises target recording on both APIs. → [render overview](render/overview.md)
- **Bootstrap sphere scene (2026-08-21)** — `config/bootstrap.json` explicitly names `simple_triangle.shader`, `model/sphere/sphere.obj`, and `texture/wallpaper.jpg` as its startup scene. The engine passes this policy to `RenderSystem`, which owns and registers a `RenderScene` after those cached pipeline/mesh/material resources are ready. The editor viewport now has a real OpenGL scene to present. → [render overview](render/overview.md)
- **Extensible render initialization (2026-08-20)** — `RenderSystemInitInfo` and `RenderSceneInitInfo` replace positional initialization arguments. Scene static resources are grouped as `RenderSceneResources`; the scene initialization path is API-neutral. → [render overview](render/overview.md)
- **`VulkanDevice` extracted (Phase 1 of the Vulkan decoupling, 2026-08-15)** — landed as a **reconstruction**, not a move: the fused ~2,100-line backend was archived whole to [`backend/vulkan/deprecated/`](graphics/vulkanbackend.md) (git rename, history preserved) and a fresh backend was written that reuses the managers. New `vulkan_device.h/.cpp`: `VulkanDevice` owns instance/debug-messenger/surface/physical/logical device + the three queues + the extension/layer/suitability queries + `QueueFamilyIndices`/`SwapchainSupportDetail`/`RateDeviceSuitability`. The backend holds `std::unique_ptr<VulkanDevice>`, delegates `Initialize(window_)`/`Destroy()`, reads handles via accessors, and fills `context_` from it; `msaa_sampe_count_` is computed in the backend after device init. Dead weight dropped in the rewrite: `VK_CHECK`, the commented-out renderpass/framebuffer + multi-submit blocks. Build green, 86/86 tests. Demo window not re-run (headless) — verify the triangle still draws. → [vulkanbackend.md](graphics/vulkanbackend.md)
- **`VulkanSwapchain` extracted (Phase 2 of the Vulkan decoupling, 2026-08-15)** — a direct move, not another reconstruction (the Phase-1 backend was already clean). New `vulkan_swapchain.h/.cpp`: `VulkanSwapchain` owns the swapchain, its image views, the chosen extent/format and the resize flag (`MarkResized`/`ClearResized`/`HasResized`), with `GetImage(i)`/`GetImageView(i)`/`GetImageCount()`/`GetExtent()`/`GetImageFormat()` accessors. Moved in: `CreateSwapchain`/`CreateSwapchainImageViews` (now `Initialize` + private helpers), the three `Choose*` helpers, and `GetMaxUsableSampleCount`. The backend holds `std::unique_ptr<VulkanSwapchain>` and delegates; `RecreateSwapchain` thins to `DestroyAttachmentResources()` (depth/color textures stay backend-owned) + `swapchain_->Recreate(width_, height_)` + recreate attachments; `CleanupSwapchain` thins to the same texture destroy + `swapchain_->Cleanup()`; `FramebufferResizeCallback` delegates to `swapchain_->MarkResized()`. Build green, 86/86 tests. Demo window not re-run (headless) — verify the triangle still draws and still resizes. → [vulkanbackend.md](graphics/vulkanbackend.md)
- **`VulkanFrameContext` extracted (Phase 3; current shape 2026-08-24)** — `VulkanFrameContext` owns graphics/transfer command pools, per-frame scene command buffers, semaphores/fences, in-flight indexing, sync2 image transitions, and wait/acquire/reset/submit/present plumbing. Phase 6.3 moved one-shot allocation/submit/wait into `VulkanUploadContext`; Phase 6.4 deleted unused UI command buffers and delegates the external ImGui pass to `VulkanEditorBridge`. It still rebuilds frame × image-count render-finished semaphores after swapchain recreation. → [vulkanbackend.md](graphics/vulkanbackend.md)
- **Scene recording extracted (Phase 4; current shape 2026-08-24)** — `RenderScene` records API-neutral intent through `CommandRecorder`; Vulkan-native command encoding is private to `VulkanCommandRecorder`. `VulkanBackend` no longer publishes a scene command buffer: it coordinates the frame, while the editor uses the constrained `VulkanEditorBridge` external-pass callback. Static resources remain render-owned and frame data remains in `FrameContext`. → [vulkanbackend.md](graphics/vulkanbackend.md)
- **`RenderBackend` facade cleanup (Phase 5 of the Vulkan decoupling, 2026-08-16)** — the last documented phase. The `GLFWwindow *window_` test seam and the dead public `CameraData camera_data` member are gone from the cross-API facade; `RenderBackend::Initialize` now takes the native window handle (`WindowHandle` = `void*`) as an explicit parameter, and each backend casts it back to `GLFWwindow*` internally (the editor's `EditorImguiGLFWWSI` cast pattern). **Sakura split decided (TODO 3.2): keep the frame loop** — the device/frame separation already lives inside the backend (`VulkanDevice` = pure device + queues; `VulkanSwapchain`/`VulkanFrameContext` = frame lifecycle), so a frame executor above the facade would re-fuse what Phases 1–3 separated with no consumer that needs it. `Graphics`/`Render`/`RuntimeLib` build clean. *Full build + tests not re-run here: the working tree is missing the prebuilt `third_party/googletest` libs (all test targets fail on `gtest/gtest.h`), the vendored imgui backends are newer than the in-tree core (`ImTextureData` undeclared, `EditorLib` fails), and `tts_example.cpp` hits a codepage error — all pre-existing, unrelated to this change.* → [vulkanbackend.md](graphics/vulkanbackend.md)
- **Build-time `glslc` step removed (TODO 2.3 of the decoupling, 2026-08-16)** — `Graphics/CMakeLists.txt` no longer finds `glslc` or precompiles `.vert/.frag` → `.spv`; the `Shaders` custom target is gone, so `glslc` is no longer a configure-time build requirement. The `rhi_example` demo now bakes its shaders at runtime through the resource pipeline (`asset.LoadSync(simple_triangle.shader)` → `ProcessShader` → `ShaderData`), the flow the asset example proves — giving `ResourcePipeline::ProcessShader` its first **graphics-end** caller and unifying the demo across Vulkan + OpenGL (the pipeline fills `byte_code` or `source` per API). The dead `GetSPVShaderDirectory()`/`binary_root`/`PROJECT_BINARY_DIR` path helpers went with it. Build green, 37/37 tests. Demo window not re-run (headless) — verify the triangle still draws. → [vulkanbackend.md](graphics/vulkanbackend.md)
- **Audio + TTS modules** — miniaudio system, buffer player, GPT-SoVITS client. Streaming playback (`StreamAudioPlayer`) fixed for startup stutter: first chunk decodes immediately, ring buffer refills via a low-water `FillBuffer`/`Refill`, temporary underruns output silence instead of stopping, and the FIFO dry-read no longer tears the player down. → [audio_module.md](audio/audio_module.md) (includes the stutter bug history), [tts_module.md](tts/tts_module.md)
- **Audio A1 complete; A2 in progress (2026-10-01)** — A1 provides stable callback voice slots, bounded callback work and command mailboxes, adjustable `AudioSystemSettings`, channel-safe block copies, explicit stream overflow/drain/cancel, independent Speech/Music buses, played-frame telemetry, and idempotent device lifecycle. Twenty-one audio contracts pass; visible 48 kHz audible device smoke drained all frames cleanly. A2 now has turn/job IDs, per-job HTTP cancellation, copied lifecycle and network-finished events, drain-based completion, provider injection, and two passing fake-provider contracts. Malformed/error responses, stream stress, and visible TTS service playback remain open. → [A1 plan](audio/.plan/A1.md), [A2 plan](audio/.plan/A2.md), [A1 review](audio/.review/A1.md), [A2 review](audio/.review/A2.md), [journal](../.spec/journal/conversational-audio.md)
- **Music asset M1 (2026-10-02; M1.1–M1.3 complete, M1.4 visible playback verified)** — AssetImport cooks WAV/MP3/FLAC and optional UTF-8 SRT/WebVTT/LRC into versioned `.audio` products with compressed source bytes, 384 waveform peaks, and frame-timed cues. Schema v2 records subtitle association and import options without changing the existing model source field; v1 archives remain read-only compatible and migrate on a write open. Import/reimport hashes source and subtitle dependencies, returns a verified no-op, atomically publishes products before the SQLite source transaction, and preserves the previous Ready association on failure. The native runtime loader verifies product integrity and retains the payload on disk; a seek worker supplies a fixed two-second PCM cache, while callback mixing stays copy-only. A 60-second offline fixture covers playback, seek, pause, loop, rate, played-frame cursor, subtitle cues, and product lifetime pinning. The full Debug build passes; focused audio/asset CTest passes 40/40. Full CTest passes 1,109/1,114; four existing `AssetCatalogProviderTest` failures and one existing `TerrainMeshTest` index-count failure remain. The current miniaudio build rejects Vorbis, so OGG remains unsupported until a decoder fixture passes. M1.4 now routes standalone library imports through the same Asset-owned importer into per-source session archives, plays native products through the bounded seek worker, supports explicit subtitle selection and selected-track reimport, and renders larger borderless lyrics below the waveform. The M1 review follow-up adds a separate Project Music list backed by stable Audio Content metadata, off-frame catalog refresh, and queueing from published products without session recooking; import-tool/player integration builds, while asset-backed runtime acceptance remains open. The editor reads live signal samples through a nonblocking snapshot of the seek cache. Debug builds succeeded; AudioUnitTest (27), AssetAudioImportTest (7), and NativeAudioRuntimeTest (1) pass. A standalone Vulkan runtime smoke imported and played `Aimer - 春はゆく.flac` with its LRC on the default 48 kHz stereo device; `audio.status` showed advancing playback and attached cues, and the full-window capture shows the six docks and subtitle panel. A follow-up Debug Vulkan launch on the user-visible `Default` desktop played an MP3 without subtitles and the FLAC with LRC; active FLAC reimport retained playback, attached cues, and an empty error. `window.screenshot` shows no red import error. Device shutdown/restart lifecycle and perceived speaker quality remain open. OGG remains unsupported until a decoder fixture passes. → [M1 plan](audio/.plan/M1.md), [roadmap](audio/TODO.md), [M1.1 journal](../.spec/journal/2026-10-02-audio-M1.1.md), [M1.2 journal](../.spec/journal/2026-10-02-audio-M1.2.md), [M1.3 journal](../.spec/journal/2026-10-02-audio-M1.3.md), [M1.4 journal](../.spec/journal/2026-10-02-audio-M1.4.md)
- **Window icon** — `GLFW_WindowSystem::Initialize` sets the taskbar/window icon from `config/icon.png` (via `GetIconPath()` + `glfwSetWindowIcon`, decoded with stb_image). Non-fatal if the file is missing. `stb_image` became a compiled static lib (was header-only INTERFACE with `STB_IMAGE_IMPLEMENTATION` in a shared header — that caused duplicate-symbol link errors once a second TU included it); the implementation now lives once in `third_party/stb_image/stb_image_impl.cpp`.
- **Unit tests** — audio decode + bootstrap parser/request builder + Lua VM + profile.
- **Module design docs** — asset, graphics, render, resource, audio, tts, script, editor written. → [resource_module.md](resource/resource_module.md) (CPU-side processing layer: compiles/bakes, does not load or touch GPU), [editor_module.md](editor/editor_module.md) (editor as core center; WSI/renderer seams keep ImGui decoupled from GLFW/graphics API; composable `EditorUIComponent` tree).
- **Script module — Lua VM hosting layer** — relocated `engine/script/` → `engine/runtime/script/` and wired into `RuntimeLib` (was an orphaned top-level module). `LuaVM` (lib `ScriptLua`) is now an engine-agnostic sol2 wrapper: non-throwing API (bool + `LastError`, `std::optional` lookups), real `Initialize`/`Shutdown` state lifecycle, sandboxed library set (`os`/`io`/`debug`/`coroutine` unopened, `package.loadlib`/`cpath` stripped), per-execution instruction budget (runaway scripts abort instead of hanging the game thread), `SOL_ALL_SAFETIES_ON`. Unit-tested headless under `ScriptUnitTest`. **The engine owns a live instance:** `RuntimeContext::lua_vm_` is created + `Initialize`d at boot (`RuntimeContext::Initialize`) and released in `Clear()`. The `Script` lib is the seam for the future binding layer. → [script_module.md](script/script_module.md)
- **Editor restored (minimal)** — the engine owns the editor again (`Engine::editor_`, created in the ctor, ticked/cleared by the engine loop). `Editor` → `EditorUI` renders **two ImGui windows** — a "window" + "hello imgui" label, plus the **OutputLog** log window (wired 2026-08-13) — no scene manager / actor panel yet. Decoupling preserved: `IEditorImguiWSI` (GLFW) + `IEditorImguiRenderer` (GL/Vulkan, chosen by `GraphicsAPIType`) — ImGui never binds to a specific API. ImGui's context, WSI + renderer init and shutdown live on the **render thread** (`InitEditorUI`/`CloseUI`), where the GL/Vulkan context exists; the render tick is now input-poll → editor tick → swap so the UI renders the same frame. `EditorContext` (`global_editor_context`) was fixed up: `render::RenderSystem` type corrected, deleted `WorldSystem` dropped. The GL editor renderer loads `glad` itself (the legacy GL backend that used to own it isn't in the build) and owns the per-frame clear (`0.1` gray) as a stopgap until the reconstructed scene renderer returns. Rendering verified: the presented frame (`GL_FRONT`) matches the ImGui-rendered back buffer after `SwapBuffers`. → [editor_module.md](editor/editor_module.md)
- **Editor directory and target split (2026-08-13, updated 2026-08-26)** — headers sit beside their sources under `engine/editor/`, grouped by concern: `context/` (hub), `ui/` + `ui/component/` (UI manager + widget tree), `platform/` (WSI/renderer backends), `log/`, `settings/`. All editor includes use the engine root (`"editor/..."`), matching the runtime convention. `EditorLib` now contains only editor-tool orchestration and `EditorContext`; `EditorUILib` owns UI/platform sources and its private ImGui, glad, and VulkanSDK dependencies. Six all-comment dead files were deleted (`EditorSceneManager`, `EditorActorControlPanel`, scene/camera component impls), and the redundant `EditorLogManager` was removed when the log window joined the UI tree. Every subdirectory lists sources explicitly through `target_sources` (no `file(GLOB)`); `main.cpp` is compiled by the root exe target only. Builds clean.
- **Configurable editor settings (2026-08-13)** — `config/settings.json` (beside `bootstrap.json`) now drives the log window's per-`LogLevel` entry colors instead of the hard-coded `ExtractTipColorFromLogLevel` switch. `GetSettingsPath()` in `config/path.h`; `EditorSettings`/`ReadEditorSettings`/`DefaultLogColors` are in the `EditorUILib`-owned `engine/editor/settings/` module (the parser mirrors `ReadBootstrap`'s tolerance: missing file throws, malformed/missing entries warn + fall back to defaults). `EditorUI::Initialize` loads the colors with a try/catch fallback, and `EditorLogComponent` takes a `LogLevelColorTable` (indexed by `program::LogLevel`) instead of switching on level. Also fixed three stale `BootstrapTest` path assertions that expected relative paths from `BuildLoadRequests` (it returns absolute `GetAssetDirectory() + path`). → [editor_module.md](editor/editor_module.md)
- **Editor profile bar (2026-08-13)** — a bottom status bar showing FPS, frame ms, and memory. Two decoupling seams: `EditorMetric` (the extension point — implement `Name()`/`Sample()`, or wrap sampler lambdas in `EditorFuncMetric`) and `EditorProfileBarComponent` (samples injected metrics and draws them in one row; it only ever talks to `EditorMetric`). Built-ins: FPS (engine via an injected sampler), frame time (derived from fps, not a self-measured clock — that would see the render loop's pacing sleep), memory (process + system free via an injected stats sampler). **Measurement lives in the platform layer, not the editor and not the engine** — FPS stays in the engine (`Engine::GetFPS`, it's game-loop timing), but memory is an OS query and lives behind a platform seam: `MemoryStatsSampler` interface + `WindowsMemoryStatsSampler` under `runtime/platform/win/` (PSAPI/GlobalMemory, `psapi` linked into the `Platform` lib), owned by `RuntimeContext`, reached by the editor through `EditorContext`. The engine is platform-agnostic again. Plot-capable metrics draw a small sparkline via the base's history buffer. `EditorUI::Initialize` now takes an `EditorUIInitInfo` bundle (window, backend, log system, engine, memory sampler — defaulted, mirrors `EditorContextInitInfo`) so the signature doesn't grow with each injected dependency. Unit-tested under `ProfileTest` (5 cases, direct-compile; no Win32 in the test). → [editor_module.md](editor/editor_module.md)

## In progress / built but not wired


- **Directional-shadow caster correctness (2026-08-31)** — `ShadowDepthPass`
  now iterates the complete immutable RenderWorld snapshot rather than culling
  casters by its fixed, camera-derived light frustum. It still accepts only
  visible, opaque, ready proxies marked `casts_shadow`. The directional light
  now fits its orthographic volume to the complete caster world bounds and
  includes the camera position as a conservative receiver anchor, so an
  off-camera or distant caster is not GPU-clipped before it can shadow a
  visible receiver. Camera-frustum culling remains exclusive to `GBufferPass`.
  This is intentionally scene-wide and may reduce shadow-map density; tighter
  receiver-aware fitting/cascades remain later work. → [deferred PBR roadmap](render/deferred_pbr/TODO.md#d4--directional-shadow-pass-family)

- **Deferred PBR D6.1 — unshadowed point lighting (2026-08-31)** — Gameplay
  now publishes `PointLightSourceDesc` through the same opaque light-source
  token model as directional lights. Render resolves the source into its
  existing `LightType::Point` record without allocating a `ShadowHandle`; the
  deferred shader uses the already-versioned position/range fields for
  inverse-square attenuation with a smooth quartic range cutoff. The bootstrap
  scene creates one warm point-light actor. This leaves Asset, MeshProxy,
  material bindings, common RHI contracts, and punctual-shadow scheduling
  unchanged. → [deferred PBR roadmap](render/deferred_pbr/TODO.md#d6--light-and-shadow-expansion)

- **Deferred PBR D6.2 — unshadowed spot lighting (2026-08-31)** — Gameplay
  now publishes a copied spot source with position, travel direction, range,
  inner cone, outer cone, color, intensity, and enabled state. Render resolves
  it to its pre-existing `LightType::Spot` GPU record without a shadow handle.
  Deferred lighting combines D6.1 range attenuation with a squared cosine cone
  factor, and the bootstrap scene creates a blue spotlight. The subsequent
  D6.3 slice adds the bounded `Spot2D` target, filtering, scheduling, and
  diagnostics. → [deferred PBR roadmap](render/deferred_pbr/TODO.md#d6--light-and-shadow-expansion)

- **Deferred PBR D5.1 — HDR presentation spine (2026-08-30)** — Render now
  owns a sampled RGBA16F `SceneHdr` separately from the stable RGBA8 sRGB
  `SceneColor`. The validated fixed schedule runs the current G-buffer/shadow
  diagnostic conversion into HDR, then a fullscreen global-Reinhard
  `ToneMapPass` into SceneColor before the editor composite. Cross-backend
  smoke proves the target/pipeline/descriptor chain and captures
  `graphics-smoke-d5-{vulkan,opengl}.png`. Deferred Cook-Torrance lighting,
  directional shadow-factor evaluation, explicit capture-view routing, and
  runtime command-path screenshots remain D5 work. →
  [deferred PBR roadmap](render/deferred_pbr/TODO.md#d51--hdr-presentation-spine-landed-2026-08-30)

- **Deferred PBR D1.3 — typed light/shadow descriptions (2026-08-29)** —
  `LightWorld` now stores validated `LightDesc` records: common
  color/intensity/enabled/layer/shadow identity plus type-matched directional,
  point, or spot data. Render-private `ShadowHandle`, `ShadowKind`, and
  `ShadowJobDesc` establish source-light, resolution, and binding-slot
  identity without allocating a target or exposing it to Gameplay/Asset.
  Contract tests reject type/payload mismatches, invalid spot cones, invalid
  jobs, forged/stale handles, and incompatible light/shadow kinds.
  `RenderPassScheduleTest` and Vulkan/OpenGL `GraphicsSmoke` pass. D1.4 owns
  the frame GPU layout; D4 owns job scheduling and depth targets. →
  [deferred PBR roadmap](render/deferred_pbr/TODO.md#d13--extensible-light-and-shadow-description)

- **Deferred PBR D1.2 — Render light snapshots (2026-08-29)** — Render now
  owns `LightSourceRegistry` and `LightWorld`. The registry accepts copied
  Gameplay source commands under its inbox lock, maps only source registrations
  to private generational `LightHandle`s while draining in
  `RenderSystem::BeginFrame`, and applies them to `LightWorld`. Passes receive
  copied, deterministically ordered snapshots; they cannot read a Gameplay
  component. Contract coverage proves create/update/destroy order, stale
  source-token rejection, resolved-handle retirement, and shutdown clear.
  `RenderPassScheduleTest` and dual-backend `GraphicsSmoke` pass. Point/spot
  ABI and shadow state remain D1.3. →
  [deferred PBR roadmap](render/deferred_pbr/TODO.md#d12--render-light-snapshot-resolution)

- **Deferred PBR D1.1 — Gameplay directional-light source (2026-08-29)** —
  Gameplay now owns `DirectionalLightComponent` and the
  `CreateDirectionalLightActor` composition. It publishes copied direction,
  color, intensity, and enabled values through Render's narrow
  `ILightSourceSink`, retaining only an opaque source-registration token for
  update/destruction. The component has no `LightHandle`, shadow target,
  descriptor, Graphics type, or direct RenderWorld access. `GameplayUnitTest`
  covers create/coalesced-update/destroy and factory lifecycle. Render's
  mailbox, resolved LightWorld handles, and immutable snapshots remain D1.2.
  → [deferred PBR roadmap](render/deferred_pbr/TODO.md#d11--gameplay-light-source-publication)

- **Mesh proxy foundation (MP1 + basic MP2 + CPU frustum visibility, 2026-08-26)** — `RenderWorld`,
  owned by `RenderSystem`, accepts value-only create/update/destroy commands,
  applies them at the frame boundary, and returns immutable `MeshProxy`
  snapshots behind generational `RenderableHandle`s. The ScenePass now draws
  every visible ready proxy through Material V1 and `FrameContext`; the old
  bootstrap `RenderScene` path is retired from the engine. `SceneVisibility`
  conservatively builds the ScenePass list by rejecting proxies whose shared
  `spatial::AABB`s are outside the camera frustum; malformed bounds stay
  visible. `CoreSpatial` owns this bounds value for future World, Physics,
  Render, and editor consumers. World
  partition, LOD, occlusion culling, shadow classification, and transparent
  depth sorting are deliberately deferred. Opaque work is sorted by resolved
  pipeline, material instance, then mesh before ScenePass recording.
  → [mesh proxy TODO](world/mesh_proxy_TODO.md)

- **Material System V1 (M1–M4, 2026-08-26)** — Render owns real generational
  template and instance handles, immutable surface-template descriptors, and
  typed sparse instance overrides through compact parameter IDs; `MeshProxy`
  carries that real material handle. `MaterialSystem` now reports pending,
  ready, or failed resolution while the private resolver owns common pipeline,
  texture, and sampler handles. `FrameContext` now turns a ready instance into
  transient constant/texture bindings, and the bootstrap scene uses that real
  handle rather than a raw texture binding. `GraphicsSmoke` passes on Vulkan
  and OpenGL, including resize and teardown. → [material plans](render/material_system/PLANS.md),
  [material TODO](render/material_system/TODO.md)

- **Render resource resolver extraction (2026-08-25)** — `RenderSystem` now
  coordinates resource requests but no longer implements static RHI resource
  creation/caching itself. Its private `RenderResourceResolver` owns the
  default pipeline, mesh, texture, and sampler caches and releases their
  handles before backend teardown. This is the M3 integration seam for
  `MaterialSystem`; it exposes neither `RenderBackend` nor native API objects.
  → [render overview](render/overview.md)

- **Graphics contract hardening (2026-08-24)** — `GraphicsContractTest` now
  covers stale/forged handle rejection, `PipelineDesc` validation, and Vulkan
  shared-block range merge/reuse without a GPU. `GraphicsSmoke` passes the same
  `RenderScene` through Vulkan and OpenGL, including resize, dedicated mapped
  buffer allocation, and teardown. The remaining graphics test debt is a
  pipeline-cache equality test plus conditional non-coherent-memory hardware
  coverage. → [graphics TODO](graphics/TODO.md)

- **`ResourcePipeline::ProcessShader` has callers on both ends now** — the asset example bakes `simple_triangle` GLSL → SPIR-V end-to-end, and the `rhi_example` demo (2026-08-16, TODO 2.3) bakes its shaders through the pipeline at startup, replacing the build-time `glslc` step. Nothing reads prebuilt `.spv`/`.vert` files anymore. The graphics end **consumes `ShaderData`** as `data::ShaderData*` in `PipelineDesc` (2026-08-15); the render module itself still isn't wired.
- **Render module reconstruction** — `RenderSystem` owns the API-neutral `RenderBackend`, default `PipelineDesc` warmup/cache, and frame lifecycle. It still lacks material-defined state, a scene graph, and API-neutral recording; `RenderScene` remains the Vulkan-specific demo seam.

## Planned (next up)

- **Render R4 ray-tracing foundation (R4.5 evidence open; R4.6 qualitative
  visual/lifecycle acceptance complete,
  updated 2026-09-25)** — the first
  consumer is ray-query directional hard-shadow visibility, with the existing
  directional shadow-map path as the OpenGL and unavailable-Vulkan fallback.
  The Vulkan smoke path now fails after orderly cleanup when validation reports
  an error. R4.1 now hardens write/update lineage, failed transitions, buffer
  requirements, and physical graph-resource bindings. R4.2 defines the
  API-neutral AS, RT-pipeline, resource-binding, dispatch, and capability-gate
  contract; R4.3 adds typed graph AS resources, portable ray-stage/storage
  vocabulary, and the imported-TLAS frame seam. The Vulkan device-address path
  and Graphics-owned BLAS/TLAS build service now exist. Render now supplies a
  frame-stable geometry/instance snapshot through an API-neutral backend seam,
  and the graph schedules separate BLAS/TLAS build or update passes with SSA
  AS versions. Vulkan now has the acceleration-structure descriptor binding and
  directional ray-query shader variant; the output reaches deferred lighting,
  tone-map, and capture, while OpenGL keeps the fallback. Lifecycle and
  resource-metric evidence remains open. R4.6 is attempting a separate Vulkan
  RT-pipeline Cornell Box validation path with primary rays, explicit
  hit/material/instance reconstruction, rectangular area-light sampling, at
  least one diffuse bounce, progressive HDR accumulation, and qualitative review
  against the local 1920×2030 `save/cornell_box_ref.jpeg`; it does not turn the
  R4.5 deferred shadow query into a path tracer. The null callable-SBT pointer
  was corrected. Vulkan runtime dispatch renders Cornell geometry, direct area
  lighting, and one diffuse bounce; graph-declared ping-pong HDR history
  accumulates samples. The downloaded JPEG is a visual guide under the user's
  2026-09-22 clarification. The 2026-09-25 camera UBO mismatch that distorted
  closest-hit geometry is fixed. A 10,636-sample 1094×619 capture at 2.73 ms
  GPU path-trace time shows the restored composition. Resize resets history
  (91,312 samples to 276 shortly after the extent change); repeated Vulkan
  startup and graceful close succeeded. SBT alignment, recursion, stride, and
  dispatch-limit checks now have four focused tests and a live RTX 4070 Laptop
  diagnostic. OpenGL fallback loads and captures Cornell with zero RT samples
  and raster tone mapping active. Runtime stats report path-tracing availability
  and active state explicitly (`false/false` on OpenGL; `true/true` on Vulkan).
  BLAS reuse detects changed vertex/index buffer identities, generations,
  offsets, and topology and invalidates TLAS/history state; empty snapshots do
  not trace against a stale TLAS. A fresh Vulkan capture after this change
  retains the known Cornell composition at 35,332 samples. Real viewport camera
  movement reset accumulation from 24,952 to 36 samples, then converged at the
  moved view; a pure-key regression covers every accumulation input. The new
  game-thread `level.reload` command was exercised live: history reset and the
  Cornell composition remained intact. Required graph-pass failures now block
  history advancement, with a focused state-transition regression. Live primary
  visibility/normal/albedo probes now isolate hit reconstruction; a direct-only
  probe removes measured red/green bounce regions while leaving the neutral-floor
  region lit. Fixed-seed repeat runs differ by stride-2 RGB MAE 0.0536. A one-shot
  injected zero-width RT dispatch is rejected by Graphics validation before
  `vkCmdTraceRaysKHR`; subsequent Vulkan frames recover. Shutdown logs report
  two history targets released and zero remaining, plus zero RT-owner AS,
  pipeline/SBT, binding-set, and temporary-buffer resources. The history key now
  includes material/light/output/integrator/RNG revisions and ray/tone-map shader
  byte hashes. `render.screenshot max_dimension=512` exports a 512×290 preview
  without changing the live render. The full Debug suite passes 979/979; a fresh
  Vulkan run retained the accepted view and shut down with all tracked RT owner
  counts at zero. The injected validation failure does not emulate a GPU/driver
  device-loss fault. →
  [R4 plan](render/.plan/R4.md), [R4.0 spec](../.spec/specs/render-r4-ray-query-shadow.md),
  [R4.6 spec](../.spec/specs/render-r4-6-cornell-path-tracing.md),
  [R4.6 review](render/.review/R4.6.md),
  [render graph roadmap](render/render_graph/TODO.md)
- **Render/Graphics R5 architecture (design only, 2026-09-22)** — a source
  review identifies enabled-conditional-pass failure semantics, name-based
  graph-to-physical binding, and the mixed graph/pass/lifetime responsibilities
  in `DeferredRenderer` as the first boundaries to address. A staged plan
  separates correctness tests, graph execution, pass-family state, and narrow
  Graphics contract cleanup. No source refactor or runtime validation is
  claimed; implementation waits for accepted R4.6 RT dispatch and Cornell
  comparison evidence. → [review](render/.review/R5.md),
  [plan](render/.plan/R5.md)
- **Frame-rate follow-ups (2026-09-17)** — the timer-resolution and G-buffer
  fixes landed, and the render lane is now the binding constraint on OpenGL at
  about 11.9 ms of an 11.9 ms frame. Two open items: Vulkan runs with validation
  layers enabled in any non-`NDEBUG` build, so its Debug figures (21.5 ms of
  record work against OpenGL's 6.1 ms) are not representative and Vulkan
  performance work needs a `RelWithDebInfo` measurement first; and the frame
  rate is capped by the game lane's tick whenever `game_wait_ms` is non-zero. →
  [frame loop and lane pacing](engine/PLANS.md)
- **Engine host modes — post-MODE1 follow-up** — extract shared
  `EngineServices` only when a second host or an in-editor preview session
  provides a concrete consumer. MODE1.1–MODE1.5 now establish the two
  mutually exclusive process-level hosts without changing deferred/PBR policy.
  → [engine host plans](engine/PLANS.md), [MODE1 design](engine/.plan/MODE1.md)
- **Runtime Reflection RF4 — World Outliner and Actor Inspector (implementation
  landed; smoke pending)** — the shared render-thread `ActorEditorModel`, World
  Outliner, Actor Inspector, RF2 widget policy, and RF3 value-only edit feedback
  now consume only the frozen catalog and copied Gameplay snapshots. Editor
  receives no EnTT type or mutable Gameplay pointer. Native lifecycle linking
  and Vulkan/OpenGL interaction smoke remain to be validated. →
  [Reflection architecture](reflection/PLANS.md),
  [Reflection roadmap](reflection/TODO.md),
  [cross-stage spec](../.spec/specs/runtime-reflection-module.md)
- **Gameplay boundary contract (GP0, 2026-08-28)** — the `Gameplay` Runtime
  target now owns `ActorHandle`/`ActorState`; Render owns the header-level
  `IRenderableSourceSink`, generational source token, and static-mesh source
  descriptor variant. Gameplay links only Core and Render, while Graphics stays
  Render-private. Runtime smoke and editor follow-up remain GP5. →
  [gameplay TODO](gameplay/TODO.md)
- **Gameplay World/Actor/component ownership (GP1, 2026-08-28)** —
  `GameplayWorld` owns generational Actor records with deferred storage
  reclamation; Actor uniquely owns its components and drives their one-time
  initialize, ordered activation/tick, and reverse-order deactivation. Actor
  destruction invalidates the handle immediately. `GameplayUnitTest` covers
  lifecycle order, duplicate/late-add policy, stale handles, and teardown.
  → [gameplay design](gameplay/gameplay_module.md),
  [gameplay TODO](gameplay/TODO.md)
- **Gameplay scene transforms and primitive state (GP2, 2026-08-28)** —
  same-Actor SceneComponent attachments reject self/cycles and keep cached
  transforms correct through `parent_world * local_transform`. Primitive state
  consists only of visible/casts-shadow flags and local/world AABBs; it remains
  headless and has no RenderWorld ownership. `GameplayUnitTest` covers parent
  changes, detach, invalid attachment, transform composition, and bounds. →
  [gameplay TODO](gameplay/TODO.md)
- **Gameplay MeshComponent source production (GP3, 2026-08-28)** —
  GameplayWorld injects a non-owning Render source sink; MeshComponent emits
  value-only static-mesh create/update/destroy requests and retains only the
  generational source token. It coalesces dirty state to one update per tick;
  no Gameplay type can reach RenderWorld, MeshProxy, or Graphics. The eight
  `GameplayUnitTest` cases include this command lifecycle. →
  [gameplay design](gameplay/gameplay_module.md),
  [gameplay TODO](gameplay/TODO.md)
- **Gameplay/render bridge integration (GP4, 2026-08-28)** — RenderSystem owns
  the mutex-protected source sink and render-thread source records. BeginFrame
  resolves ready logical mesh/material values into queued MeshProxy changes
  before RenderWorld applies them; pending/failed records have no proxy.
  RuntimeContext owns and ticks GameplayWorld before the game-to-render
  handoff, then destroys it before RenderSystem shutdown. Focused source and
  gameplay tests pass; runtime graphics smoke remains GP5. →
  [gameplay design](gameplay/gameplay_module.md),
  [gameplay TODO](gameplay/TODO.md)
- **Gameplay validation (GP5, 2026-08-28)** — `GameplayUnitTest` and the
  render-source registry contract test cover source lifecycle. `GraphicsSmoke`
  passed the gameplay mesh create/move/visibility/destroy/resize/teardown path
  on Vulkan and OpenGL (three frames each). Editor inspection is deliberately
  deferred pending a read-only gameplay snapshot. →
  [gameplay TODO](gameplay/TODO.md)
- **Bootstrap Gameplay Actor migration (2026-08-28)** — Render startup now
  prepares a logical static-mesh source after loading bootstrap assets and
  creating the render-owned material identity. The startup handshake transfers
  that value to the game thread, where `CreateStaticMeshActor` creates the
  normal World-owned Actor; `RenderSystem` no longer owns a special bootstrap
  `MeshProxy`. → [gameplay design](gameplay/gameplay_module.md)
- **Material Asset V1 — asset loading slice (2026-08-28)** — Asset now loads
  strict version-1 `*.material` JSON into CPU-only `MaterialResource` values:
  material-relative shader/texture paths, surface policy, and scalar/vector/
  texture parameter sources. The format is documented beside the asset module;
  Render-side resolution is recorded in the following M6 completion entry.
  → [asset file structure](../engine/runtime/asset/README.md),
  [material TODO](render/material_system/TODO.md)
- **Material Asset V1 — render resolution (2026-08-28)** — Gameplay now
  publishes material AssetIDs, while RenderSystem resolves each loaded material
  into one cached private template/default-instance pair and supplies only that
  instance to MeshProxy. Bootstrap now references `bootstrap.material`; the
  initial unlit texture convention is `base_color_texture` at binding 2.
  → [material TODO](render/material_system/TODO.md)
- **Material Asset V1 — M6.1 validation (2026-08-28)** — the Render-owned
  material-asset cache is independently testable. Focused tests cover
  deduplication, invalid/unloaded/broken references, schema-version rejection,
  and failed-source proxy retirement; Vulkan/OpenGL graphics smoke passed.
  → [material TODO](render/material_system/TODO.md)
1. **Render module reconstruction** — follow the structured [render overview](render/overview.md) and its [preserved roadmap](render/render_module.md#render-roadmap): preserve the Render → Resource → Graphics boundary while evolving passes, scene policy, and validation.
2. **RHI leak fixes** — `ShaderManager` retired + `PipelineDesc` shaders backed by `ShaderData` (**landed 2026-08-15**, Phase 0 of [vulkanbackend.md](graphics/vulkanbackend.md)). **`VulkanDevice` extracted (landed 2026-08-15**, Phase 1 — reconstruction; original archived at `backend/vulkan/deprecated/`). **`VulkanSwapchain` extracted (landed 2026-08-15**, Phase 2). **`VulkanFrameContext` extracted (landed 2026-08-15**, Phase 3 — command pools, scene/UI buffers, sync objects, in-flight index, one-shot primitives, sync2-only barriers; shared one-shot buffers + dead transfer helpers deleted). **Scene recording extracted (landed 2026-08-15**, Phase 4 — the backend exposes "the current frame's command buffer + attachments"; the demo moved out to `render::RenderScene`, the render module's first real scene; TODO 5.1 `Render` links `Graphics` landed). **Facade cleanup (landed 2026-08-16**, Phase 5 — `window_`/`camera_data` public seams dropped, `Initialize` takes the native window handle; sakura split decided: keep the frame loop). **Build-time `glslc` step removed (landed 2026-08-16**, TODO 2.3 — the demo bakes shaders at runtime via `ProcessShader`). **`ShaderModule` seam retired (landed 2026-08-16**, TODO 1.2 — raw `ShaderData` → API object stays inline in the pipeline bakes).
3. **Resource pipeline gaps** — add `CompileFailed` status (carry error text); make `ProcessShader` take the whole `ShaderProgramResource` as one compile unit.
4. **Headless unit tests** — asset manager, `GenerateShaderHash`, `ShaderCache`, `HandleSystem` are all testable without a GPU.
5. **Async resource queue** — superseded by R1.4. The former request-based
   path consumer had no production producer and was removed. Generic
   `AsyncQueue<T>` remains available for future, independently justified
   transport; future streaming must move ready typed payloads, not paths.
   → [async_resource_queue.md](async/async_resource_queue.md)
6. **Bootstrap preload pipeline** — Engine boot selects and synchronously loads
   the startup level, then Runtime prepares the immutable Render catalog before
   the Render thread initializes. The old async request flow is retired; the
   selected level remains the authored root and built-in pass assets stay
   renderer-owned requirements.
   The bootstrap remains an engine-scoped selector and validates the startup
   level path; the Runtime preparation transaction now performs the Asset and
   Resource work and publishes the catalog before the render thread starts.
7. **Script binding layer follow-up** — C7 landed the native command bridge;
   remaining engine-facing work is broader `kpengine` class bindings, rooting
   `package.path` at `GetScriptDirectory()` → `asset/script/`, asset-pipeline
   script loading, and a `ScriptSystem` owned by `RuntimeContext`. →
   [script module](script/script_module.md)

## Known broken / known issues

- **Live2D models with many clipping masks diverge across backends** — the SDK's
  Mao (14 mask contexts, 40 mask sources) renders deterministically differently
  on OpenGL and Vulkan: ~0.40% of pixels differ, always RGB-only at full alpha,
  confined to the face and one hand, with identical geometry and an identical
  submitted draw set (`draws 150, mask_sources 40, mask_contexts 14`) on both.
  Both backends are individually reproducible and the difference is independent
  of frame number and extent, so it is a real backend divergence rather than a
  measurement artifact. Which side is correct is unknown — that is exactly what
  the missing official reference would answer. Hiyori (2 mask contexts, 2 mask
  sources) is unaffected and still matches byte-for-byte. Leading unconfirmed
  hypothesis: multi-context mask-atlas rendering, since the planner assigns
  `slot / 9` to an atlas channel and Hiyori only ever touches channel 0 while
  Mao spans channels 0 and 1. No GPU-side cross-backend mask test exists; the
  Live2D tests that run in CI are SDK-free CPU contract tests. Until this is
  resolved Mao cannot serve as a cross-backend fixture. →
  [L2D5.3 journal §6](../.spec/journal/2026-09-12-live2d-l2d5-3.md)
- **Concrete scene recording remains Vulkan-only** — `RenderSystem` now owns the common backend/pipeline lifecycle, but `RenderScene` still uses raw Vulkan commands. Phase 3 replaces that seam with common recording commands.
- **`main.cpp` selects examples by uncommenting** — most examples block (windows, `while(1)`); running the binary from an agent shell will hang.

## Dead code & stale paths

→ [docs/dead_code.md](dead_code.md). Everything that is not in the build, not wired, or slated for retirement lives there so it doesn't get "fixed" as if live.
