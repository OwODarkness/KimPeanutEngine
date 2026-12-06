# Cluster Geometry Risks and Limits

**Status: CG4 Animals baseline has native evidence; broader CG5/CG6 risks remain.** [Roadmap](TODO.md).

Animals measurements show reduced GPU timed-pass cost but higher CPU recording
cost and unchanged actual frame time. Fully resident geometry adds about 419 MiB.
The conventional LOD baseline has nearly equal triangle count and lower CPU
cost; the GPU cut preserves more image fidelity at the measured fixed camera.
These observations do not establish a throughput win or arbitrary-input quality.

| Risk | Required response / acceptance owner |
| --- | --- |
| Independently simplified meshlets crack | Lock group borders, regroup across earlier interior boundaries, preserve refined-group provenance; CG1/CG3 structural and rendered coverage tests |
| Tight bounds break projected-error monotonicity | Keep transition bounds separate from culling bounds; test nested metrics and threshold equality; CG1/CG3 |
| Simplification cannot progress | Emit multiple terminal groups; do not assume one ultimate root or invoke destructive sloppy fallback; CG1 |
| UV seams/material borders disappear or shading changes | Attribute-aware strict cooking, section-border locks, textured seam fixtures and source comparison; CG1/CG5 |
| Nominal pixel error is treated as an image guarantee | Label the estimator approximate; validate silhouette/depth/normal/color separately; freeze measured tolerances in CG0 |
| GPU queue/command saturation produces holes | Capacity-proven whole-instance admission plus guarded appends and same-frame rescue; CG3/CG4 |
| One CPU call per selected cluster removes submission savings | Multi-draw per stable compatible bin, no per-frame CPU cut/readback; CG4/CG6 |
| Zero command tails cost too much | Measure worst-case bin capacity versus selected commands; stop performance promotion on failure; later count-buffer capability needs its own evidence |
| Existing buffer role or descriptor validation cannot express compute/indirect | Extend common creation, binding access, graph usage, stage visibility, limits and native mappings together; CG2 |
| LOD changes destabilize motion/TAA | Preserve previous-submitted transforms; mark changing/invalid surfaces for existing rejection; validate fly-throughs and threshold sweeps; CG5 |
| Original RT/shadow surfaces differ from raster LOD | Keep full off-screen geometry, report mismatch, restrict accepted error/material scope if necessary; CG5/CG6 |
| Fully resident LOD chain costs more than source mesh | Report exact payload plus backend allocations, admit against a budget, retain conventional fallback; CG0/CG3/CG6 |
| GI Hi-Z considers valid surfaces but hides empty coverage | Add explicit full-coverage semantics before occlusion; no reuse claim based only on interval validity; CG7 |
| Previous-frame occlusion rejects newly visible geometry | Same-frame two-phase recovery, cut/extent/revision invalidation, uncullable uncertain bounds; CG7 |
| Reference implementation/header changes | Pin revisions, hide APIs, include dependency/settings in cache key, validate license/build constraints; CG0/CG1 |

Initial admission excludes skinned/morphed/displaced geometry, masked/transparent
materials, nonuniform/sheared/mirrored transforms, unsupported vertex layouts,
and missing shader variants. Conventional rendering remains available. Static
mesh geometry may move rigidly once CG5 motion acceptance passes.

No streaming, lossy geometry compression, software rasterizer, visibility-buffer
material resolver, or mesh-shader backend is included. No full RT fidelity or
arbitrary-source watertightness is promised: pre-existing source holes and
nonmanifold edges are diagnosed, not silently repaired. The cooker must not
introduce new cracks on admitted fixtures.
