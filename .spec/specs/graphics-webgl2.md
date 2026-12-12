# WebGL 2 RHI implementation

Follow the [W0–W5 plan](../../docs/graphics/.plan/WebGL2.md) and its
browser and native acceptance gates. Target one single-threaded canvas.
Keep desktop defaults, handle identity, API isolation and safe retirement.

The existing GLFW smoke application and OpenGL backend require desktop
entry points. Reuse the Graphics factory, validators and recorder contract.
Move concrete includes to backend composition. Keep GL ownership, fence
polling and recovery in WebGL 2. Use an example host for browser scheduling,
a Render pass for drawing and CPU products for recovery. No editor port.

Record actual builds, browser probes, skipped tests and scope differences
in the [journal](../journal/2026-12-12-graphics-webgl2.md).
