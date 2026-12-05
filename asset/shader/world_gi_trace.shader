{
  "version": 1,
  "shaders": [
    {
      "stage": "raygen",
      "format": "glsl",
      "file": "ray_tracing_path_tracer.rgen",
      "entry": "main",
      "defines": [
        "KP_WORLD_GI 1"
      ]
    },
    {
      "stage": "miss",
      "format": "glsl",
      "file": "ray_tracing_path_tracer.rmiss",
      "entry": "main",
      "defines": [
        "KP_WORLD_GI 1"
      ]
    },
    {
      "stage": "visibility_miss",
      "format": "glsl",
      "file": "ray_tracing_visibility.rmiss",
      "entry": "main",
      "defines": [
        "KP_WORLD_GI 1"
      ]
    },
    {
      "stage": "closest_hit",
      "format": "glsl",
      "file": "ray_tracing_path_tracer.rchit",
      "entry": "main",
      "defines": [
        "KP_WORLD_GI 1"
      ]
    }
  ]
}
