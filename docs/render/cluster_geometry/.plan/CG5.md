# CG5 — Materials, Motion, Picking, and Fallback

- Status: proposed. Dependencies: [CG4](CG4.md).
- Owners: existing Render material/draw/frame-history/picking/RT/shadow owners.
- Exit status: [roadmap](../TODO.md).

## Concrete outcome

Integrate the cluster consumer into ordinary scenes without replacing deferred
shading or dropping unsupported geometry. Keep admission explicit and preserve
existing owner boundaries. Core supports opaque static geometry with rigid
motion; no deformation or arbitrary material shader compatibility is implied.

## Plan

1. Add a named material vertex ABI variant for frame-instance-table access while
   preserving existing attributes and fragment parameters. Shader availability,
   layout revision and pass compatibility establish eligibility. Reuse ordinary
   textures/descriptors/material instances per stable bin; material overrides
   update mappings, not Asset IDs or shader-global mutable state.
2. Resolve one path for every source section before recording. Cooked section
   borders remain source-compatible when neighboring sections use conventional
   fallback. Unsupported alpha/masked, skinned, displaced, nonuniform/sheared/
   mirrored, custom-layout, or missing-variant content stays conventional.
   Explicitly test mixed materials and prevent scalar/instanced plus cluster
   double rendering. The existing instancing path remains enabled for fallback.
3. Supply current and previous-submitted rigid transforms through the instance
   table. Use existing camera jitter and velocity conventions. A geometry point
   can use its current local position with the previous rigid transform, but a
   changed surface/LOD can invalidate temporal correspondence. Integrate the
   existing temporal rejection contract; if it cannot identify those surfaces,
   conservatively invalidate the affected instance/history rather than pretend
   a reliable velocity exists. Do not create a second motion-history authority.
4. Carry stable source/picking identity independent of cluster or command order.
   Integrate selection mask/outline and depth-dependent editor picking through
   the same geometry mapping. A fallback full-source picking pass is allowed
   only if its surface mismatch is measured and meets frozen picking tolerances;
   otherwise implement the selected-cut picking consumer before CG5 acceptance.
5. Keep shadow-map and RT inputs conventional, with full off-screen casters and
   RT geometry. A camera-culled cut must not become the RT BLAS source. Measure
   raster versus shadow/RT surface mismatch on thin and grazing surfaces,
   including ray-query origin bias/self-intersection and GI contact. Restrict
   accepted LOD thresholds or fall back in affected modes when limits fail;
   document the actual mode. Do not hide this gap by disabling RT in every check.
6. Register owned settings/stats/debug views via existing Render controls, not
   a new command server or Editor dependency. Include actual mode, reasons,
   pixel error, source/selected work, memory, bins, queue bounds, and rescue count.
   CG0 freezes names; [usage](../usage.md) is updated with real interfaces.
7. Exercise scene create/update/delete, product reload, material changes, resize,
   renderer activation/rollback and rejected submissions. Validate that cached
   bins and resident generations follow source/material revisions correctly.

## TODO and acceptance

- [ ] Implement opaque ABI variants and exact material admission/bin key.
- [ ] Integrate single-path ownership with scalar/instanced fallback.
- [ ] Preserve rigid motion/jitter and temporal rejection on LOD transitions.
- [ ] Preserve picking/selection and stable source identity.
- [ ] Validate conventional shadow/RT/GI coexistence and enforce mismatch limits.
- [ ] Add real controls/metrics/debug views and document actual command names.
- [ ] Run targeted material, motion, picking, source-registry, RT snapshot,
  fallback and lifecycle consumer tests after preview.
- [ ] Capture Debug Vulkan dense and textured Sponza, mixed sections, moving
  camera/object, RT-on and PT-off ray-query modes, plus OpenGL fallback.

Exit requires observable actual cluster use on supported content, conventional
use with a reason on unsupported content, and no lost/doubled geometry. Builds
alone cannot close this stage; [CG6](CG6.md) adds integrated budget acceptance.
