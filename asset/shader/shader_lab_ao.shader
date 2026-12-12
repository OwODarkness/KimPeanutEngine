{
    "version": 1,
    "variants": [{"name": "bound", "defines": ["KP_AO_FILTER_RADIUS 1"]}],
    "shaders": [
        {"stage": "vertex", "format": "glsl", "file": "gbuffer_debug_view.vert", "entry": "main", "defines": []},
        {"stage": "fragment", "format": "glsl", "file": "screen_space_ao_filter.frag", "entry": "main", "defines": []}
    ]
}
