# Per-object temporal alias diagnostics — 2026-12-11

User requested quantitative neighboring-frame before/after comparisons for the
same conveyor and pointed out the existing object-ID target. Reuse GBuffer ID,
motion and expected previous depth plus submitted TAA color/metadata histories.
Measure within Render's existing CaptureViewPass and export through the semantic
MCP screenshot route. No native backend objects or Editor console access.

Operation: produce one frame-coherent diagnostic containing signed reprojected
luminance difference, current object ID and history-valid/coverage-rejected state.
An offline tool groups exact IDs and reports RMS/MAE/p95 plus rejected-coverage
fraction. ID-mismatched pixels must remain visible as coverage churn; simply
dropping them would censor the thin edges that shimmer.

Inspected: CaptureViewPass, RenderCaptureService, screenshot export, TAA history,
capture graph contracts and diagnostics fragments. Placement: extend these
existing owners; reuse CaptureOutput and asynchronous readback. No new GPU target,
readback framework, worker, shared state or GPU ownership/lifetime change. Declare
the additional history/color reads in the graph, including diagnostic consumers.
Use packed native-resolution PNG data; forbid downsampling this diagnostic.
Initial scope is IDs below 16384, adequate for this 24-conveyor fixture; overflow
is explicitly marked invalid. Reports must state quantization, matched mask
coverage, motion and static windows, API/configuration and pending comparisons.

Acceptance: ID-decoded pixel counts/locations match visible conveyors; static
identity/motion controls reject invalid history; moving same-object diagnostics
produce a saved numerical baseline, with a repeatable comparison command for a
later fix. Validate packed byte round-trip, graph bindings and native Debug Vulkan
before collecting RelWithDebInfo results. Keep existing captures intact.

Reference: the existing R7 reference-error shimmer metric remains the stronger
full-reference quality gate; the new same-ID metric is a temporal-instability
diagnostic, not a standalone proof of alias-free quality or protection from blur.
The TAA survey (https://www.leiy.cc/publications/TAA/TemporalAA.pdf) and NVIDIA's
FLIP description (https://developer.nvidia.com/blog/flip-a-difference-evaluator-for-alternating-images/)
distinguish reconstruction/artifact and reference-quality concerns. VBench's raw
neighbor MAE explicitly uses static scenes; camera motion needs compensation here.

## Implementation and validation

Extended Render's existing CaptureViewPass (`temporal_difference`, enum 45),
RenderCaptureService and semantic screenshot command. The existing capture
descriptor slots bind current resolved TAA, previous submitted color/metadata/ID,
current GBuffer ID/depth guide and motion. No additional GPU allocation or backend
dependency was introduced. Pipeline raster exports and both diagnostics fragments
declare these reads only when the new opt-in frame condition is active. Existing
capture modes retain their original GBuffer attachment scopes. The condition-key
space doubles from 4096 to 8192; plans remain compiled on demand.

RGBA stores signed luminance delta in 16 bits, object ID in 14 bits and validity
in 2 bits. Luminance is compressed with L/(1+L); signed quantization step is
2/65535. Invalid/overflow IDs are excluded explicitly. RuntimeScreenshotService
rejects resizing before capture, and exported results carry native frame number
and submission serial. The Python collector decodes original RGBA data, maps the
24 localized object IDs to fixture names and reports retained-pixel RMS/MAE/p95,
edge RMS and rejected-coverage fraction. The existing replay client gains an
optional poll interval; its default remains unchanged. Timed camera replay is
not exposed by MCP, so that bounded operation uses JSON-lines IPC after MCP
disconnects; launch, readiness and native correctness captures use MCP.

Initial source errors were corrected: raster `taa_current` needed a typed public
output, and GI5 uses world_diagnostics rather than the regular diagnostics
fragment. The focused failing pipeline consumers then passed. A stale exhaustive
legacy-condition test was canceled; it is not passing evidence. Final validation
previews and runs 42 focused tests covering production modular composition,
optional capture binding contracts, capture scheduling, TAA consumers and runtime
screenshot/export. All 42 pass (25.40 seconds). Three Python packed-data/coverage
tests pass. The full CTest suite and exhaustive condition matrix were not rerun.

Commands:

```powershell
cmake --build build --config Debug --target KimPeanutEngine RenderGraphTest RenderPassScheduleTest RenderSystemTest RuntimeScreenshotServiceTest -- /m:1
ctest --test-dir build -C Debug -N -R "RenderGraphCompatibilityTest.(TemporalCapture|DeclaredRoute|NativeOwner)|RenderGraphModularTest|RenderCaptureServiceTest|RuntimeScreenshotServiceTest|ScreenshotCommandProviderTest|CaptureViewPassTest|TemporalAaPassTest"
ctest --test-dir build -C Debug -R "RenderGraphCompatibilityTest.(TemporalCapture|DeclaredRoute|NativeOwner)|RenderGraphModularTest|RenderCaptureServiceTest|RuntimeScreenshotServiceTest|ScreenshotCommandProviderTest|CaptureViewPassTest|TemporalAaPassTest" --output-on-failure
python -m unittest discover -s tools/validation/r7 -p conveyor_alias_metrics_test.py
```

Final native Debug Vulkan run: HEAD c1a080af plus working-tree changes, validation
enabled, GI5 pipeline effective mode 3, PT off, TAA/history valid, approved fixture
camera, stationary samples 64. Capture `conveyor-alias-final-debug.png` is
1533x857, frame 572/submission 573; all 24 conveyors map uniquely, with 569301
retained and 39944 rejected pixels across the full scene. Normal scene export
`conveyor-alias-final-debug-scene.png` succeeds at frame 1519/submission 1520.
No required graph failure or VUID/Error/Fatal log entries. Vulkan reports an
unused vertex-output warning, not a validation error. Logs:
`save/logs/mcp-engine-20261211T142417.542658Z.{stdout,stderr}.log`.

Placement final review scopes existing capture/TAA/graph/screenshot owners with
`TemporalDifference|TemporalAaStationaryHistory`; structural checks pass. The
algorithm remains local to capture rendering and offline fixture analysis;
resource ownership, retirement, dependencies and thread lifetimes are unchanged.
Changed areas: Render pass/command/capture declarations and shaders, pipeline
assets, Runtime screenshot export/provenance, direct tests, R7 tools and journal.
Unrelated Live2D/Cornell working-tree edits are preserved.

This metric includes lighting noise and reprojection/filtering residuals; it is
not pure geometry alias error. Rejecting mismatched IDs does not imply those
pixels are good: coverage rejection is reported separately. A moving frame versus
a settled image at exactly the same pose is a distinct reference test, not the
static/moving/settled stage comparison in the neighbor diagnostic. The extension
below adds reference comparisons; no after-fix improvement is claimed.

## Reference-quality extension (requested during validation)

The user explicitly requested a robust motion-alias verification set. Add a
fixture-owned Python reference collector beside the neighboring-frame collector,
reusing Runtime replay, native frame-number exports, Render stats, existing
window-resize helpers and packed ID decoding. No additional C++ owner is needed.
Queue the final camera step and color capture together, then accept only captures
whose exact render frame has a matching stats snapshot at the intended pose and
zero stationary samples. Reject a missed/mismatched snapshot rather than infer
pose from screenshot completion time. Reproduce short motion preludes at fixed
sample poses; collect settled and 2x spatial references at those same poses.
Include ID-dilated object support so gaps and disappearing edges remain in error
measurement. Pair reference error with temporal residual and edge-detail error;
exercise a blur positive control so a softened image cannot pass as improved.
This extends the earlier diagnostic scope; acceptance requires native paired
captures, numerical control tests and saved baseline reports.

The pilot correctly rejected all six TAA-on captures: transport ServeClient waits
for each game-thread response before reading the next JSON line, so writing two
lines together is not atomic. Extend the existing CaptureRequest/RenderCaptureService
with a bounded `delay_frames` (default zero). The service counts rendered readback
opportunities before enqueueing; no camera/gameplay knowledge crosses into Render.
Queue a one-frame-delayed screenshot, then the final camera step. Frame/pose checks
remain authoritative and retries remain bounded. This belongs in capture scheduling,
not a new IPC batching system or actor-aware renderer. Window captures reject delay.
Placement checks inspected capture scheduling, screenshot forwarding and consumers;
no resource allocation, new thread or readback lifetime change is introduced.

The final collector waits until each prelude waypoint has actually rendered;
command completion alone does not establish this. It alternates zero/one-frame
capture delay on bounded retries, accepts only the exact intended captured pose,
requires zero stationary samples and unchanged TAA reset count, and records the
prelude's actual render-frame count. Before/after comparison rejects prelude
counts differing by more than two frames. Reference images are frozen: an after
run uses `--reference-manifest` and comparison requires the identical reference
set SHA-256. Candidate shader changes cannot silently redefine their own target.

Reference analysis uses linear-display luminance, native 960x540 moving/settled
images and a 1920x1080 TAA-off two-image spatial average, downsampled with Lanczos.
Each conveyor's settled ID support is dilated by two native pixels, retaining
gaps and disappearing edges in the error. Reports include moving-versus-settled
and moving-versus-spatial RMS/MAE/p95, gradient error, reference edge gain,
settled-repeat noise floor and a deliberately blurred reference control.
Noise-adjusted excess RMS is a diagnostic under an uncorrelated-noise assumption,
not an unbiased pure-alias estimator. Per-object paired before/after bootstrap
intervals resample pose/speed/repeat observations, not correlated pixels. The
explicit fixture guard requires reference error reduction, non-increased gradient
error and median reference edge gain >=0.8. This contrast policy is not a calibrated
perceptual threshold; no universal single alias score is claimed.

Added files: `tools/validation/r7/conveyor_reference_metrics{,_test}.py`; extended
CaptureRequest, RenderCaptureService, render screenshot command schema, Runtime
screenshot forwarding and direct capture/provider tests. Final delay rebuild:
`cmake --build build --config Debug --target KimPeanutEngine RenderPassScheduleTest RuntimeScreenshotServiceTest -- /m:1` passes.
Previewed then ran `RenderCaptureServiceTest|RuntimeScreenshotServiceTest|ScreenshotCommandProviderTest`:
32/32 pass (1.81 seconds), including delay counting/bounds/window rejection and
command forwarding. Seven Python metric/control tests pass. Existing graph and
TAA-consumer results above remain applicable; their behavior was not changed by
the optional delay.

Debug Vulkan native delay proof succeeds: MCP capture `conveyor-delay-debug.png`,
frame 457/submission 458. `debug-delay-pilot-2` accepts TAA-off frame 992 and TAA-on
frame 1076 (stationary samples exactly 0), then exports same-pose settled, repeat,
packed identity and 2x spatial references. The final rendered-waypoint pilot
`debug-waypoint-pilot` also accepts both modes using the frozen reference set.
No VUID/Error/Fatal entries in
`save/logs/mcp-engine-20261211T144538.961744Z.{stdout,stderr}.log`.
These are correctness controls, not performance measurements. A parallel MSBuild
(`/m:2`) optimized rebuild made no useful progress and was canceled; the normal
`/m:1` rebuild is used instead. No concurrent CMake builds were started.

Initial strict-focus collection attempts were rejected and retained under
`save/diagnostics/conveyor-alias/baseline{,-2,-3}`. The desktop returns focus to
ChatGPT during tool interaction. Quality collectors now require a visible Default
desktop engine and advancing native render frames, record focus, and obtain
native GPU readback independently of desktop occlusion. They do not report FPS
or timing acceptance. The continuous 6-second diagnostic below had focus changes
and is a symptom baseline, not a matched-cadence quality comparison; the reference
collector instead verifies rendered waypoints and final-step frames.

Native neighboring-frame baseline: RelWithDebInfo Vulkan GI5 mode 3, PT off,
TAA on, complete residency, 1587x857, approved camera. All 24 conveyors map;
6 static, 12 moving and 4 settled native packets (frames 9429..9708) are saved in
`save/diagnostics/conveyor-alias/native-baseline/manifest.json` and `metrics.json`.
Example `Conveyor row 02 lane 01 fine`:

| Stage | Neighbor RMS | Absolute p95 | Coverage rejection |
|---|---:|---:|---:|
| Static | 0.00142999 | 0.00358587 | 36.70% |
| Moving | 0.03512090 | 0.08742657 | 37.66% |
| Settled | 0.00129011 | 0.00334173 | 27.37% |

Moving RMS is 24.56x the initial settled value. Coverage rejection also occurs
under static jitter; these sparse windows have different jitter phases, so this
fraction is supporting context and must not be used alone as an alias score.
IDs identify a whole conveyor, not individual slats; depth/ID checks reduce
disocclusion mismatch but do not prove unique same-slat correspondence.

## Final baseline and completion boundary

Both Debug and RelWithDebInfo engine builds pass. The optimized build reports
the existing LNK4098 MSVCRTD library conflict warning. Final capture/export tests:
32/32 pass; Python metric/control tests: 8/8 pass, including rejection of partial
sweeps. `git diff --check` and scoped placement checks pass. Validation level 3:
native Debug Vulkan readback and matched reference controls, plus the optimized
continuous-motion diagnostic. Canonical textured Sponza captures from the static
TAA investigation remain applicable to the unchanged normal/default capture path;
they were not redundantly repeated for optional capture delay. OpenGL, exhaustive
condition variants, full repository CTest and performance acceptance were skipped.

The final rendered-waypoint Debug pilot contains one pose (X offset +0.15m),
one 0.006m step size and one repeat in each TAA mode. It verifies all 24 conveyor
IDs and reuses the identical frozen reference SHA-256. Primary same-pose error
for `Conveyor row 02 lane 01 fine` (linear-display luminance, 3090-pixel support):

| Control | RMS against settled reference | Settled-reference edge gain |
|---|---:|---:|
| Moving TAA off | 0.148695 | 1.28485 |
| Moving TAA on | 0.112993 | 0.96850 |
| Settled repeat / noise floor | 0.003346 | 1.00222 |

This is a limited correctness/quality pilot, not repeated statistical acceptance.
Data: `save/diagnostics/conveyor-reference/debug-waypoint-pilot/{manifest,metrics}.json`.
The finite 2x TAA-off reference itself retains thin-edge sampling error: the
settled native image's gain against it is only 0.44698 for this example. Therefore
the frozen converged same-pose image is the primary comparison and contrast guard;
2x spatial measurements remain secondary. The eight metric tests verify that
blur, missing coverage, unmatched poses/frames, mismatched comparison inputs and
interrupted sweeps cannot silently count as improved quality. Metric schema v2
records this distinction. The 0.8 contrast policy still needs broader calibration.

The optimized 4-pose / 2-step / 2-repeat sweep was interrupted after five TAA-off
samples when the engine became hidden/minimized. Its manifest is explicitly
`complete=false`; no matrix metrics were published. Partial evidence is preserved
under `save/diagnostics/conveyor-reference/baseline/`. On the user's instruction
to finish the baseline quickly, no further capture sweep was started. Runtime
remains the optimized Vulkan conveyor fixture; restoration requests reset TAA on
and the approved camera. No foreground/visibility claim is made for that window.

Saved figure: `save/screenshots/validation/conveyor-alias-baseline-metrics.png`.
Completion scope: fixture, recorded motion, per-object native diagnostic baseline,
frame-verified same-pose pilot and repeatable guarded collection/comparison tools.
Moving TAA aliasing is reproduced, not fixed. The full repeated reference matrix,
stronger spatial ground truth, perceptual threshold calibration and an after-fix
comparison remain open.

Repeat the full reference baseline after MCP launch/readiness and disconnect:

```powershell
python tools/validation/r7/conveyor_reference_metrics.py --pid <pid> --tag completed-baseline
# After a future fix, reuse that baseline's immutable references:
python tools/validation/r7/conveyor_reference_metrics.py --pid <pid> --tag after --reference-manifest save/diagnostics/conveyor-reference/completed-baseline/manifest.json
python tools/validation/r7/conveyor_reference_metrics.py --compare save/diagnostics/conveyor-reference/completed-baseline/metrics.json save/diagnostics/conveyor-reference/after/metrics.json
```

Changed file groups: the conveyor fixture/models/materials and generators;
`asset/shader/{temporal_aa,capture_view}.frag`; raster/diagnostics pipeline exports;
Render TAA stationary-history/pass/jitter, capture pass/service/commands and graph
declarations; Runtime screenshot result/export/provider; their direct unit tests;
R6 replay polling and R7 motion/metric/reference tools; `.gitignore`, status,
Render roadmap and the three conveyor journals. Public additions are the temporal
capture view, bounded capture delay, optional graph condition/export ports and
screenshot frame/submission provenance. Existing owners retain GPU resources,
submission/retirement and callback lifetime. No new backend or dependency edge.
Unrelated user changes are preserved; no commit was made.
