#!/usr/bin/env python3
"""Load the full drift editor with a throwaway profile and report QML errors.

A green build and ctest do not load the QML tree; this does. The profile lives in a temp dir, with
Quick Setup marked done so the editor itself loads. drift runs with --smoke-load: it opens the
intended shell, waits until its Loaders are ready and a frame was presented after that, closes the
window and exits (src/app/QmlRunCheck.cpp). Exit 0 only when that run exited 0 on its own, wrote
its completion record and raised no QML diagnostic; 1 otherwise. A signal death or a timeout is a
failure, offscreen included.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import sys
import tempfile
from pathlib import Path

import qmlrun

APP_DIR = "CutWire Drift"
# Seconds the process gets past its in-app watchdog before it is killed.
KILL_MARGIN = 30


def make_profile(tmp: Path, copy_config: bool) -> None:
    config = tmp / "config" / APP_DIR
    source = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / APP_DIR
    if copy_config and source.is_dir():
        shutil.copytree(source, config)
    else:
        config.mkdir(parents=True)
        # English, so the log reads the same everywhere.
        (config / f"{APP_DIR}.conf").write_text(
            "[setup]\nquickSetupDone=true\n\n[ui]\nlanguage=en\nlanguageChosen=true\n")


def evaluate(result: qmlrun.Run, records: list[dict]) -> dict:
    problems = qmlrun.process_problems(result, records)
    issues = [qmlrun.describe(d) for d in qmlrun.unexpected(records)]
    shell = qmlrun.targets(records).get("Shell")
    if records and not shell and not problems:
        problems.append("no Shell result")
    if shell and shell["status"] != "passed" and not issues:
        problems.append(f"Shell {shell['status']} in phase {shell['phase']}")
    if result.returncode != 0 and not problems and not issues:
        problems.append(f"exit code {result.returncode}")
    return {"status": "ok" if not problems and not issues else "failed", "exit": result.returncode,
            "timedOut": result.timed_out, "phase": shell["phase"] if shell else None,
            "problems": problems, "issues": issues}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("project", nargs="?", help="optional project to open")
    ap.add_argument("--build-dir")
    ap.add_argument("--timeout", type=int, default=60,
                    help="watchdog seconds for the editor to load, present and close (default 60)")
    ap.add_argument("--copy-config", action="store_true",
                    help=f"start from a copy of your ~/.config/{APP_DIR} instead of a blank profile")
    ap.add_argument("--offscreen", action=argparse.BooleanOptionalAction, default=True,
                    help="QT_QPA_PLATFORM=offscreen (default)")
    ap.add_argument("--keep", action="store_true", help="keep the temp profile and log")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    _, binary = qmlrun.find_binary(args.build_dir)
    tmp = Path(tempfile.mkdtemp(prefix="drift-smoke-"))
    try:
        make_profile(tmp, args.copy_config)
        env = dict(os.environ, XDG_DATA_HOME=str(tmp / "data"), XDG_CONFIG_HOME=str(tmp / "config"),
                   XDG_CACHE_HOME=str(tmp / "cache"))
        if args.offscreen:
            env["QT_QPA_PLATFORM"] = "offscreen"
        diagnostics = tmp / "diagnostics.jsonl"
        cmd = [str(binary), "--smoke-load", f"--diagnostics-out={diagnostics}", f"--watchdog={args.timeout}",
               *([args.project] if args.project else [])]
        run = qmlrun.run(cmd, env, args.timeout + KILL_MARGIN)
        (tmp / "drift.log").write_text(run.output)
        result = evaluate(run, qmlrun.read_records(diagnostics))
    finally:
        if not args.keep:
            shutil.rmtree(tmp, ignore_errors=True)

    result["log"] = str(tmp / "drift.log") if args.keep else ""
    if args.json:
        print(json.dumps(result, indent=1))
    else:
        print(f"{result['status']}: exit {result['exit']}{' after timeout' if result['timedOut'] else ''}, "
              f"shell reached phase {result['phase']}")
        for line in result["problems"] + result["issues"]:
            print(f"  {line}")
        if args.keep:
            print(f"  log: {tmp / 'drift.log'}, diagnostics: {tmp / 'diagnostics.jsonl'}")
    return 0 if result["status"] == "ok" else 1


if __name__ == "__main__":
    sys.exit(main())
