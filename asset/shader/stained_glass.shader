{
    "version": 1,
    "variants": [{"name": "bound", "defines": ["KP_STAINED_GLASS 1"]}],
    "shaders": [
        {"stage": "vertex", "format": "glsl", "file": "transparent.vert", "entry": "main", "defines": []},
        {"stage": "fragment", "format": "glsl", "file": "stained_glass.frag", "entry": "main", "defines": []}
    ]
}
