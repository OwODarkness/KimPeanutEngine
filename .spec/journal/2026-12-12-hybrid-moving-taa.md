# Moving TAA on parallel conveyor slats

The existing resolve shader owns the change. A cross of five current HDR samples identifies brightness extrema across either axis. A bounded three-tap spatial filter acts across the stronger extremum as pixel speed increases. Reprojected history can still contribute at a subpixel coverage boundary when one of four neighboring history samples matches ID, depth and normal. Color comes from the original reprojected coordinate and is clipped to the current neighborhood. The fallback history weight has a 0.78 ceiling. Existing RGBA16F history alpha carries capped speed in pixels per frame. Speed agreement modulates edge history weight and decaying speed maintains history weight across brief camera holds. All GPU resources, descriptors and submission lifetimes retain their existing owners.

The initial spatial filter and speed weighting alone increased selected-conveyor RMS to 0.11788. The final revision added footprint validation and retained more history on short holds. The replay tool now tries both command submission orders when game/render phases differ and records the rejected frame profile. Existing exact-frame, pose, history-validity and cadence checks still apply.

| Debug Vulkan matched reference pilot, selected fine conveyor | Baseline | Hybrid |
|---|---:|---:|
| Moving versus converged luminance RMS | 0.11299 | 0.04492 |
| Gradient RMS | 0.07424 | 0.03022 |
| Reference edge gain | 0.96850 | 0.95494 |
| Equal-weight mean RMS across 24 conveyors | 0.07845 | 0.04641 |

Both captures used a 59-frame prelude, 0.006 m steps, X offset +0.15 m, 960×540, the same frozen reference, GI5 effective mode 3 and TAA enabled. All 24 IDs improved in both errors and retained gain above 0.8. The comparison covers one pose, speed and repeat. Report: `save/diagnostics/conveyor-reference/hybrid-motion-v2/comparison.json`.

The six-second RelWithDebInfo Vulkan replay at 1587×857 reduced selected-conveyor reprojected moving RMS from 0.03512 to 0.01697. All 24 IDs decreased. Baseline and candidate sampled 12 and 24 moving frames respectively with differing desktop focus/cadence. Static-window RMS was 0.00143 versus 0.00483, and post-motion settled RMS was 0.00129 versus 0.00142. These sparse control windows include GI noise and different jitter phases. Report: `save/diagnostics/conveyor-alias/hybrid-v2/metrics.json`.

Level 3 validation: Debug Vulkan compiled the shader during startup. The canonical textured Sponza run reached complete texture residency and GI mode 3, with TAA active and no required graph failure. Base-color and scene-color exports are `save/screenshots/validation/hybrid-taa-sponza-{base_color,scene_color}.png`. The previous captures have a different viewport width, so this is a smoke check. RelWithDebInfo engine build passed. Focused CTest selection `TemporalAaPassTest|TemporalAaStationaryHistoryTest` passed 6/6 and `python -m unittest discover -s tools/validation/r7 -p 'conveyor_*metrics_test.py'` passed 8/8. Placement and shader whitespace checks passed. No new C++ or backend dependencies.

Open validation: fast or independently moving objects, disocclusion trailing, a multi-pose repeated quality comparison, OpenGL, and GPU timing cost of the extra taps.
