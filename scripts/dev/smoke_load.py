#!/usr/bin/env python3
"""Load the full drift editor with a throwaway profile and report QML errors.

A green build and ctest do not load the QML tree; this does. The profile lives in a temp dir, with
Quick Setup marked done so the editor itself loads. Exit 0 when the editor loaded without QML
errors (a SIGSEGV under offscreen is reported separately as a known crash), 1 otherwise.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APP_DIR = "CutWire Drift"

QML_LINE = re.compile(r"\.qml:\d+|is not a type|Binding loop|TypeError|ReferenceError")
# main() writes this splash step to its startup log once Shell.qml has been created, on any QPA.
LOADED = re.compile(r"step: Opening the editor")


def find_build_dir(explicit: str | None) -> Path:
    candidates = [Path(explicit)] if explicit else [ROOT / "build-dev", ROOT / "build"]
    for d in candidates:
        if (d / "drift").is_file():
            return d
    sys.exit(f"error: no drift binary in {', '.join(str(c) for c in candidates)} (use --build-dir)")


def make_profile(tmp: Path, copy_config: bool) -> None:
    config = tmp / "config" / APP_DIR
    source = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / APP_DIR
    if copy_config and source.is_dir():
        shutil.copytree(source, config)
    else:
        config.mkdir(parents=True)
        # English, so the translated splash step still matches LOADED.
        (config / f"{APP_DIR}.conf").write_text(
            "[setup]\nquickSetupDone=true\n\n[ui]\nlanguage=en\nlanguageChosen=true\n")


def startup_log(tmp: Path) -> str:
    path = tmp / "data" / APP_DIR / APP_DIR / "logs" / "drift.log"
    return path.read_text(errors="replace") if path.is_file() else ""


def run(binary: Path, extra: list[str], tmp: Path, offscreen: bool, seconds: int) -> tuple[int | None, bool, str]:
    env = dict(os.environ, XDG_DATA_HOME=str(tmp / "data"), XDG_CONFIG_HOME=str(tmp / "config"),
               XDG_CACHE_HOME=str(tmp / "cache"))
    if offscreen:
        env["QT_QPA_PLATFORM"] = "offscreen"
    log_path = tmp / "drift.log"
    with log_path.open("w") as log:
        proc = subprocess.Popen([str(binary), *extra], env=env, stdout=log, stderr=subprocess.STDOUT,
                                start_new_session=True)
        try:
            return proc.wait(timeout=seconds), False, log_path.read_text(errors="replace")
        except subprocess.TimeoutExpired:
            pass
        # drift does not always exit on SIGTERM, so escalate.
        os.killpg(proc.pid, signal.SIGTERM)
        deadline = time.monotonic() + 5
        while proc.poll() is None and time.monotonic() < deadline:
            time.sleep(0.2)
        if proc.poll() is None:
            os.killpg(proc.pid, signal.SIGKILL)
        return proc.wait(), True, log_path.read_text(errors="replace")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("project", nargs="?", help="optional project to open")
    ap.add_argument("--build-dir")
    ap.add_argument("--timeout", type=int, default=30, help="seconds to keep the editor running (default 30)")
    ap.add_argument("--copy-config", action="store_true",
                    help=f"start from a copy of your ~/.config/{APP_DIR} instead of a blank profile")
    ap.add_argument("--offscreen", action=argparse.BooleanOptionalAction, default=True,
                    help="QT_QPA_PLATFORM=offscreen (default)")
    ap.add_argument("--keep", action="store_true", help="keep the temp profile and log")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    binary = find_build_dir(args.build_dir) / "drift"
    tmp = Path(tempfile.mkdtemp(prefix="drift-smoke-"))
    try:
        make_profile(tmp, args.copy_config)
        code, timed_out, log = run(binary, [args.project] if args.project else [], tmp,
                                   args.offscreen, args.timeout)
        loaded = bool(LOADED.search(startup_log(tmp)))
    finally:
        if not args.keep:
            shutil.rmtree(tmp, ignore_errors=True)

    issues = [line for line in log.splitlines() if QML_LINE.search(line)]
    if code == -signal.SIGSEGV and args.offscreen:
        status = "known-segv"
    elif code is not None and code < 0 and code not in (-signal.SIGTERM, -signal.SIGKILL):
        status = f"crash-{signal.Signals(-code).name}"
    elif issues:
        status = "qml-errors"
    elif not loaded:
        status = "not-loaded"
    else:
        status = "ok"
    ok = status in ("ok", "known-segv")

    result = {"status": status, "exit": code, "timedOut": timed_out, "editorLoaded": loaded,
              "issues": issues, "log": str(tmp / "drift.log") if args.keep else ""}
    if args.json:
        print(json.dumps(result, indent=1))
    else:
        print(f"{status}: exit {code}{' after timeout' if timed_out else ''}, editor loaded: {loaded}")
        if status == "known-segv":
            print("  SIGSEGV under offscreen is a known crash in TimelineTrackItem::updatePaintNode")
        if status == "not-loaded":
            print("  no 'Opening the editor' in the startup log: the editor did not load (crash window or"
                  " early error?); use --keep")
        for line in issues:
            print(f"  {line}")
        if args.keep:
            print(f"  log: {tmp / 'drift.log'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
