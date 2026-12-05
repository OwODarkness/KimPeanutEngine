{
  "version": 1,
  "variants": [
    {
      "name": "bound",
      "defines": [
        "KP_WORLD_PASS 2"
      ]
    }
  ],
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
      "file": "world_irradiance.frag",
      "entry": "main",
      "defines": []
    }
  ]
}
