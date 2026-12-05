{
  "version": 1,
  "variants": [
    {
      "name": "bound",
      "defines": [
        "KP_PROBE_PASS 4"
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
      "file": "screen_probe_gather.frag",
      "entry": "main",
      "defines": []
    }
  ]
}
