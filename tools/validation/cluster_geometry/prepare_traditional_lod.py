"""Generate a static Animals mesh-LOD fixture using the pinned meshoptimizer DLL.

Build the unmodified dependency with MESHOPT_BUILD_SHARED_LIBS=ON, then pass
--library. Import the resulting glTF through KimPeanutAssetTool separately.
"""

from __future__ import annotations

import argparse
import copy
import ctypes as ct
import hashlib
import json
from collections import Counter
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "asset/model/threedscans_animals/animals.gltf"
OUTPUT = SOURCE.with_name("cg4_traditional_lod.gltf")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path, required=True)
    parser.add_argument("--triangles", type=int, default=462750)
    args = parser.parse_args()
    source = json.loads(SOURCE.read_text())
    raw = (SOURCE.parent / source["buffers"][0]["uri"]).read_bytes()
    instances = Counter()

    def visit(index):
        node = source["nodes"][index]
        if "mesh" in node:
            instances[node["mesh"]] += 1
        for child in node.get("children", []):
            visit(child)

    for index in source["scenes"][source.get("scene", 0)]["nodes"]:
        visit(index)
    total = sum(source["accessors"][p["indices"]]["count"] // 3 * instances[i]
                for i, mesh in enumerate(source["meshes"]) for p in mesh["primitives"])
    if not 0 < args.triangles < total:
        raise ValueError("Target must be between zero and the source triangle count")
    ratio = args.triangles / total
    library = ct.CDLL(str(args.library.resolve()))
    u32 = ct.POINTER(ct.c_uint32)
    f32 = ct.POINTER(ct.c_float)
    simplify = library.meshopt_simplifyWithAttributes
    simplify.restype = ct.c_size_t
    simplify.argtypes = [u32, u32, ct.c_size_t, f32, ct.c_size_t, ct.c_size_t,
                         f32, ct.c_size_t, f32, ct.c_size_t, ct.c_void_p,
                         ct.c_size_t, ct.c_float, ct.c_uint32, f32]
    cache = library.meshopt_optimizeVertexCache
    cache.argtypes = [u32, u32, ct.c_size_t, ct.c_size_t]
    cache.restype = None
    weights = np.ones(3, dtype=np.float32)
    result = copy.deepcopy(source)
    result["asset"]["generator"] = "KimPeanutEngine Animals traditional LOD fixture"
    result["accessors"], result["bufferViews"] = [], []
    binary = bytearray()
    rows = []

    def read_accessor(index):
        accessor = source["accessors"][index]
        view = source["bufferViews"][accessor["bufferView"]]
        width = {"SCALAR": 1, "VEC3": 3}[accessor["type"]]
        dtype = {5125: np.dtype("<u4"), 5126: np.dtype("<f4")}[accessor["componentType"]]
        if accessor.get("sparse") or view.get("buffer", 0) != 0:
            raise ValueError("Fixture requires dense, single-buffer source accessors")
        offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        stride = view.get("byteStride", width * dtype.itemsize)
        return np.ascontiguousarray(np.ndarray((accessor["count"], width), dtype=dtype,
            buffer=raw, offset=offset, strides=(stride, dtype.itemsize)))

    def append(array, component, kind, target):
        binary.extend(b"\0" * (-len(binary) % 4))
        view = len(result["bufferViews"])
        data = array.tobytes()
        result["bufferViews"].append({"buffer": 0, "byteOffset": len(binary),
                                      "byteLength": len(data), "target": target})
        binary.extend(data)
        accessor = {"bufferView": view, "byteOffset": 0, "componentType": component,
                    "count": len(array), "type": kind}
        if kind == "VEC3":
            accessor.update(min=array.min(axis=0).tolist(), max=array.max(axis=0).tolist())
        result["accessors"].append(accessor)
        return len(result["accessors"]) - 1

    for mesh_id, mesh in enumerate(source["meshes"]):
        for primitive_id, primitive in enumerate(mesh["primitives"]):
            if primitive.get("mode", 4) != 4 or set(primitive["attributes"]) != {"POSITION", "NORMAL"}:
                raise ValueError("Animals fixture expects position/normal triangle primitives")
            positions = read_accessor(primitive["attributes"]["POSITION"])
            normals = read_accessor(primitive["attributes"]["NORMAL"])
            indices = read_accessor(primitive["indices"]).reshape(-1)
            destination = np.empty_like(indices)
            target = max(1, int(len(indices) // 3 * ratio)) * 3
            error = ct.c_float()
            count = simplify(destination.ctypes.data_as(u32), indices.ctypes.data_as(u32),
                len(indices), positions.ctypes.data_as(f32), len(positions), 12,
                normals.ctypes.data_as(f32), 12, weights.ctypes.data_as(f32), 3, None,
                target, 1.0, 1, ct.byref(error))  # Lock open borders; no permissive/sloppy mode.
            if not 0 < count <= len(indices) or count % 3:
                raise RuntimeError("Simplifier did not return a nonempty triangle list")
            destination = destination[:count]
            cache(destination.ctypes.data_as(u32), destination.ctypes.data_as(u32), count, len(positions))
            used, remapped = np.unique(destination, return_inverse=True)
            output = result["meshes"][mesh_id]["primitives"][primitive_id]
            output["attributes"] = {
                "POSITION": append(positions[used], 5126, "VEC3", 34962),
                "NORMAL": append(normals[used], 5126, "VEC3", 34962)}
            output["indices"] = append(remapped.astype("<u4"), 5125, "SCALAR", 34963)
            rows.append({"mesh": mesh_id, "instances": instances[mesh_id],
                         "source_triangles": len(indices) // 3, "target_triangles": target // 3,
                         "triangles": count // 3, "vertices": len(used),
                         "combined_relative_error": error.value})
            print(json.dumps(rows[-1]), flush=True)
    bin_path = OUTPUT.with_suffix(".bin")
    bin_path.write_bytes(binary)
    result["buffers"] = [{"uri": bin_path.name, "byteLength": len(binary)}]
    write_json(OUTPUT, result)
    level = json.loads((ROOT / "asset/level/threedscans_animals.level").read_text())
    level.pop("cluster_geometry_required", None)
    obj = next(obj for obj in level["objects"] if obj["kind"] == "static_mesh")
    obj["name"] = "Threedscans Animals - Traditional Mesh LOD"
    obj["model"] = "model/threedscans_animals/cg4_traditional_lod"
    write_json(ROOT / "asset/level/cg4_animals_traditional_lod.level", level)
    manifest = {"schema": 1, "kind": "static per-mesh LOD comparison fixture",
                "source": str(SOURCE.relative_to(ROOT)), "source_sha256": digest(SOURCE),
                "source_buffer_sha256": digest(SOURCE.parent / source["buffers"][0]["uri"]),
                "output": str(OUTPUT.relative_to(ROOT)), "output_sha256": digest(OUTPUT),
                "output_buffer_sha256": digest(bin_path), "source_triangles": total,
                "target_instantiated_triangles": args.triangles,
                "instantiated_triangles": sum(row["triangles"] * row["instances"] for row in rows),
                "meshoptimizer": "a225a5772c29aef9fc8c182791dcaba048817cf9; unmodified shared C API",
                "normal_weights": [1, 1, 1], "lock_open_borders": True,
                "permissive": False, "vertex_updates": False, "rows": rows,
                "limitations": "Equal aggregate triangle budget, not equal image error; no runtime distance LOD."}
    write_json(Path(__file__).with_name("traditional_lod_fixture.json"), manifest)
    print(json.dumps({k: manifest[k] for k in ["source_triangles", "target_instantiated_triangles", "instantiated_triangles"]}))


if __name__ == "__main__":
    main()
