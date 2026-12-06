{
    "version": 1,
    "variants": [
        {"name": "bound", "defines": ["KP_TRIANGLE_DIAGNOSTIC 1", "KP_USE_BINDLESS 0", "KP_SCENE_INSTANCING 0"]},
        {"name": "instanced", "defines": ["KP_TRIANGLE_DIAGNOSTIC 1", "KP_USE_BINDLESS 0", "KP_SCENE_INSTANCING 1"]}
    ],
    "shaders": [
        {
            "stage": "vertex",
            "format": "glsl",
            "file": "pbr_gbuffer.vert",
            "entry": "main",
            "defines": []
        },
        {
            "stage": "fragment",
            "format": "glsl",
            "file": "pbr_gbuffer.frag",
            "entry": "main",
            "defines": []
        }
    ]
}
