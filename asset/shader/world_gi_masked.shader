{
  "version": 1,
  "variants": [
    {
      "name": "bound",
      "defines": [
        "KP_SSGI_TRACE 1",
        "KP_SSGI_MASKED 1",
        "KP_WORLD_GI 1"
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
      "file": "screen_space_gi.frag",
      "entry": "main",
      "defines": []
    }
  ]
}
