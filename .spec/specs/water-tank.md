# Water tank

## Goal and plan

Reproduce the reference's free surface, rabbit impact, refraction and glass
silhouette in a camera-driven tank. Keep the ordinary raster path unchanged.

1. Add an opt-in scene pipeline with two nonlinear shallow water steps and
   a surface draw. Grid state persists only after an accepted submission.
2. Shade a transparent tank, the displaced waterline and a posed white rabbit.
   Use the same body pose for displacement and visible geometry. Use a moving
   perspective camera and a warm wooden tabletop against a blue studio wall.
3. Verify graph bindings and evolution, the impact, reflection and waterline
   from the running editor on Vulkan and OpenGL. Check that normal raster
   rendering still works. Keep timing claims out of Debug evidence.

## Boundaries and reuse

Reviewed TemporalAaPass and its submit gate, GiComposePass fullscreen bindings,
terrain's erosion evaluator, the existing graph catalog and frame providers.
Terrain's static CPU bake is separate from this frame-driven GPU surface.
There was no shared physics target. Physics owns the solver kernel, grid
parameters, time integration and prescribed body motion. WaterTankPass
binds the step data, holds the three GPU targets and commits the simulation
only when the graph submission succeeds. Graphics retains GPU allocation
and execution. The shader stays in Asset's shader tree under physics for
the standard preparation path. No worker is needed for the two CPU samples.
An optional predict.freeze_frame advances at a fixed 60 Hz to a reproducible
frame in the first cycle and holds it for inspection.
The scene is a purpose-built tank study with a prescribed body trajectory.
A single-valued height field cannot resolve overturning volumes or air pockets.

Godot demo projects, master, compute/texture/water_plane/water_plane.gd
(blob 839212e2ef6f34c431529504bd3cabeab7cb2e63) and water_compute.glsl
(blob bf7ffeed0ed06bc6b90ce290eecf7d238ea47490) separate feedback textures
from the water material. Here the state carries height and horizontal momentum
and uses native graph passes across both APIs. See the
[shallow water equations](https://www.clawpack.org/riemann_book/html/Shallow_water.html)
for the depth-averaged conservation model.
