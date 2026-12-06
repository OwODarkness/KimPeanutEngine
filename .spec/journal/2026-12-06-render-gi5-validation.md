# GI5 validation — 2026-12-06

Baseline `6afd93b`; [contract](../specs/render-gi5-validation.md). The user requests
finishing quality/performance validation first, with path tracing disabled.
Only unrelated Live2D files are dirty at the start. No engine process remained.

Read the GI5 plan, architecture budgets, roadmap and previous optimization and
GI5 journals. Reuse unchanged test evidence; no full-suite rerun is planned.
The validation harness extends existing runtime replay tooling, not Render/RHI.
Placement evidence: `build/gi5-acceptance-placement-before.log` passes.

Debug Vulkan Cornell PID 12208 starts with ordinary validation and PT off.
Both shadow passes execute at 16 samples and the independent world producer is
active with 12,288 initialized probes, no required graph failure and complete
texture residency. Existing editor splits limit scene resolution despite window
resizing; Windows caps the oversized client area. Exact 1080p checks will use
a backed-up temporary editor layout rather than labeling window size as viewport
resolution. Quality/performance results are pending.

## Static Cornell shadow checks

Exact 1920x1080, normal Debug Vulkan validation, canonical camera (0,2.65,5.5),
pitch 0/yaw -90, PT false/query shadows true/TAA false, frozen screen sequence.
Eight guarded current captures compared to two deterministic 64-sample half
visibility oracle captures and three original full-resolution 64-query lighting
captures. Reference variants use fresh runtimes and ignored copied graph assets.

Penumbra visibility absolute error: mean 0.00368457, p95 0.0117647 over 88,310
pixels; whole-image mean 0.00019835. Static visibility temporal RMS 0.00125262;
p95 temporal range 1/255. Direct-source display MAE 0.0002070, median/p95 display
relative difference ~0 / 0.008547, mean ratio 1.000040. Beauty display MAE
0.00063294, mean ratio 0.999681. These are diagnostic PNG measurements, not
unquantized HDR or physical multi-bounce-reference error. Inspected validation
logs have no Vulkan validation/required graph errors. Mode, camera and extent
guards passed. The independent 64-query camera/light sweep preserves world
history on camera changes; light changes reset epochs and mark probes dirty.

The harness reuses RuntimeClient only for continuous capture/sample loops absent
from MCP. All launches/readiness/visibility checks use MCP and PID-owned GLFW30.
Temporary layout now permits exact 1080p at a 2316x1327 client area on Default.
Added a controlled two-room level with a 0.05 m double-sided partition: the
sealed, non-emissive right chamber has an analytic zero-transport expectation
with the only light confined to the left chamber. This gives a PT-off leakage
check; doors/moving occluders are exercised by moving the partition away.

## Motion, isolation, compatibility and traversal checks

The reconstructed camera/light sweep matches the full-resolution raster source
with display MAE 0.000193–0.000218 in early lit frames (zero with light away).
World reset count remains 1 through camera translation/rotation/return; lighting
changes advance it 2/3/4 and restore all 12,288 attempted probes. Shadow resets
advance 3 ->4/5/6 for light changes. This is a discrete-motion check, not proof
of every continuously animated/deformed workload.

The sealed two-room fixture has zero direct-source radiance in its dark room.
Whole-image approximate linear irradiance (inverse diagnostic Reinhard mapping):
closed dark 0.00547144, lit 14.30053, reopened 6.86011, closed again 0.00553937.
Dark/lit mean ratio is 0.03826%, below the proposed 5% leakage threshold; the
largest dark sample is 0.41667, or 2.91% of the lit mean. Residual corner leakage
is visible and recorded rather than claimed physically zero. Closing the moved
partition drops mean to 0.06838 in the early capture and returns to the dark
reference after settling. This analytic isolation test does not establish
unrestricted multi-bounce accuracy.

The off-screen Debug sequence confirms independent light response, unchanged
world reset count across camera movement (3 ->3), and dirty occluder refresh
(11,776 dirty in the early sample). An out-of-volume capture exercises fallback.
Its wall-clock timings are diagnostic only: the optimized rebuild overlaps this
Debug correctness sequence, so no response-time performance claim uses them.

Debug OpenGL Cornell: requested mode 3/effective mode 2; no world or area trace,
PT false, no required failure. Canonical Debug Vulkan Sponza: textures resident
469,882,996 bytes, field active/initialized 12,288, PT false; scene/base-color
captures exported. Selected logs show no Vulkan validation errors.

Temporarily loaded the original shared shader from 5ef166e in a fresh Debug
runtime, then closed it and restored the committed bytes. Canonical 1080p,
frozen-sequence Sponza diagnostics (hit class, steps, probe acceptance) are
pixel-identical: zero differing pixels in all three images. No permanent
rendering-code edit was made.

RelWithDebInfo application rebuild passes before optimized sampling. GPU:
RTX 4070 Laptop, driver 617.42 (Windows 32.0.16.1742), 8,188 MiB dedicated memory.
Between windows nvidia-smi reports P0, 2175 MHz graphics/8001 MHz memory, 60 C.
These are contextual snapshots, not locked clocks. No builds/tests overlap the
optimized performance windows. Sampler rejects camera/extent/definition/epoch/
residency changes, minimized windows, incomplete GPU coverage or PT activation.

## Optimized response and 259-light stability follow-up

The initial optimized response exports still suffered bytewise unbuffered
SocketIO.readline overhead. Extended the existing RuntimeClient owner with an
optional buffering argument (default remains 0) and explicit write flush; only
the latency operation opts into 64 KiB buffering/TCP_NODELAY. Previous matched
performance windows retain the original reader behavior. Placement passes and
live buffered requests/captures succeed. No rendering code changes.

Buffered off-screen check at full 1080p (256-pixel diagnostic export): fixed
floor ROI x=25–75%, y=65–90%, red channel mean reaches 1.05486 of the settled
light-step delta by the first completed capture, <=0.437 s and 17 completed GPU
frames from the submitted-frame origin. All subsequent measured ROI means stay
within 10% of the reference. This meets only the selected receiver's mean-energy
response criterion. First-frame relative spatial RMS error is 0.14193; first
sample below 0.1 completes by 1.578 s. Mean response is not per-pixel convergence
or a direct measurement of every probe at an externally fixed 60 Hz.

A fast early occluder snapshot precedes its propagated epoch change (reset 3);
a later snapshot reaches reset 4. The slower Debug/initial optimized sequences
already observe immediate dirty frames after propagation. Outside-volume world
coverage is exactly zero in the capture, while camera movement retains the field.

The 259-light workload admits all 259 lights in both direct source and world
hit lighting, with zero omissions. Four settled TAA-off diagnostic captures
have display temporal RMS 0.03459 in indirect irradiance and 0.01438 in scene
color (p95 temporal ranges 0.15686 / 0.06667). This stresses stochastic variance;
a matched screen-only control is being collected before attributing its cause.
No universal temporal-quality acceptance is claimed.

## Scope correction: Cornell PT versus GI5 only

The user says only Cornell Box PT/GI5 quality and performance are needed.
This explicitly permits temporary PT reference runs; other additional tests
stop. Existing broader data remains evidence, not the focus of the final report.
The supplemental screen control completed its three timing windows, but exited
before image capture. Its log reports conservative texture-budget rejection
on a later viewport change, followed by zero live RT resources at teardown.
All accepted sampling windows retained exact 1920x1080 and no required failure;
no causal attribution is made for the resize. The incomplete fluctuation control
is not used to attribute the 259-light noise. No memory cap is raised.

Proceed with matched Cornell TAA-off GI5/PT1/PT4 windows and converged PT images,
then restore PT disabled. No additional Sponza runtime is planned.

## Final Cornell Box PT/GI5 comparison

Per the narrowed request, use only `level/gi2_cornell.level`, camera
(0,2.65,5.5), pitch/roll 0, yaw -90, FOV 52, exact 1920x1080, RelWithDebInfo
Vulkan, normal optimized policy, TAA off. Original geometry/materials and the
single ceiling rectangle remain matched; no exposure adjustment, image alignment
or production tuning is applied. No builds/tests overlap these timing windows.
PT uses raw reconstruction, all-light sampling and eight continuation bounces.
GI5 uses current 256 screen directions/16 fallback rays, 512x128 world rays and
16-sample half-resolution reconstructed area visibility, with PT off.

One initial PT attempt is interrupted by camera rotation drift. Its first window
is preserved separately and excluded from final aggregates. After the user agrees
to keep the camera fixed, all final windows pass camera, viewport, mode, complete
GPU coverage, stable definition/residency and minimized-window guards. Each mode
has three windows of 120 distinct completed GPU observations after 120-frame
warm-up. These are sparse observations, not necessarily consecutive frames.

| Mode | Graph GPU median ms | Worst window GPU p95 ms | Frame median ms | Record CPU median ms |
| --- | ---: | ---: | ---: | ---: |
| PT raw 1 spp/frame | 3.880 | 3.891 | 9.862 | 0.158 |
| PT raw 4 spp/frame | 12.255 | 12.630 | 12.246 | 0.179 |
| GI5, current tier | 9.464 | 9.834 | 9.980 | 0.811 |

Medians above are medians of the three window medians; p95 is the maximum of
three window p95s. GI5 uses 22.77% less graph GPU time than PT4, but costs 2.439x
PT1. Frame medians for PT1/GI5 are affected by the existing roughly 100 Hz pacing;
GPU-time ratios do not establish proportional application-FPS gains.

Quality references accumulate at least 4,708 and 8,264 samples, respectively.
The single GI5 frame is a settled native capture, not an offline averaged image.
Images: `cornell-pt-gi5-pt-reference-8192.png`, `cornell-pt-gi5-gi5-0.png` and
`cornell-pt-gi5-quality-comparison.png` under save/screenshots/validation.
The side-by-side crops the same x=350:1480 region of both 1080p images; no
brightness normalization is applied. Whole-room display MAE 0.023881, RMSE
0.031667, PSNR 29.988 dB. Earlier-versus-final PT reference display RMSE is
0.007236, so the reference still has residual sampling uncertainty.

Fixed display-domain ROI mean ratios GI5/PT: ceiling 0.835, back wall 1.091,
tall-box front 1.182, small-box front 1.493, lower floor/contact 1.231. GI5 has
flatter indirect shading, brighter shadowed box fronts/floor and a darker
ceiling; contact-shadow shape differs. These are quantized display measurements,
not HDR energy-error percentages. The comparison does not claim PT-equivalent
quality, equal quality per frame or moving-camera performance. The quality PT
image has accumulated >8k samples; timing entries are 1/4 spp per dispatch.

Raw comparison artifacts: build/cornell-pt-gi5-{pt1,pt4,gi5}-{1,2,3}.json,
reference capture metadata and build/cornell-pt-gi5-summary.json. Reproduction:
MCP-launch the optimized Cornell scene3d root for `compare_cornell.py --mode pt`,
then GI5 Cornell root for `--mode gi5`; both commands take the visible PID and
use the existing guarded RuntimeClient sampler. `report_cornell.py` generates
quality metrics and the comparison figure without launching an engine.

Finally verified Runtime PT enabled=false/active=false, world active=1 and
16 area samples, then closed the completed comparison normally. Restored the
original editor layout byte-for-byte. No engine rendering source changed.

## Changed files, ownership and completion checks

- Validation automation: tools/validation/gi5/{validate_gi5,report_gi5,
  compare_cornell,report_cornell}.py. Reuses existing RuntimeClient transport and
  owns only test variants, guards, measurements and analysis artifacts.
- tools/validation/r6/runtime_replay.py adds opt-in buffering with default behavior
  retained; buffered live requests and the unchanged-default comparison both pass.
- asset/level/gi5_thin_wall.level is the additional analytic validation fixture.
- This journal/spec, GI5 plan, GI roadmap, architecture status and project status
  record measured boundaries. Unrelated Live2D changes remain untouched.
- Optimized application rebuild passed. Python compilation, live guarded runs,
  image inspection, placement and scoped diff/link checks supply validation.
  Unchanged prior C++/graph test evidence is reused; no full CTest rerun.
- No new Render/RHI dependency, GPU owner, backend API or lifetime change. No
  generated image, benchmark, log or binary is intended for a commit.
- General GI5 acceptance remains open on the broader cost/payload/stress-quality
  findings and untested failure/reload/continuous-motion gates. Final user-facing
  comparison is restricted to the requested Cornell PT/GI5 results.
