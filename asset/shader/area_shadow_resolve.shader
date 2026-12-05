{
  "version": 1,
  "shaders": [
    {
      "stage": "vertex",
      "format": "glsl",
      "file": "gbuffer_debug_view.vert",
      "entry": "main",
      "defines": []
    },
    {
      "stage": "fragment",
      "format": "glsl",
      "file": "area_shadow.frag",
      "entry": "main",
      "defines": [
        "KP_AREA_TRACE 0"
      ]
    }
  ]
}
