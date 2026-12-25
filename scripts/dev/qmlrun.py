"""Shared by previews.py and smoke_load.py: find the drift executable, run it portably and read the
records its QML check (src/app/QmlRunCheck.cpp) writes to --diagnostics-out.

A run passes only when the process exited 0 on its own, within the timeout, and wrote its
"complete" record; a signal death, a timeout or a missing completion record is always a failure.
"""

from __future__ import annotations

import json
import os
import signal
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Single-config generators put the executable at the top of the build dir; macOS builds a bundle.
EXECUTABLES = ("drift", "drift.exe", "drift.app/Contents/MacOS/drift")
# How long drift gets to exit after a terminate request before it is killed.
STOP_GRACE = 5.0


def find_binary(explicit: str | None) -> tuple[Path, Path]:
    candidates = [Path(explicit)] if explicit else [ROOT / "build-dev", ROOT / "build"]
    for d in candidates:
        for name in EXECUTABLES:
            if (d / name).is_file():
                return d, d / name
    sys.exit(f"error: no {' or '.join(EXECUTABLES)} in {', '.join(str(c) for c in candidates)} (use --build-dir)")


@dataclass
class Run:
    returncode: int
    timed_out: bool
    output: str


def _signal_group(pid: int, sig: int) -> None:
    try:
        os.killpg(pid, sig)
    except ProcessLookupError:
        pass  # the group already exited


def stop(proc: subprocess.Popen) -> None:
    # drift does not always exit on a terminate request, so escalate. On POSIX the whole process
    # group, so helpers drift started (llama-server, ffmpeg) go too.
    if os.name == "posix":
        _signal_group(proc.pid, signal.SIGTERM)
    else:
        proc.terminate()
    try:
        proc.wait(timeout=STOP_GRACE)
        return
    except subprocess.TimeoutExpired:
        pass
    if os.name == "posix":
        _signal_group(proc.pid, signal.SIGKILL)
    else:
        proc.kill()
    proc.wait()


def run(cmd: list[str], env: dict, timeout: float) -> Run:
    extra = {"start_new_session": True} if os.name == "posix" else {}
    proc = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace", **extra)
    try:
        out, _ = proc.communicate(timeout=timeout)
        return Run(proc.returncode, False, out)
    except subprocess.TimeoutExpired:
        stop(proc)
        out, _ = proc.communicate()
        return Run(proc.returncode, True, out)


def read_records(path: Path) -> list[dict]:
    if not path.is_file():
        return []
    records = []
    for line in path.read_text(errors="replace").splitlines():
        try:
            records.append(json.loads(line))
        except json.JSONDecodeError:
            pass  # a truncated last line; the missing completion record reports it
    return records


def signal_name(number: int) -> str:
    try:
        return signal.Signals(number).name
    except ValueError:
        return f"signal {number}"


def process_problems(result: Run, records: list[dict]) -> list[str]:
    """Why the process did not end cleanly, independent of what its records say."""
    problems = []
    if result.timed_out:
        problems.append("timed out and was killed")
    elif result.returncode < 0:
        problems.append(f"killed by {signal_name(-result.returncode)}")
    if not any(r.get("kind") == "complete" for r in records):
        problems.append("no completion record (crashed, killed, or not run with the QML check)")
    return problems


def unexpected(records: list[dict]) -> list[dict]:
    return [r for r in records if r.get("kind") == "diagnostic" and not r.get("expected")]


def targets(records: list[dict]) -> dict[str, dict]:
    return {r["target"]: r for r in records if r.get("kind") == "target"}


def describe(record: dict) -> str:
    where = f"{record['url']}:{record['line']}: " if record.get("url") else ""
    return f"{where}{record['message']} [{record.get('source')}, phase {record.get('phase')}]"
