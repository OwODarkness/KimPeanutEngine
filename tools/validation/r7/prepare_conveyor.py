"""Generate a parallel-slat conveyor baseline; import its OBJ files with AssetTool."""

from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "asset/model/taa_conveyor"
VARIANTS = {"fine": 0.012, "medium": 0.025, "coarse": 0.05}


def write(path, value):
    data = value if isinstance(value, str) else json.dumps(value, indent=2) + "\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != data:
        path.write_text(data, encoding="utf-8", newline="\n")


def conveyor(thickness):
    lines = ["# Parallel slats, separate lower rails and legs; metres.", "o Conveyor"]
    vertex_count = normal_count = beam_count = 0

    def box(center, size):
        nonlocal vertex_count, normal_count, beam_count
        x, y, z = center
        hx, hy, hz = [s / 2 for s in size]
        points = [(x-hx, y-hy), (x+hx, y-hy), (x+hx, y+hy), (x-hx, y+hy)]
        for depth in (z-hz, z+hz):
            lines.extend(f"v {px:.6f} {py:.6f} {depth:.6f}" for px, py in points)
        faces = [((3, 2, 1, 0), (0, 0, -1)), ((4, 5, 6, 7), (0, 0, 1)),
                 ((0, 1, 5, 4), (0, -1, 0)), ((1, 2, 6, 5), (1, 0, 0)),
                 ((2, 3, 7, 6), (0, 1, 0)), ((3, 0, 4, 7), (-1, 0, 0))]
        for indices, normal in faces:
            lines.append("vn " + " ".join(f"{n:.6f}" for n in normal))
            normal_count += 1
            ids = [vertex_count + i + 1 for i in indices]
            for triangle in ((ids[0], ids[1], ids[2]), (ids[0], ids[2], ids[3])):
                lines.append("f " + " ".join(f"{i}//{normal_count}" for i in triangle))
        vertex_count += 8
        beam_count += 1

    for i in range(48):
        box((0, 0, -2.32 + i * 4.64 / 47), (2.64, .04, thickness))
    # Frames sit outside and below the slats; no crossed or coplanar surfaces.
    for side in (-1, 1):
        box((side * 1.4, -.14, 0), (.12, .18, 4.8))
        for end in (-1, 1):
            box((side * 1.4, -.64, end * 2.0), (.12, .76, .12))
    return "\n".join(lines) + "\n", beam_count


def material(name, color, roughness=.85):
    write(ROOT / f"asset/material/taa_conveyor_{name}.material", {
        "version": 2, "shader": "../shader/pbr_gbuffer.shader",
        "surface": {"shading_model": "standard_pbr", "blend_mode": "opaque",
                    "cull_mode": "back", "double_sided": False},
        "parameters": {"base_color": [*color, 1], "metallic": 0,
                       "roughness": roughness, "occlusion": 1,
                       "emissive": [0, 0, 0, 1]}})


def mesh(name, model, material_name, position, rotation=(0, 0, 0), scale=(1, 1, 1)):
    return {"id": name, "name": name, "kind": "static_mesh", "model": model,
            "material": f"material/taa_conveyor_{material_name}.material", "casts_shadow": True,
            "transform": {"position": list(position), "rotation_degrees": list(rotation),
                          "scale": list(scale)}}


def main():
    counts = {}
    for variant, thickness in VARIANTS.items():
        source, beams = conveyor(thickness)
        write(SOURCE / f"conveyor_{variant}.obj", source)
        counts[variant] = {"slat_width_metres": thickness, "slats": 48, "boxes": beams,
                           "vertices": beams * 8, "triangles": beams * 12}
    for name, color in {"white": [.78, .81, .85], "dark": [.025, .03, .04],
                        "floor": [.18, .20, .23], "red": [.55, .065, .035],
                        "blue": [.035, .12, .50]}.items():
        material(name, color)
    objects = []
    variants = list(VARIANTS)
    for row in range(6):
        for col in range(4):
            variant = variants[(col + row) % 3]
            yaw = (-8, 0, 8)[(col + row) % 3]
            objects.append(mesh(f"Conveyor row {row:02} lane {col:02} {variant}",
                                f"model/taa_conveyor/conveyor_{variant}.obj", "white",
                                ((col - 1.5) * 4.2, 1.05, -row * 6.0), (0, yaw, 0)))
    panel_count = len(objects)
    plane = "model/brickwall/floor.obj"
    objects += [mesh("Gallery floor", plane, "floor", (0, 0, -13), scale=(3, 1, 7.4)),
                mesh("Dark rear backdrop", plane, "dark", (0, 5.5, -37), (90, 0, 0), (3, 1, 1.7)),
                mesh("Red GI wall", plane, "red", (-10.5, 3.5, -13), (0, 0, -90), (1, 1, 7.4)),
                mesh("Blue GI wall", plane, "blue", (10.5, 3.5, -13), (0, 0, 90), (1, 1, 7.4))]
    camera_position, camera_rotation = [0, 21.8, 10], [-40.3, -94.4, 0]
    objects.append({"id": "conveyor_camera", "name": "Conveyor Baseline Camera", "kind": "camera",
                    "transform": {"position": camera_position, "rotation_degrees": camera_rotation,
                                  "scale": [1, 1, 1]}, "projection": "perspective",
                    "near_plane": .2, "far_plane": 180, "field_of_view_degrees": 58,
                    "enabled": True, "priority": 0})
    objects.append({"id": "sun", "name": "Gallery key", "kind": "directional_light",
                    "direction": [-.35, -1, -.45], "color": [1, .96, .90],
                    "intensity": 8, "enabled": True, "casts_shadow": True})
    for row in range(3):
        objects.append({"id": f"fill_{row}", "name": f"Gallery fill {row}", "kind": "point_light",
                        "position": [(-1 if row % 2 else 1) * 4, 8, -row * 12],
                        "color": [1, .94, .84], "intensity": 90, "range": 18,
                        "enabled": True, "casts_shadow": True})
    write(ROOT / "asset/level/taa_conveyor.level", {
        "version": 1, "environment": {"texture": "texture/hdr/qwantani_dusk_2_puresky_4k.hdr",
                                      "ibl_intensity": .25}, "objects": objects})
    write(Path(__file__).with_name("conveyor_fixture.json"), {
        "schema": "kimpeanut.r7.conveyor_fixture.v1", "level": "level/taa_conveyor.level",
        "pipeline": "pipeline/gi5.renderpipeline", "graphics_api": "vulkan",
        "path_tracing": False, "hybrid_ray_query_shadows": True, "temporal_aa": True,
        "history_weight": .9, "camera_near_plane": .2, "camera_far_plane": 180,
        "minimum_component_clearance_metres": .02, "camera_actor": "Conveyor Baseline Camera",
        "camera_position": camera_position, "camera_rotation": camera_rotation,
        "overview_position": [13, 12, 14], "overview_rotation": [-21, -116, 0],
        "camera_strafe_offsets": [0, .006, .012, .018, .024, .030, .036, .042],
        "settle_frames": 64, "conveyor_instances": panel_count, "models": counts,
        "scope": "Current RTGI/TAA baseline; no temporal reconstruction changes."})
    print(json.dumps({"conveyors": panel_count, "models": counts, "objects": len(objects)}))


if __name__ == "__main__":
    main()
