"""Translate MCP render profiles into launch options and check native frame evidence."""

from __future__ import annotations

import json
from enum import Enum
from pathlib import Path
from typing import Any, Sequence


PROFILES = json.loads(Path(__file__).with_name("command_catalog.json").read_text(encoding="utf-8"))["render_profiles"]
RenderProfile = Enum("RenderProfile", {name: name for name in PROFILES}, type=str)
_ASSET_ROOT = Path(__file__).resolve().parents[1] / "asset"
_PROFILE_OPTIONS = {
    "--mode", "--graphics-api", "--startup-level", "--render-pipeline",
    "--disable-ray-tracing", "--disable-path-tracing",
}


def resolve_launch(
    profile: str, mode: str, graphics_api: str, startup_level: str | None, extra_args: Sequence[str] | None,
) -> tuple[str | None, list[str]]:
    if profile not in PROFILES:
        raise ValueError(f"unknown render profile {profile!r}")
    recipe = PROFILES[profile]
    if mode != "scene3d" or graphics_api not in recipe["apis"]:
        raise ValueError(f"{profile} requires scene3d with {' or '.join(recipe['apis'])}")
    args = list(extra_args or ())
    for arg in args:
        if arg.partition("=")[0] in _PROFILE_OPTIONS:
            raise ValueError(f"{arg} conflicts with render_profile. Use typed options or omit the profile.")
    if startup_level is None:
        startup_level = recipe.get("startup_level")
    return startup_level, ["--render-pipeline", recipe["pipeline"], *recipe["flags"], *args]


def check_render(response: dict[str, Any], profile: str | None) -> dict[str, Any]:
    """Only Shader Lab interprets pass outcomes. Compare its report with the requested recipe."""
    result: dict[str, Any] = {"profile": profile, "status": "error", "verified": False}
    if response.get("status") != "success":
        result["error"] = response.get("message") or "render.lab.describe did not succeed"
        return result
    data = response.get("data")
    lab = data.get("lab") if isinstance(data, dict) else None
    frame = lab.get("capabilities") if isinstance(lab, dict) else None
    if not isinstance(frame, dict) or frame.get("schema") != "render.capabilities.v1":
        result["error"] = "Missing render.capabilities.v1. Rebuild the engine with Shader Lab discovery."
        return result
    result["observed"] = frame
    features = frame.get("features")
    if frame.get("frame_valid") is not True or not isinstance(features, dict) or not features:
        result["error"] = "No valid submitted Shader Lab frame. Retry after the scene is ready."
        return result
    if profile is None:
        result.update(status="success", verified=None)
        return result
    if profile not in PROFILES:
        result["error"] = f"unknown render profile {profile!r}"
        return result
    recipe = PROFILES[profile]
    result["display_name"] = recipe["display_name"]
    mismatches = []
    # Native observations may carry an absolute source. A suffix match could accept another project.
    pipeline = Path(recipe["pipeline"])
    root = frame.get("root")
    if not isinstance(root, str) or Path(root) not in (pipeline, _ASSET_ROOT / pipeline):
        mismatches.append(f"expected root {recipe['pipeline']}, observed {frame.get('root')!r}")
    if str(frame.get("api")).lower() not in recipe["apis"]:
        mismatches.append(f"unsupported API {frame.get('api')!r} for {profile}")
    for name, expected in recipe["expect"].items():
        feature = features.get(name)
        active = feature.get("active") if isinstance(feature, dict) else None
        if active is not expected:
            reason = feature.get("reason") if isinstance(feature, dict) else "missing"
            mismatches.append(f"{name} expected {expected}, observed {active} ({reason})")
    if mismatches:
        result["error"] = ". ".join(mismatches)
    else:
        result.update(status="success", verified=True)
    return result
