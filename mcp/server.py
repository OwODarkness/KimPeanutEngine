"""KimPeanutEngine MCP server.

The MCP server uses stdio for host communication. Engine traffic stays on the
engine's loopback JSON-lines endpoint, so no engine or RHI implementation types
cross this boundary.
"""

from __future__ import annotations

import atexit
import json
import logging
from pathlib import Path
from typing import Any

try:
    from mcp.server import MCPServer
except ImportError as error:  # pragma: no cover - depends on the MCP host environment
    if __name__ == "__main__":
        raise SystemExit(
            "The MCP Python SDK is required. Install it with: "
            "python -m pip install -r mcp/requirements.txt"
        ) from error
    raise

try:
    from .engine_bridge import (
        DEFAULT_GRAPHICS_API,
        DEFAULT_APPLICATION_MODE,
        DEFAULT_BUILD_CONFIGURATION,
        DEFAULT_MCP_READY_POLL_SECONDS,
        DEFAULT_HOST,
        DEFAULT_PORT,
        DEFAULT_READY_TIMEOUT_SECONDS,
        EngineBridge,
        EngineBridgeError,
    )
    from .render_capabilities import PROFILES, RenderProfile, check_render
except ImportError:
    from engine_bridge import (  # type: ignore[no-redef]
        DEFAULT_GRAPHICS_API,
        DEFAULT_APPLICATION_MODE,
        DEFAULT_BUILD_CONFIGURATION,
        DEFAULT_MCP_READY_POLL_SECONDS,
        DEFAULT_HOST,
        DEFAULT_PORT,
        DEFAULT_READY_TIMEOUT_SECONDS,
        EngineBridge,
        EngineBridgeError,
    )
    from render_capabilities import PROFILES, RenderProfile, check_render


LOGGER = logging.getLogger("kimpeanut-engine-mcp")
CATALOG_PATH = Path(__file__).with_name("command_catalog.json")
ENGINE_COMMANDS_PATH = Path(__file__).with_name("command") / "index.json"

mcp = MCPServer(
    "KimPeanutEngine",
    version="0.1.0",
    instructions=(
        "Discover scene3d profiles with render_capabilities() before choosing a renderer. "
        "Use launch_engine(render_profile='rtgi') for Aurora GI, 'path_tracing' for progressive "
        "path tracing. Check render_check.verified on readiness or call "
        "render_capabilities(live=True) for Shader Lab frame evidence. "
        "Use launch_engine to start the Debug Vulkan runtime for development "
        "and correctness checks. Launch and restart return promptly; inspect "
        "engine_startup_status while loading, and call wait_engine_ready only "
        "when a completed frame is required. Startup protocol failures return "
        "the current engine status immediately. Select RelWithDebInfo for performance "
        "measurements and user demos. Use connect_engine when the EXE is "
        "already running with --agent-port. "
        "Use gpu_stats, cpu_stats, and stats for completed-frame performance "
        "data. Use capture_screenshot with exact diagnostic names such as "
        "world_normal and linear_depth. Async engine commands are automatically "
        "polled by the typed tools."
        " For pipeline source edits, use pipeline_describe, pipeline_validate and "
        "pipeline_status through the offline native helper. graph_valid is CPU "
        "evidence; GPU candidate trials require RG4 transactions."
    ),
)
bridge = EngineBridge()
atexit.register(bridge.stop)

try:
    from .pipeline_workflow import PipelineWorkflowBridge
except ImportError:
    from pipeline_workflow import PipelineWorkflowBridge

pipeline_bridge = PipelineWorkflowBridge()
atexit.register(pipeline_bridge.close)


def _catalog_text() -> str:
    return CATALOG_PATH.read_text(encoding="utf-8")


try:
    from .command_catalog import CommandCatalog
except ImportError:
    from command_catalog import CommandCatalog  # type: ignore[no-redef]

command_catalog_reader = CommandCatalog(ENGINE_COMMANDS_PATH)


@mcp.resource("kimpeanut://command-catalog")
def command_catalog() -> str:
    """Return the versioned agent-facing command and workflow dictionary."""

    return _catalog_text()


@mcp.resource("kimpeanut://engine-commands")
def engine_commands_catalog() -> str:
    """Return generated native command definitions, without connecting to Runtime."""

    return json.dumps(command_catalog_reader.read(), ensure_ascii=False, indent=2)


@mcp.tool()
def search_engine_commands(
    query: str = "",
    provider: str | None = None,
    mode: str | None = None,
    limit: int = 25,
    cursor: str | None = None,
    module: str | None = None,
) -> dict[str, Any]:
    """Search the offline generated native command catalog."""

    return command_catalog_reader.search(query, provider, mode, limit, cursor, module)


@mcp.tool()
def describe_catalog_command(name: str) -> dict[str, Any]:
    """Describe a statically declared command from the offline generated catalog."""

    return command_catalog_reader.describe(name)


def _live_render_check(profile: str | None) -> dict[str, Any]:
    try:
        return check_render(bridge.execute("render.lab.describe", {}), profile)
    except EngineBridgeError as error:
        return {"status": "error", "profile": profile, "verified": False, "error": str(error)}


def _render_status(result: dict[str, Any], *, verify: bool = False) -> dict[str, Any]:
    result["render_profiles"] = list(PROFILES)
    profile = result.get("render_profile")
    if verify and profile and result.get("ready"):
        check = _live_render_check(profile)
        result["render_check"] = check
        if not check["verified"]:
            result.update(status="error", error=check["error"],
                          retry="After scene warm-up, recheck with render_capabilities(live=True).")
    return result


@mcp.tool()
def render_capabilities(profile: RenderProfile | None = None, live: bool = False) -> dict[str, Any]:
    """Discover offline renderer choices, APIs, flags, fixtures and expectations.

    With live=True read Shader Lab's submitted frame. Pass a profile to verify
    it or omit it to use this process's requested profile. A null verified
    value means no comparison. Inspect observed.features for RTGI, screen GI,
    path tracing, ray-query shadows, clustered lighting, TAA, SSAO and water.
    """

    name = profile.value if profile is not None else None
    if live:
        return _live_render_check(name or bridge.status().get("render_profile"))
    profiles = {name: PROFILES[name]} if name else PROFILES
    return {"status": "success", "mode": "scene3d", "profiles": profiles, "verified": None}


@mcp.tool()
def launch_engine(
    mode: str = DEFAULT_APPLICATION_MODE,
    build_configuration: str = DEFAULT_BUILD_CONFIGURATION,
    graphics_api: str = DEFAULT_GRAPHICS_API,
    startup_level: str | None = None,
    agent_port: int = DEFAULT_PORT,
    executable: str | None = None,
    extra_args: list[str] | None = None,
    connect_timeout_seconds: float = 30.0,
    ready_timeout_seconds: float = DEFAULT_READY_TIMEOUT_SECONDS,
    wait_for_ready: bool = False,
    render_profile: RenderProfile | None = None,
) -> dict[str, Any]:
    """Start KimPeanutEngine quickly; optionally wait for runtime readiness.

    Choose render_profile using render_capabilities() for scene3d. A profile
    selects the pipeline and ray flags and checks the first ready frame.
    The default launches build/Debug/KimPeanutEngine.exe in scene3d mode with
    Vulkan, level/sponza.level, and loopback agent port 37373. Use
    build_configuration="RelWithDebInfo" for performance measurements or
    user demos; Debug is the development and correctness default. Set mode to
    a registered application id such as audio-player, tts,
    live2d-viewer, or terrain-viewer. startup_level defaults to the checked-in
    fixture for scene3d and is omitted for standalone modes. By default this
    returns as soon as the process starts. Inspect engine_startup_status() for
    progress; call wait_engine_ready() only when a completed frame is required.
    Startup protocol failures return the current engine status immediately.
    Set wait_for_ready=True to use a blocking launch. Use executable only when
    the built EXE is in another location. Extra arguments are passed as argv
    values without a shell.
    """

    try:
        result = bridge.launch(
            mode=mode,
            build_configuration=build_configuration,
            graphics_api=graphics_api,
            startup_level=startup_level,
            port=agent_port,
            executable=executable,
            extra_args=extra_args,
            timeout_seconds=connect_timeout_seconds,
            ready_timeout_seconds=ready_timeout_seconds,
            wait_for_ready=wait_for_ready,
            render_profile=render_profile.value if render_profile is not None else None,
        )
        return _render_status(result, verify=wait_for_ready)
    except EngineBridgeError as error:
        LOGGER.error("Engine launch failed: %s", error)
        return {"status": "error", "error": str(error), "engine": bridge.status()}


@mcp.tool()
def connect_engine(
    host: str = DEFAULT_HOST,
    agent_port: int = DEFAULT_PORT,
    connect_timeout_seconds: float = DEFAULT_MCP_READY_POLL_SECONDS,
    wait_for_ready: bool = False,
    ready_timeout_seconds: float = DEFAULT_READY_TIMEOUT_SECONDS,
) -> dict[str, Any]:
    """Attach quickly to a running engine and optionally wait for its first frame."""

    try:
        result = bridge.connect(
            host=host,
            port=agent_port,
            timeout_seconds=connect_timeout_seconds,
        )
    except EngineBridgeError as error:
        LOGGER.error("Engine connection failed: %s", error)
        return {"status": "error", "error": str(error), "engine": bridge.status()}
    if wait_for_ready:
        try:
            result.update(bridge.wait_until_ready(ready_timeout_seconds))
        except EngineBridgeError as error:
            LOGGER.error("Engine readiness wait: %s", error)
            engine = bridge.status()
            return {"status": "error", "error": str(error), "engine": engine}
    return _render_status(result, verify=wait_for_ready)


@mcp.tool()
def engine_status() -> dict[str, Any]:
    """Return connection state and available render profile names without a live query."""

    return _render_status(bridge.status())


@mcp.tool()
def engine_startup_status() -> dict[str, Any]:
    """Read startup phase and asset-loading progress without blocking GameTick."""

    try:
        return bridge.startup_status()
    except EngineBridgeError as error:
        LOGGER.error("Engine startup status: %s", error)
        return {"status": "error", "error": str(error), "engine": bridge.status()}


@mcp.tool()
def wait_engine_ready(
    connect_timeout_seconds: float = DEFAULT_MCP_READY_POLL_SECONDS,
    ready_timeout_seconds: float = DEFAULT_MCP_READY_POLL_SECONDS,
) -> dict[str, Any]:
    """Wait for a first frame and check any requested render profile against Shader Lab."""

    try:
        result = bridge.wait_until_ready_after_launch(
            connect_timeout_seconds=connect_timeout_seconds,
            ready_timeout_seconds=ready_timeout_seconds,
        )
        return _render_status(result, verify=True)
    except EngineBridgeError as error:
        LOGGER.error("Engine readiness wait: %s", error)
        engine = bridge.status()
        return {
            "status": "starting" if engine["process_running"] else "error",
            "error": str(error),
            "engine": engine,
        }


@mcp.tool()
def disconnect_engine() -> dict[str, Any]:
    """Disconnect from the engine without stopping it."""

    return bridge.disconnect()


@mcp.tool()
def stop_engine() -> dict[str, Any]:
    """Stop only an engine process launched by this MCP server."""

    try:
        return bridge.stop()
    except EngineBridgeError as error:
        LOGGER.error("Engine shutdown failed: %s", error)
        return {"status": "error", "error": str(error), "engine": bridge.status()}


@mcp.tool()
def restart_engine() -> dict[str, Any]:
    """Restart the engine using the same launch settings from launch_engine."""

    try:
        return _render_status(bridge.restart(), verify=True)
    except EngineBridgeError as error:
        LOGGER.error("Engine restart failed: %s", error)
        return {"status": "error", "error": str(error), "engine": bridge.status()}


@mcp.tool()
def list_engine_commands() -> dict[str, Any]:
    """List the live Runtime command descriptors from the connected engine."""

    return bridge.list_commands()


@mcp.tool()
def describe_engine_command(command: str) -> dict[str, Any]:
    """Ask the live engine for help and argument schema for one command."""

    return bridge.command_help(command)


@mcp.tool()
def execute_engine_command(
    command: str,
    arguments: dict[str, Any] | None = None,
    wait_for_completion: bool = True,
) -> dict[str, Any]:
    """Execute a live command using scalar JSON arguments.

    Prefer the typed tools for performance stats and screenshot capture. This
    escape hatch is for commands discovered offline with search_engine_commands
    or describe_catalog_command. Engine arguments must be boolean, integer, float,
    or string values; arrays, objects, and null are rejected by the engine.
    """

    return bridge.execute(command, arguments, wait_for_completion=wait_for_completion)


@mcp.tool()
def poll_engine_request(request_id: int) -> dict[str, Any]:
    """Poll one request when execute_engine_command was called without waiting."""

    return bridge.poll(request_id)


@mcp.tool()
def cancel_engine_request(request_id: int) -> dict[str, Any]:
    """Cancel one pending registry request when its command supports cancellation."""

    return bridge.cancel(request_id)


@mcp.tool()
def gpu_stats() -> dict[str, Any]:
    """Return the latest completed-frame GPU statistics as kimpeanut.profiler.v1 JSON."""

    return bridge.performance_stats("gpu")


@mcp.tool()
def cpu_stats() -> dict[str, Any]:
    """Return the latest completed-frame CPU and frame-loop statistics as JSON."""

    return bridge.performance_stats("cpu")


@mcp.tool()
def stats() -> dict[str, Any]:
    """Return combined latest completed-frame CPU and GPU statistics as JSON."""

    return bridge.performance_stats("combined")


@mcp.tool()
def capture_screenshot(
    view: str = "scene_color",
    path: str | None = None,
) -> dict[str, Any]:
    """Capture a PNG below save/screenshots/validation/.

    Use world_normal for the normal diagnostic and linear_depth for the depth
    diagnostic. The engine returns a pending request first; this tool polls it
    until the final result.
    engine_window selects window.screenshot; rendered views select render.screenshot.
    """

    return bridge.capture_screenshot(view=view, path=path)


@mcp.tool()
def pipeline_workflow(operation: str, request: dict[str, Any] | None = None) -> dict[str, Any]:
    """Offline native pipeline catalog/index/consumers/impact/recipes/discard.

    Uses the CPU-only KimPeanutPipeline helper without starting the engine.
    Request fields match render.pipeline.* request_json and CLI --request JSON.
    GPU trial/publication remains blocked until RG4 transactions are available.
    """
    return pipeline_bridge.execute(operation, **(request or {}))


@mcp.tool()
def pipeline_describe(component: str = "", root: str = "scene3d.renderpipeline",
                      context: str = "default") -> dict[str, Any]:
    """Locate an editable component/qualified leaf, its interface, consumers and base_revision."""
    return pipeline_bridge.execute("describe", component=component, root=root, context=context)


@mcp.tool()
def pipeline_validate(request: dict[str, Any]) -> dict[str, Any]:
    """Validate an immutable candidate; requires context/root and described expected_revision.

    instance_parameters maps qualified component paths to public scalar parameters.
    source_overlays maps source paths to JSON text; shared files remain untouched.
    Optional mode/graphics_api/width/height/features/scope specify CPU assumptions.
    cold bypasses caches; compare_cold compares cached and full compiler evidence.
    Poll pipeline_status: local_valid_pending_graph never authorizes GPU activation.
    """
    return pipeline_bridge.execute("validate", **request)


@mcp.tool()
def pipeline_status(ticket: str) -> dict[str, Any]:
    """Poll the exact candidate ticket; historical results never become active-renderer evidence."""
    return pipeline_bridge.execute("status", ticket=ticket)


@mcp.tool()
def pipeline_test_recipe(ticket: str, recipe: str, gpu: bool = False) -> dict[str, Any]:
    """Check the validated candidate against a focused recipe; GPU trials explicitly require RG4."""
    return pipeline_bridge.execute("test-recipe", ticket=ticket, recipe=recipe, gpu=gpu)


@mcp.tool()
def pipeline_runtime(operation: str, request: dict[str, Any] | None = None) -> dict[str, Any]:
    """Use the live renderer's pipeline workflow, including isolated GPU transactions.

    describe/validate/status share the offline contract, but tickets belong to
    this live Runtime process. status with runtime=true returns renderer_context,
    active_root and active_revision. activate/test/rollback require those exact
    expected identities; test also requires gpu=true and a bounded frame_budget.
    Poll status with runtime=true and ticket to observe preparation, acceptance,
    restoration and serial-safe retirement. No source files are modified.
    """
    if operation not in {"catalog", "index", "describe", "consumers", "impact", "validate", "status",
                         "recipes", "test", "activate", "rollback", "discard"}:
        raise ValueError("unsupported live pipeline operation")
    payload = dict(request or {})
    if operation == "status":
        payload.setdefault("runtime", True)
    if operation == "test":
        payload["gpu"] = True
    return bridge.execute("render.pipeline." + operation,
                                  {"request_json": json.dumps(payload, allow_nan=False)})


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO)
    LOGGER.info("starting KimPeanutEngine MCP server over stdio")
    mcp.run()
