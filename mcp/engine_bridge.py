"""Local client for KimPeanutEngine's loopback agent transport.

The engine owns command validation, permissions, game-thread dispatch, and
render-thread synchronization. This module only frames JSON-lines requests and
provides typed convenience methods for the MCP server.
"""

from __future__ import annotations

import json
import socket
import subprocess
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from threading import RLock
from typing import Any, BinaryIO, Mapping, Sequence

try:
    from .render_capabilities import resolve_launch
except ImportError:
    from render_capabilities import resolve_launch


REPOSITORY_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_EXECUTABLE = REPOSITORY_ROOT / "build" / "Debug" / "KimPeanutEngine.exe"
DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 37373
DEFAULT_GRAPHICS_API = "vulkan"
DEFAULT_APPLICATION_MODE = "scene3d"
DEFAULT_BUILD_CONFIGURATION = "Debug"
SUPPORTED_BUILD_CONFIGURATIONS = ("Debug", "RelWithDebInfo")
DEFAULT_STARTUP_LEVEL = "level/sponza.level"
DEFAULT_CONNECT_TIMEOUT_SECONDS = 30.0
DEFAULT_READY_TIMEOUT_SECONDS = 120.0
DEFAULT_MCP_READY_POLL_SECONDS = 5.0
STARTUP_STATUS_RESPONSE_TIMEOUT_SECONDS = 1.0
READY_FRAME_RESPONSE_TIMEOUT_SECONDS = 2.0
DEFAULT_COMMAND_TIMEOUT_SECONDS = 20.0

ScalarValue = bool | int | float | str


class EngineBridgeError(RuntimeError):
    """A local transport, process, or command contract failure."""


@dataclass(frozen=True)
class EngineConnectionInfo:
    host: str
    port: int
    process_id: int | None
    owns_process: bool


@dataclass(frozen=True)
class EngineLaunchOptions:
    mode: str
    build_configuration: str
    graphics_api: str
    startup_level: str | None
    port: int
    executable: str
    extra_args: tuple[str, ...]
    timeout_seconds: float
    ready_timeout_seconds: float
    wait_for_ready: bool
    stdout_log: str
    stderr_log: str
    render_profile: str | None = None


def normalize_capture_path(path: str | None) -> str:
    """Validate a capture path against the engine's safe output directory."""

    if path is None or not path.strip():
        timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        candidate = Path("save") / "screenshots" / "validation" / f"mcp-{timestamp}.png"
    else:
        candidate = Path(path)

    if candidate.is_absolute():
        raise EngineBridgeError("capture path must be relative to the repository")
    if candidate.suffix.lower() != ".png":
        raise EngineBridgeError("capture path must end in .png")

    validation_root = (REPOSITORY_ROOT / "save" / "screenshots" / "validation").resolve()
    resolved = (REPOSITORY_ROOT / candidate).resolve()
    try:
        resolved.relative_to(validation_root)
    except ValueError as error:
        raise EngineBridgeError(
            "capture path must remain below save/screenshots/validation/"
        ) from error
    return candidate.as_posix()


class EngineBridge:
    """One serialized client session for the engine's loopback endpoint."""

    def __init__(self) -> None:
        self._lock = RLock()
        self._socket: socket.socket | None = None
        self._reader: BinaryIO | None = None
        self._process: subprocess.Popen[bytes] | None = None
        self._launch_options: EngineLaunchOptions | None = None
        self._host = DEFAULT_HOST
        self._port = DEFAULT_PORT
        self._ready_frame: int | None = None
        self._catalog_identity: dict[str, Any] = {"compatibility": "unknown"}

    def connect(
        self,
        host: str = DEFAULT_HOST,
        port: int = DEFAULT_PORT,
        timeout_seconds: float = DEFAULT_CONNECT_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Attach to an already-running engine without taking process ownership."""

        if host not in {"127.0.0.1", "localhost", "::1"}:
            raise EngineBridgeError("the engine transport is intentionally loopback-only")
        if not 1 <= port <= 65535:
            raise EngineBridgeError("agent port must be between 1 and 65535")

        with self._lock:
            self._close_socket_locked()
            try:
                connection = socket.create_connection((host, port), timeout=timeout_seconds)
            except OSError as error:
                raise EngineBridgeError(
                    f"could not connect to engine at {host}:{port}; launch the EXE with --agent-port"
                ) from error
            connection.settimeout(DEFAULT_COMMAND_TIMEOUT_SECONDS)
            self._socket = connection
            self._reader = connection.makefile("rb")
            self._host = host
            self._port = port
            self._ready_frame = None
            self._catalog_identity = self._query_catalog_identity_locked()
            return self._status_locked()

    def launch(
        self,
        mode: str = DEFAULT_APPLICATION_MODE,
        build_configuration: str = DEFAULT_BUILD_CONFIGURATION,
        graphics_api: str = DEFAULT_GRAPHICS_API,
        startup_level: str | None = None,
        port: int = DEFAULT_PORT,
        executable: str | None = None,
        extra_args: Sequence[str] | None = None,
        timeout_seconds: float = DEFAULT_CONNECT_TIMEOUT_SECONDS,
        ready_timeout_seconds: float = DEFAULT_READY_TIMEOUT_SECONDS,
        wait_for_ready: bool = False,
        render_profile: str | None = None,
    ) -> dict[str, Any]:
        """Launch a runtime with the agent endpoint and attach to it."""

        with self._lock:
            if self._socket is not None or (
                self._process is not None and self._process.poll() is None
            ):
                raise EngineBridgeError("an engine session is already active; stop or disconnect it first")
        if build_configuration not in SUPPORTED_BUILD_CONFIGURATIONS:
            supported = ", ".join(SUPPORTED_BUILD_CONFIGURATIONS)
            raise EngineBridgeError(f"build_configuration must be one of: {supported}")
        executable_path = (
            Path(executable)
            if executable
            else REPOSITORY_ROOT / "build" / build_configuration / "KimPeanutEngine.exe"
        )
        if not executable_path.is_absolute():
            executable_path = REPOSITORY_ROOT / executable_path
        executable_path = executable_path.resolve()
        if not executable_path.is_file():
            raise EngineBridgeError(f"engine executable not found: {executable_path}")
        if not mode.strip() or mode != mode.lower():
            raise EngineBridgeError("mode must be a non-empty lowercase application id")
        if not graphics_api.strip():
            raise EngineBridgeError("graphics_api must not be empty")
        if startup_level is not None and mode != DEFAULT_APPLICATION_MODE:
            raise EngineBridgeError("startup_level is only supported in scene3d mode")
        effective_startup_level = startup_level
        effective_args = extra_args
        if render_profile is not None:
            try:
                effective_startup_level, effective_args = resolve_launch(
                    render_profile, mode, graphics_api, startup_level, extra_args
                )
            except ValueError as error:
                raise EngineBridgeError(str(error)) from error
        if effective_startup_level is None and mode == DEFAULT_APPLICATION_MODE:
            effective_startup_level = DEFAULT_STARTUP_LEVEL
        if effective_startup_level is not None and not effective_startup_level.startswith("level/"):
            raise EngineBridgeError("startup_level must be an engine level path beginning with level/")

        arguments = [
            str(executable_path),
            "--mode",
            mode,
            "--graphics-api",
            graphics_api,
            "--agent-port",
            str(port),
        ]
        if effective_startup_level is not None:
            arguments.extend(["--startup-level", effective_startup_level])
        if effective_args:
            arguments.extend(str(argument) for argument in effective_args)

        log_stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
        log_directory = REPOSITORY_ROOT / "save" / "logs"
        log_directory.mkdir(parents=True, exist_ok=True)
        stdout_log = log_directory / f"mcp-engine-{log_stamp}.stdout.log"
        stderr_log = log_directory / f"mcp-engine-{log_stamp}.stderr.log"
        launch_options = EngineLaunchOptions(
            mode=mode,
            build_configuration=build_configuration,
            graphics_api=graphics_api,
            startup_level=effective_startup_level,
            port=port,
            executable=str(executable_path),
            extra_args=tuple(str(argument) for argument in (extra_args or ())),
            timeout_seconds=timeout_seconds,
            ready_timeout_seconds=ready_timeout_seconds,
            wait_for_ready=wait_for_ready,
            stdout_log=str(stdout_log),
            stderr_log=str(stderr_log),
            render_profile=render_profile,
        )
        try:
            with stdout_log.open("wb") as stdout_stream, stderr_log.open("wb") as stderr_stream:
                process = subprocess.Popen(
                    arguments,
                    cwd=REPOSITORY_ROOT,
                    stdin=subprocess.DEVNULL,
                    stdout=stdout_stream,
                    stderr=stderr_stream,
                    shell=False,
                )
        except OSError as error:
            raise EngineBridgeError(f"could not launch engine: {error}") from error

        with self._lock:
            self._process = process
            self._host = DEFAULT_HOST
            self._port = port
            self._launch_options = launch_options

        if not wait_for_ready:
            result = self.status()
            result.update({
                "startup_state": "starting",
                "mode": mode,
                "build_configuration": build_configuration,
                "executable": str(executable_path),
                "stdout_log": str(stdout_log),
                "stderr_log": str(stderr_log),
            })
            return result

        try:
            self.wait_for_agent_port(timeout_seconds)
            readiness = self.wait_until_ready(ready_timeout_seconds)
        except EngineBridgeError as error:
            self.stop()
            raise EngineBridgeError(
                f"{error}; logs: stdout={stdout_log}, stderr={stderr_log}"
            ) from error
        result = self.status()
        result.update(readiness)
        result.update(
            {
                "mode": mode,
                "build_configuration": build_configuration,
                "executable": str(executable_path),
                "stdout_log": str(stdout_log),
                "stderr_log": str(stderr_log),
            }
        )
        return result

    def disconnect(self) -> dict[str, Any]:
        """Close the transport while leaving an owned engine process running."""

        with self._lock:
            self._close_socket_locked()
            return self._status_locked()

    def stop(self) -> dict[str, Any]:
        """Close the session and terminate only a process launched by this bridge."""

        with self._lock:
            self._close_socket_locked()
            process = self._process
            self._process = None

        if process is not None and process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5.0)
        return self.status()

    def restart(self) -> dict[str, Any]:
        """Restart the last engine launched and owned by this bridge."""

        with self._lock:
            launch_options = self._launch_options
        if launch_options is None:
            raise EngineBridgeError(
                "cannot restart an externally connected engine; launch it through launch_engine first"
            )

        self.stop()
        return self.launch(
            mode=launch_options.mode,
            build_configuration=launch_options.build_configuration,
            graphics_api=launch_options.graphics_api,
            startup_level=launch_options.startup_level,
            port=launch_options.port,
            executable=launch_options.executable,
            extra_args=launch_options.extra_args,
            timeout_seconds=launch_options.timeout_seconds,
            ready_timeout_seconds=launch_options.ready_timeout_seconds,
            wait_for_ready=launch_options.wait_for_ready,
            render_profile=launch_options.render_profile,
        )

    def status(self) -> dict[str, Any]:
        with self._lock:
            return self._status_locked()

    def wait_for_agent_port(
        self,
        timeout_seconds: float = DEFAULT_CONNECT_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Attach after the launched process opens its command transport."""

        if timeout_seconds <= 0:
            raise EngineBridgeError("connect timeout must be greater than zero")
        with self._lock:
            process = self._process
            if self._socket is not None:
                return self._status_locked()
            if process is None:
                raise EngineBridgeError("no MCP-launched process is waiting for its agent port")
            launch_options = self._launch_options
            host, port = self._host, self._port

        deadline = time.monotonic() + timeout_seconds
        while time.monotonic() < deadline:
            if process.poll() is not None:
                self._clear_process()
                logs = ""
                if launch_options is not None:
                    logs = f"; logs: stdout={launch_options.stdout_log}, stderr={launch_options.stderr_log}"
                raise EngineBridgeError(f"engine exited during startup with code {process.returncode}{logs}")
            try:
                return self.connect(host, port, timeout_seconds=min(0.5, max(0.1, deadline - time.monotonic())))
            except EngineBridgeError:
                time.sleep(0.1)

        raise EngineBridgeError(
            f"engine is still starting; agent port {port} did not open within "
            f"{timeout_seconds:.1f} seconds. The process remains running."
        )

    def wait_until_ready_after_launch(
        self,
        connect_timeout_seconds: float = DEFAULT_CONNECT_TIMEOUT_SECONDS,
        ready_timeout_seconds: float = DEFAULT_READY_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Connect to a launched engine, then wait for its first completed frame."""

        self.wait_for_agent_port(connect_timeout_seconds)
        readiness = self.wait_until_ready(ready_timeout_seconds)
        result = self.status()
        result.update(readiness)
        return result

    def wait_until_ready(
        self,
        timeout_seconds: float = DEFAULT_READY_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Wait until the live Runtime publishes its first completed frame."""

        if timeout_seconds <= 0:
            raise EngineBridgeError("ready timeout must be greater than zero")
        started = time.monotonic()
        deadline = started + timeout_seconds
        last_result: dict[str, Any] | None = None
        last_startup: dict[str, Any] | None = None
        while time.monotonic() < deadline:
            last_startup = self._request(
                {"op": "startup_status"},
                response_timeout_seconds=STARTUP_STATUS_RESPONSE_TIMEOUT_SECONDS,
            )
            phase = last_startup.get("phase")
            if not isinstance(phase, str) or not phase:
                raise EngineBridgeError(
                    "engine returned no startup phase; returning the current engine status"
                )
            if phase in {"failed", "cancelled", "rolled_back", "closing"}:
                diagnostic = last_startup.get("diagnostic") or phase
                raise EngineBridgeError(f"engine startup {phase}: {diagnostic}")
            if phase != "ready":
                time.sleep(min(0.25, max(0.0, deadline - time.monotonic())))
                continue

            last_result = self._request(
                {
                    "op": "execute",
                    "command": "stats",
                    "arguments": {"json": True},
                },
                response_timeout_seconds=READY_FRAME_RESPONSE_TIMEOUT_SECONDS,
            )
            if last_result.get("status") == "pending":
                request_id = last_result.get("request_id")
                if not isinstance(request_id, int) or isinstance(request_id, bool) or request_id <= 0:
                    raise EngineBridgeError("first-frame query returned no valid pending request ID")
                while last_result.get("status") == "pending" and time.monotonic() < deadline:
                    last_result = self._request(
                        {"op": "poll", "request_id": request_id},
                        response_timeout_seconds=min(
                            READY_FRAME_RESPONSE_TIMEOUT_SECONDS,
                            max(0.001, deadline - time.monotonic()),
                        ),
                    )
                    if last_result.get("status") == "pending":
                        time.sleep(min(0.05, max(0.0, deadline - time.monotonic())))
                if last_result.get("status") == "pending":
                    break
            if last_result.get("status") != "success":
                raise EngineBridgeError(
                    "engine startup is ready but its first-frame query failed; "
                    "returning the current engine status"
                )
            data = last_result.get("data")
            frame_number = data.get("frame_number") if isinstance(data, dict) else None
            if isinstance(frame_number, int) and frame_number > 0:
                with self._lock:
                    self._ready_frame = frame_number
                return {
                    "ready": True,
                    "ready_frame": frame_number,
                    "ready_after_seconds": round(time.monotonic() - started, 3),
                }
            time.sleep(0.25)

        status = last_result.get("status") if last_result else "no response"
        progress = ""
        if last_startup is not None:
            phase = last_startup.get("phase", "unknown")
            label = last_startup.get("display_label", "")
            assets = last_startup.get("assets", {})
            progress = (
                f"; startup phase={phase} ({label}), asset operations="
                f"{assets.get('operations_succeeded', 0)} succeeded/"
                f"{assets.get('operations_active', 0)} active/"
                f"{assets.get('operations_failed', 0)} failed"
            )
        raise EngineBridgeError(
            f"engine port opened but no completed frame was published within "
            f"{timeout_seconds:.1f} seconds (last stats status: {status}{progress})"
        )

    def startup_status(self) -> dict[str, Any]:
        """Read startup progress without sending work to the game thread."""

        with self._lock:
            connected = self._socket is not None
            process = self._process
        if not connected and process is not None and process.poll() is None:
            try:
                self.wait_for_agent_port(timeout_seconds=0.5)
            except EngineBridgeError:
                return {"status": "starting", "phase": "waiting_for_agent_port",
                        "engine": self.status()}
        if not self.is_connected:
            return {"status": "disconnected", "engine": self.status()}
        return self._request(
            {"op": "startup_status"},
            response_timeout_seconds=STARTUP_STATUS_RESPONSE_TIMEOUT_SECONDS,
        )

    @property
    def is_connected(self) -> bool:
        with self._lock:
            return self._socket is not None and self._reader is not None

    def list_commands(self) -> dict[str, Any]:
        return self._request({"op": "list"})

    def command_help(self, command: str) -> dict[str, Any]:
        if not command.strip():
            raise EngineBridgeError("command must not be empty")
        listing = self.list_commands()
        for descriptor in listing.get("commands", []):
            if isinstance(descriptor, dict) and descriptor.get("name") == command:
                return {"status": "success", "command": descriptor}
        return {"status": "not_found", "command": command}

    def execute(
        self,
        command: str,
        arguments: Mapping[str, ScalarValue] | None = None,
        *,
        wait_for_completion: bool = True,
        timeout_seconds: float = DEFAULT_COMMAND_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        if not command.strip():
            raise EngineBridgeError("command must not be empty")
        if arguments is not None:
            for name, value in arguments.items():
                if not isinstance(value, (bool, int, float, str)):
                    raise EngineBridgeError(
                        f"argument '{name}' must be a scalar boolean, integer, float, or string"
                    )

        result = self._request(
            {
                "op": "execute",
                "command": command,
                "arguments": dict(arguments or {}),
            }
        )
        if result.get("status") == "pending" and wait_for_completion:
            return self.wait_for_completion(int(result["request_id"]), timeout_seconds)
        return result

    def poll(self, request_id: int) -> dict[str, Any]:
        if request_id <= 0:
            raise EngineBridgeError("request_id must be positive")
        return self._request({"op": "poll", "request_id": request_id})

    def cancel(self, request_id: int) -> dict[str, Any]:
        if request_id <= 0:
            raise EngineBridgeError("request_id must be positive")
        return self._request({"op": "cancel", "request_id": request_id})

    def wait_for_completion(
        self,
        request_id: int,
        timeout_seconds: float = DEFAULT_COMMAND_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        deadline = time.monotonic() + timeout_seconds
        while time.monotonic() < deadline:
            result = self.poll(request_id)
            if result.get("status") != "pending":
                return result
            time.sleep(0.05)
        raise EngineBridgeError(f"engine request {request_id} did not complete before timeout")

    def performance_stats(self, kind: str) -> dict[str, Any]:
        command_by_kind = {"gpu": "stats.gpu", "cpu": "stats.cpu", "combined": "stats"}
        try:
            command = command_by_kind[kind]
        except KeyError as error:
            raise EngineBridgeError("stats kind must be gpu, cpu, or combined") from error
        return self.execute(command, {"json": True}, wait_for_completion=True)

    def capture_screenshot(self, view: str = "scene_color", path: str | None = None) -> dict[str, Any]:
        arguments = {"path": normalize_capture_path(path)}
        command = "window.screenshot" if view == "engine_window" else "render.screenshot"
        if view != "engine_window":
            arguments["view"] = view
        return self.execute(
            command,
            arguments,
            wait_for_completion=True,
        )

    def close(self) -> None:
        """Release the socket while retaining ownership for a later stop."""

        self.disconnect()

    def _request(
        self,
        request: Mapping[str, Any],
        *,
        response_timeout_seconds: float | None = None,
    ) -> dict[str, Any]:
        with self._lock:
            if self._socket is None or self._reader is None:
                raise EngineBridgeError("no engine session; call launch_engine or connect_engine first")
            connection = self._socket
            previous_timeout = connection.gettimeout()
            try:
                if response_timeout_seconds is not None:
                    connection.settimeout(response_timeout_seconds)
                payload = json.dumps(request, separators=(",", ":"), ensure_ascii=False).encode("utf-8") + b"\n"
                connection.sendall(payload)
                line = self._reader.readline()
            except (OSError, ValueError) as error:
                self._close_socket_locked()
                raise EngineBridgeError(f"engine transport failure: {error}") from error
            finally:
                if self._socket is connection:
                    connection.settimeout(previous_timeout)
            if not line:
                self._close_socket_locked()
                raise EngineBridgeError("engine closed the agent connection")
            try:
                response = json.loads(line.decode("utf-8"))
            except (UnicodeDecodeError, json.JSONDecodeError) as error:
                raise EngineBridgeError(f"engine returned invalid JSON: {error}") from error
            if not isinstance(response, dict):
                raise EngineBridgeError("engine response must be a JSON object")
            return response

    def _status_locked(self) -> dict[str, Any]:
        process = self._process
        options = self._launch_options
        running = process is not None and process.poll() is None
        owned_endpoint = running and options and self._port == options.port and self._host == DEFAULT_HOST
        return {
            "connected": self._socket is not None and self._reader is not None,
            "host": self._host,
            "port": self._port,
            "process_id": process.pid if process is not None else None,
            "owns_process": process is not None,
            "process_running": running,
            "render_profile": options.render_profile if owned_endpoint else None,
            "ready": self._ready_frame is not None,
            "ready_frame": self._ready_frame,
            "startup_state": ("ready" if self._ready_frame is not None else
                              "connected" if self._socket is not None else
                              "starting" if running else
                              "stopped"),
            "catalog_identity": dict(self._catalog_identity),
        }

    def _query_catalog_identity_locked(self) -> dict[str, Any]:
        """Compare this executable with the checked-in offline command catalog."""

        try:
            response = self._request({"op": "identity"})
        except EngineBridgeError:
            return {"compatibility": "unknown", "reason": "endpoint does not report catalog identity"}
        if response.get("status") != "success" or not isinstance(response.get("definition_hash"), str):
            return {"compatibility": "unknown", "reason": "endpoint predates identity support"}
        catalog_path = REPOSITORY_ROOT / "mcp" / "command" / "index.json"
        try:
            catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            return {"compatibility": "unknown", "runtime": response,
                    "reason": "offline catalog is unavailable or invalid"}
        compatible = catalog.get("definition_hash") == response["definition_hash"]
        return {"compatibility": "match" if compatible else "mismatch",
                "runtime": response, "catalog_definition_hash": catalog.get("definition_hash")}

    def _close_socket_locked(self) -> None:
        reader = self._reader
        connection = self._socket
        self._reader = None
        self._socket = None
        self._ready_frame = None
        if reader is not None:
            reader.close()
        if connection is not None:
            connection.close()

    def _clear_process(self) -> None:
        with self._lock:
            self._process = None


__all__ = [
    "DEFAULT_APPLICATION_MODE",
    "DEFAULT_BUILD_CONFIGURATION",
    "DEFAULT_EXECUTABLE",
    "DEFAULT_GRAPHICS_API",
    "DEFAULT_HOST",
    "DEFAULT_PORT",
    "DEFAULT_READY_TIMEOUT_SECONDS",
    "DEFAULT_STARTUP_LEVEL",
    "SUPPORTED_BUILD_CONFIGURATIONS",
    "EngineBridge",
    "EngineBridgeError",
    "normalize_capture_path",
]
