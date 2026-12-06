"""Prepare deterministic CG0 sources/levels; run AssetTool separately."""

from __future__ import annotations

import copy
import hashlib
import itertools
import json
import math
import struct
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
SOURCE = ROOT / "asset/model/threedscans_animals"
CLAY = "material/cluster_geometry_clay.material"


def write(path, value):
    data = value if isinstance(value, bytes) else (json.dumps(value, indent=2) + "\n").encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def multiply(a, b):
    return [sum(a[r + k * 4] * b[k + c * 4] for k in range(4))
            for c in range(4) for r in range(4)]


def camera(position, target, fov=40):
    delta = [b - a for a, b in zip(position, target)]
    pitch = math.degrees(math.atan2(delta[1], math.hypot(delta[0], delta[2])))
    yaw = math.degrees(math.atan2(delta[2], delta[0]))
    return {"position": position, "rotation_degrees": [pitch, yaw, 0], "fov": fov}


def mesh_object(name, model, position=(0, 0, 0), scale=1):
    return {"id": name, "name": name, "kind": "static_mesh", "model": model,
            "material": CLAY, "materials": [CLAY] * 5, "casts_shadow": False,
            "transform": {"position": list(position), "rotation_degrees": [0, 0, 0],
                          "scale": [scale] * 3}}


def level(name, objects, pose):
    view = {"id": "main_camera", "name": "CG0 Camera", "kind": "camera",
            "transform": {"position": pose["position"],
                          "rotation_degrees": pose["rotation_degrees"], "scale": [1, 1, 1]},
            "projection": "perspective", "near_plane": 0.02, "far_plane": 200,
            "field_of_view_degrees": pose["fov"], "enabled": True, "priority": 0}
    light = {"id": "sun", "name": "CG0 Key", "kind": "directional_light",
             "direction": [-0.4, -1, -0.3], "color": [1, 0.95, 0.86],
             "intensity": 3, "casts_shadow": False}
    value = {"version": 1,
             "environment": {"texture": "texture/hdr/qwantani_dusk_2_puresky_4k.hdr",
                             "ibl_intensity": 0.4},
             "objects": objects + [view, light]}
    write(ROOT / "asset/level" / (name + ".level"), value)
    return value


def isolate(document, mesh_index, filename):
    identity = [float(i % 5 == 0) for i in range(16)]
    matrices = []

    def visit(index, parent):
        node = document["nodes"][index]
        world = multiply(parent, node.get("matrix", identity))
        if node.get("mesh") == mesh_index:
            matrices.append(world)
        for child in node.get("children", []):
            visit(child, world)

    for index in document["scenes"][0]["nodes"]:
        visit(index, identity)
    if len(matrices) != 1:
        raise ValueError("Expected one source instance for isolated animal")
    value = copy.deepcopy(document)
    value["meshes"] = [copy.deepcopy(document["meshes"][mesh_index])]
    value["nodes"] = [{"mesh": 0, "matrix": matrices[0]}]
    value["scenes"] = [{"nodes": [0]}]
    value["scene"] = 0
    write(SOURCE / filename, value)
    primitive = value["meshes"][0]["primitives"][0]
    accessor = value["accessors"][primitive["attributes"]["POSITION"]]
    corners = []
    for xyz in itertools.product(*zip(accessor["min"], accessor["max"])):
        corners.append([sum(matrices[0][r + k * 4] * xyz[k] for k in range(3))
                        + matrices[0][r + 12] for r in range(3)])
    bounds = [[min(p[i] for p in corners) for i in range(3)],
              [max(p[i] for p in corners) for i in range(3)]]
    return value["accessors"][primitive["indices"]]["count"] // 3, bounds


def topology(positions, indices):
    edges = Counter()
    geometric = Counter()
    for start in range(0, len(indices), 3):
        tri = indices[start:start + 3]
        if len(set(tri)) != 3 or any(i < 0 or i >= len(positions) for i in tri):
            raise ValueError("Malformed triangle in fixture")
        for a, b in zip(tri, tri[1:] + tri[:1]):
            edges[tuple(sorted((a, b)))] += 1
            geometric[tuple(sorted((tuple(positions[a]), tuple(positions[b]))))] += 1
    return {"triangles": len(indices) // 3,
            "indexed_boundary_edges": sum(n == 1 for n in edges.values()),
            "geometric_boundary_edges": sum(n == 1 for n in geometric.values()),
            "nonmanifold_geometric_edges": sum(n > 2 for n in geometric.values()),
            "source_triangle_ids": list(range(len(indices) // 3))}


def analytics():
    blob = bytearray()
    doc = {"asset": {"version": "2.0", "generator": "KimPeanut CG0 deterministic fixture"},
           "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [],
           "materials": [{"name": "CG0 Clay"}], "accessors": [], "bufferViews": []}
    cases = []

    def accessor(values, kind, component, width, bounds=False):
        while len(blob) % 4:
            blob.append(0)
        offset = len(blob)
        flat = [x for row in values for x in row] if width > 1 else values
        blob.extend(struct.pack("<" + ("f" if component == 5126 else "I") * len(flat), *flat))
        view = len(doc["bufferViews"])
        doc["bufferViews"].append({"buffer": 0, "byteOffset": offset, "byteLength": len(blob) - offset})
        item = {"bufferView": view, "componentType": component, "count": len(values), "type": kind}
        if bounds:
            item.update(min=[min(v[k] for v in values) for k in range(width)],
                        max=[max(v[k] for v in values) for k in range(width)])
        result = len(doc["accessors"])
        doc["accessors"].append(item)
        return result

    def add(name, positions, indices, uvs=None, reason="", admission="eligible", normals=None, material_ids=None):
        normals = normals or [[0, 1, 0] for _ in positions]
        uvs = uvs or [[p[0], p[2]] for p in positions]
        attributes = {"POSITION": accessor(positions, "VEC3", 5126, 3, True),
                      "NORMAL": accessor(normals, "VEC3", 5126, 3),
                      "TEXCOORD_0": accessor(uvs, "VEC2", 5126, 2)}
        material_ids = material_ids or [0] * (len(indices) // 3)
        primitives = []
        for material in sorted(set(material_ids)):
            subset = [index for triangle, mid in enumerate(material_ids) if mid == material
                      for index in indices[triangle * 3:triangle * 3 + 3]]
            primitives.append({"attributes": attributes, "indices": accessor(subset, "SCALAR", 5125, 1),
                               "material": material, "mode": 4})
        index = len(doc["meshes"])
        doc["meshes"].append({"name": name, "primitives": primitives})
        doc["nodes"].append({"mesh": index, "translation": [(index % 4) * 1.5, 0, -(index // 4) * 1.5]})
        doc["scenes"][0]["nodes"].append(index)
        cases.append({"name": name, "purpose": reason, "expected_admission": admission,
                      "positions": positions, "indices": indices, "uvs": uvs,
                      "normals": normals, "material_ids": material_ids,
                      "oracle": topology(positions, indices)})

    positions = [[x / 8 - .5, .08 * math.sin(x * .7) * math.sin(z * .7), z / 8 - .5]
                 for z in range(9) for x in range(9)]
    indices = []
    for z in range(8):
        for x in range(8):
            a = z * 9 + x
            indices.extend([a, a + 10, a + 1, a, a + 9, a + 10])
    add("regroup_patch", positions, indices, reason="Shared edges and changing interior group borders")
    quad = [[-.5, 0, -.5], [.5, 0, -.5], [.5, 0, .5], [-.5, 0, .5]]
    add("open_boundary", quad, [0, 2, 1, 0, 3, 2], reason="Open source edges stay open, no new cracks")
    seam = [[-.5, 0, -.5], [0, 0, -.5], [0, 0, .5], [-.5, 0, .5],
            [0, 0, -.5], [.5, 0, -.5], [.5, 0, .5], [0, 0, .5]]
    add("uv_seam", seam, [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6],
        uvs=[[0, 0], [1, 0], [1, 1], [0, 1]] * 2, reason="Distinct attribute wedges share geometric seam")
    add("thin_gap", quad + [[x, y + .02, z] for x, y, z in quad],
        [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6], reason="Disconnected sheets separated by 0.02 units")
    add("terminal_triangle", [[-.5, 0, -.5], [.5, 0, -.5], [0, 0, .5]], [0, 2, 1],
        reason="Strict simplification can terminate without one root meshlet")
    add("nonmanifold", [[-.5, 0, 0], [.5, 0, 0], [0, 0, .5], [0, .2, -.5], [0, -.2, -.5]],
        [0, 2, 1, 0, 1, 3, 0, 4, 1], reason="Three triangles share one edge; diagnose/fallback", admission="fallback")
    add("normal_seam", seam, [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6],
        normals=[[0, 1, 0]] * 4 + [[0, .8, .6]] * 4,
        reason="Coincident seam positions with different source normals")
    doc["materials"].append({"name": "CG0 Second Material"})
    add("material_seam", seam, [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6],
        material_ids=[0, 0, 1, 1], reason="Two material sections must retain their shared source border")
    doc["buffers"] = [{"uri": "cg0_analytic.bin", "byteLength": len(blob)}]
    write(SOURCE / "cg0_analytic.bin", bytes(blob))
    write(SOURCE / "cg0_analytic.gltf", doc)
    write(HERE / "cg0_topology.json", {"schema": "kimpeanut.cg0.topology.v1", "cases": cases,
          "source": "model/threedscans_animals/cg0_analytic.gltf",
          "sha256": digest(SOURCE / "cg0_analytic.gltf"),
          "binary_sha256": digest(SOURCE / "cg0_analytic.bin"),
          "invalid_input_cases": ["out_of_range_index", "nan_position", "truncated_product", "cyclic_group_link"],
          "notes": "Input topology oracle only. No cooked clusters or valid-cut result is asserted."})
    assert cases[0]["oracle"]["indexed_boundary_edges"] == 32
    assert cases[2]["oracle"]["indexed_boundary_edges"] == 8
    assert cases[2]["oracle"]["geometric_boundary_edges"] == 6
    assert cases[3]["oracle"]["geometric_boundary_edges"] == 8
    assert cases[5]["oracle"]["nonmanifold_geometric_edges"] == 1


def main():
    document = json.loads((SOURCE / "animals.gltf").read_text())
    baseline = json.loads((HERE / "animals_fixture.json").read_text())
    if digest(SOURCE / "animals.gltf") != baseline["source_sha256"]:
        raise ValueError("Animals source manifest mismatch")
    if digest(SOURCE / "animals.gltf.bin") != baseline["binary_sha256"]:
        raise ValueError("Animals binary manifest mismatch")
    rhino_triangles, rhino_bounds = isolate(document, 0, "cg0_rhino.gltf")
    goat_triangles, goat_bounds = isolate(document, 3, "cg0_goat.gltf")
    analytics()
    targets = {
        "dense": ([.75, -.15, -.75], [3.8, 2.6, 3.8]),
        "isolated": ([0, -.05, 0], [1.6, 1.0, 2.2]),
        "many": ([0, -.1, 0], [0, 14, 22]),
        "analytic": ([2.25, 0, -.75], [5.8, 4.5, 6.8]),
    }
    objects = {
        "dense": [mesh_object("CG0 Animals", "model/threedscans_animals/animals")],
        "isolated": [mesh_object("CG0 Rhino", "model/threedscans_animals/cg0_rhino")],
        "many": [mesh_object(f"CG0 Goat {i:03}", "model/threedscans_animals/cg0_goat",
                             ((i % 16 - 7.5) * 1.2 - 2.25, 0, (i // 16 - 7.5) * 1.2 + 2.25))
                 for i in range(256)],
        "analytic": [mesh_object("CG0 Analytic Cases", "model/threedscans_animals/cg0_analytic")],
    }
    fixtures = {}
    for name, (target, position) in targets.items():
        pose = camera(position, target, 50 if name == "many" else 40)
        filename = "cg0_" + name
        value = level(filename, objects[name], pose)
        level_path = ROOT / "asset/level" / (filename + ".level")
        if name == "dense":
            level_path = ROOT / "asset/level/threedscans_animals.level"
            value = json.loads(level_path.read_text())
        path = []
        for frame, label, scale in [(0, "overview", 1), (120, "approach", .75),
                                    (240, "close", .5), (360, "return", 1)]:
            pos = [t + (p - t) * scale for p, t in zip(position, target)]
            path.append({"completed_frame_offset": frame, "label": label,
                         **camera(pos, target, pose["fov"]),
                         "rotation_degrees": value["objects"][-2]["transform"]["rotation_degrees"]})
        fixtures[name] = {"level": "level/" + level_path.name,
                          "camera_name": value["objects"][-2]["name"],
                          "camera": value["objects"][-2], "camera_path": path,
                          "object_count": len(objects[name]), "instance_scale": 1,
                          "expected_source_triangles": {"dense": 8267234, "isolated": rhino_triangles,
                                                        "many": 256 * goat_triangles, "analytic": 150}[name],
                          "shadow_maps": name == "dense", "level_sha256": digest(level_path)}
    fixtures["isolated"]["bounds"] = rhino_bounds
    fixtures["many"]["unique_geometry_triangles"] = goat_triangles
    fixtures["many"]["source_bounds"] = goat_bounds
    manifest = {"schema": "kimpeanut.cg0.fixtures.v1", "viewport": [1920, 1080],
                "pipeline": "pipeline/raster.renderpipeline", "ray_tracing": False,
                "temporal_aa": False, "screen_space_ao": False, "fog": False,
                "shadows": False, "instancing": True, "fixtures": fixtures,
                "sources": [{"path": "model/threedscans_animals/" + n,
                             "sha256": digest(SOURCE / n)}
                            for n in ["cg0_rhino.gltf", "cg0_goat.gltf", "cg0_analytic.gltf", "cg0_analytic.bin"]]}
    write(HERE / "cg0_fixtures.json", manifest)
    print(json.dumps({"fixtures": {k: v["expected_source_triangles"] for k, v in fixtures.items()},
                      "topology_cases": 8,
                      "import_sources": [x["path"] for x in manifest["sources"] if x["path"].endswith(".gltf")]}))


if __name__ == "__main__":
    main()
