"""Offline pipeline authoring through the warm CPU-only native CLI process."""
from __future__ import annotations

import json
import os
from pathlib import Path
import queue
import subprocess
import threading
from typing import Any


class PipelineWorkflowBridge:
    def __init__(self, repository: Path | None = None, *, executable: Path | None = None,
                 storage_root: Path | None = None, timeout: float = 30.0):
        self.repository = (repository or Path(__file__).resolve().parents[1]).resolve()
        self.executable = executable or self.repository / "build/engine/runtime/render/Debug/KimPeanutPipeline.exe"
        self.storage_root = storage_root or self.repository / "save/render_pipeline"
        self.timeout = timeout
        self._lock = threading.RLock()
        self._process: subprocess.Popen | None = None
        self._stamp: tuple[int, int] | None = None
        self._responses: queue.Queue = queue.Queue(maxsize=2)
        self._reader: threading.Thread | None = None

    def _start(self) -> None:
        stat = self.executable.stat()
        stamp = (stat.st_mtime_ns, stat.st_size)
        if self._process is not None and self._process.poll() is None and self._stamp == stamp:
            return
        self.close()
        # The helper creates no GPU device/window; the engine lifecycle is untouched.
        self._process = subprocess.Popen(
            [str(self.executable), "--serve", "--source-root", str(self.repository / "asset/pipeline"),
             "--storage-root", str(self.storage_root)], cwd=self.repository,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )
        self._stamp = stamp
        self._responses = queue.Queue(maxsize=2)
        process, responses = self._process, self._responses

        def read() -> None:
            try:
                assert process.stdout is not None
                while True:
                    line = process.stdout.readline(32 * 1024 * 1024 + 1)
                    if not line:
                        responses.put_nowait(RuntimeError("pipeline CLI exited before replying"))
                        break
                    if len(line) > 32 * 1024 * 1024:
                        responses.put_nowait(RuntimeError("pipeline CLI response exceeds 32 MiB"))
                        break
                    responses.put_nowait(line)
            except (OSError, ValueError, queue.Full):
                pass

        self._reader = threading.Thread(target=read, name="pipeline-cli-reader", daemon=True)
        self._reader.start()

    def execute(self, operation: str, **request: Any) -> dict[str, Any]:
        payload = json.dumps(dict(request, op=operation), separators=(",", ":"), allow_nan=False).encode("utf-8")
        if len(payload) > 1024 * 1024:
            raise ValueError("pipeline workflow request exceeds one MiB")
        with self._lock:
            try:
                self._start()
                assert self._process is not None and self._process.stdin is not None
                self._process.stdin.write(payload + b"\n")
                self._process.stdin.flush()
                response = self._responses.get(timeout=self.timeout)
                if isinstance(response, Exception):
                    raise response
                result = json.loads(response)
                if not isinstance(result, dict):
                    raise ValueError("pipeline CLI returned a non-object response")
                return result
            except (OSError, ValueError, RuntimeError, queue.Empty) as error:
                self.close()
                raise RuntimeError(f"offline pipeline workflow unavailable: {error}; build KimPeanutPipeline first") from error

    def close(self) -> None:
        with self._lock:
            process, self._process = self._process, None
            if process is None:
                return
            if process.stdin:
                process.stdin.close()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=2)
            if process.stdout:
                process.stdout.close()
            if self._reader:
                self._reader.join(timeout=1)
            self._reader = None
