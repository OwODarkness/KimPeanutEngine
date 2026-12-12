# Transparent surfaces and underwater lighting

## Scope and acceptance

Use the existing alpha classification to draw overlapping tinted mesh
sections. Opaque geometry occludes them. The second fixture places solid
Cornell geometry inside a moving, light-absorbing body of water. Compare
both backends, verify graph order and independent frozen captures, and
check the existing Sponza and water roots.

## Plan and ownership

1. Reuse MaterialAssetResolver, SceneDrawListBuilder and SceneDrawRecorder
   for StandardPbr alpha sections. They are currently classified and then
   dropped from the opaque G-buffer draws. Record a stable back-to-front
   pass using sampled opaque depth. Load the HDR attachment in place after
   lighting using the pattern in HeightFogPass. Do not sample and write
   the same HDR image.
2. Reuse WaterTankPass and its submission gate for a second surface
   consumer with a graph-declared HDR image, depth, albedo and normals.
   Physics owns the wave excitation variant. Render owns optical transport,
   reconstruction and composition. Asset owns program preparation.
3. Exercise isolated panes and an underwater Cornell box with actual scene
   meshes. Keep the roots opt-in so earlier graphs and the opaque path stay
   stable. Verify that culling, overlap order and water depth are visible.

The bgfx 19-oit sample (oit.cpp, blob 4c720d8a09efd93e95ce7a0f8762ed0320849fd5)
compares sorted blending against separate accumulation and revealage
attachments. This first slice uses ordered draws without those extra targets.
It cannot solve cyclic overlap within a single section. The volume has a
bounded height field and screen-space refraction. It cannot reconstruct
geometry hidden outside the camera's depth buffer.
