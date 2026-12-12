# Conveyor geometry and motion baseline — 2026-12-11

## Final scope and placement

The user first supplied crossed lattice, then explicitly replaced it with
conveyors, reduced the count, approved the high camera view and requested a
moving baseline to expose jagging. The final source fixture has **24 conveyors**
and uses current GI5 with TAA enabled and PT disabled. Crossed models/level and
their generated source files were removed from this task; earlier captures stay
preserved as investigation artifacts.

Operation: generate separated solid slats and repeatable level/camera/motion data.
Inspected owners: R7 level schema/fixture, RG5 instancing fixture, CG0 preparation
script, LevelParser and native AssetTool imports. Reuse Level, standard PBR,
AssetTool archive publication and `pipeline/gi5.renderpipeline`. Generation stays
local in `tools/validation/r7/prepare_conveyor.py`; it has no runtime consumer or
GPU state. Asset owns source/products, Render owns prepared scene resources as
before. Placement checks before and after edits pass (asset-only paths).

## Files and contents

- `asset/model/taa_conveyor/conveyor_{fine,medium,coarse}.obj`: 48 parallel slats,
  two lower side rails and four legs. Each model has 54 disjoint closed boxes,
  432 source positions / 648 triangles. Slat widths: 12, 25 and 50 mm. There are
  no crossed bars, touching components or coplanar overlaps.
- `asset/level/taa_conveyor.level`: four lanes × six rows, wider spacing, four
  room surfaces, one camera, one directional and three point lights. 33 objects,
  15,560 authored triangles including the room.
- `asset/material/taa_conveyor_{white,dark,floor,red,blue}.material`: matte
  untextured surfaces; colored walls provide an RTGI bounce consumer.
- `tools/validation/r7/{prepare_conveyor.py,conveyor_fixture.json,conveyor_motion.py}`:
  deterministic sources, accepted camera and bounded timed replay.
- `.gitignore`: narrow exceptions for this fixture's sources/materials.

Accepted camera: position `[0, 21.8, 10]`, rotation `[-40.3, -94.4, 0]`, 58° FOV,
0.2 m near / 180 m far. The user approved the live framing. Preserve it.

Regenerate with `python tools/validation/r7/prepare_conveyor.py`, then import each
`model/taa_conveyor/conveyor_<variant>.obj` through
`tools/asset-import.bat import <source>`. Runtime launch arguments:
`--mode scene3d --graphics-api vulkan --startup-level level/taa_conveyor.level
--render-pipeline pipeline/gi5.renderpipeline --agent-port 37373`.

## Validation

- Starting revision `c1a080af`; unrelated Live2D, Cornell and archive changes
  existed before this task. They remain preserved. Imports add local archive
  rows/products; the archive was already dirty and is not staged or committed.
- All three native imports pass. Initial sandbox publication was denied access;
  approved external AssetTool publication passed.
- Generator, unique IDs, expected counts and Python compile checks pass.
  Geometry checks verify outward/nondegenerate faces, two indexed triangles per
  edge, and pairwise disjoint component AABBs. All variants pass.
- Sequential Debug and RelWithDebInfo engine builds pass. Later static-TAA
  behavior changes and its focused tests are recorded separately in
  [the static investigation](2026-12-11-conveyor-static-taa.md).
- MCP native runs confirm GI requested/effective mode 3, PT off, TAA on, complete
  tracked residency and no required graph failure. Runtime triangles: 15,560.
  Visible GLFW30/Default/foreground checks pass. Final display uses RelWithDebInfo.
- Captures under `save/screenshots/validation/` include
  `conveyor24-high-static-window.png`, `conveyor24-motion-start.png`,
  `conveyor24-moving-baseline-frame.png` and `conveyor24-motion-end.png`.
- `python tools/validation/r7/conveyor_motion.py --pid 916 --record --seconds 6`
  completed with 309 updates over 6.046 s. It holds still, moves on world X with
  `x=0.8*sin(2*pi*t/6)`, returns and settles. TAA/GI5 stay enabled; PT stays off.
  Before/moving/after snapshots have no required graph failure. Camera returns
  to the accepted view. No builds/tests ran during this replay.
- Timed continuous replay is not exposed by MCP. After MCP launch/configuration,
  its client was disconnected and the existing local JSON-lines transport was
  used for this bounded operation. Reconnected MCP afterward. Normal captures,
  startup and inspection use MCP.
- Motion artifacts: `save/diagnostics/conveyor-motion/report.json`,
  `taa-on-motion-baseline.mp4` (30 Hz, lossless H.264 4:4:4, 10.5 s including
  holds), viewport-only `taa-on-motion-baseline-viewport.mp4`, and a cropped GIF
  preview. This is a screen recording, not a GPU-linear quality reference.

## Observations and limits

Motion visibly restores strong moiré bands and broken slat coverage. This is the
requested baseline, not a motion-quality fix. During replay the renderer submits
more frames than camera commands (620 frames / 309 updates); stationary sample
count at the final moving observation is 1, versus 64 before/after. This exposes
a follow-up: the stationary optimization can admit short inter-update holds;
its settle gate needs investigation alongside moving coverage rejection.

An earlier on/off/on lattice replay was interrupted when the engine lost
foreground; it is not accepted motion evidence. A large-reference resize hit
the existing conservative graph texture budget. `level.reload` reused cached
Level data, so a fresh launch was used to apply the final 24-object arrangement.
Earlier render-capture timeouts completed after foreground was restored; final
scene-color captures succeed through MCP. No capture service code was changed.

No performance acceptance, universal alias-free claim or OpenGL acceptance is
made. Full CTest was not run; scoped Render tests and runtime evidence are in the
static investigation. Source/shader and lifetime impact are recorded there.
