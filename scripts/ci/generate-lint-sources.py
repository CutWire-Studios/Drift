#!/usr/bin/env python3
"""Generate moc headers and Drift/drift.qmltypes for linting without compiling C++ libraries.

Qt's qt_extract_metatypes() and qmltyperegistrar rules only read moc JSON output, never compiled
object files or static archives, yet CMake attaches target-level library dependencies to the
meta_types/*.json custom commands. Running `cmake --build --target drift_qmltyperegistration`
therefore compiles all of driftcore/driftengine/driftapp (~20 min in CI) before qmltyperegistrar
runs for 0.2 s.

This script runs the *_autogen targets (which require CMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF so they
only run moc) and then invokes the exact metatypes-extraction and qmltyperegistrar commands
recorded in build.ninja.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

AUTOGEN_TARGETS = [
    "driftcore_autogen",
    "driftaudiodsp_autogen",
    "driftprocedural_autogen",
    "driftforge_autogen",
    "driftengine_autogen",
    "driftsurfaces_autogen",
    "driftapp_autogen",
    "drift_autogen",
    "drift_copy_qml",
    "drift_copy_res",
]

METATYPE_TARGETS = [
    "driftcore",
    "driftsurfaces",
    "driftengine",
    "driftapp",
    "drift",
]


def parse_ninja_commands(ninja_path: Path) -> list[tuple[str, str]]:
    """Return (build_header_line, command_string) for every CUSTOM_COMMAND rule."""
    rules: list[tuple[str, str]] = []
    lines = ninja_path.read_text(encoding="utf-8").splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("build ") and ": CUSTOM_COMMAND" in line:
            header = line
            cmd = ""
            i += 1
            while i < len(lines) and lines[i].startswith("  "):
                stripped = lines[i].strip()
                if stripped.startswith("COMMAND = "):
                    cmd = stripped[len("COMMAND = "):]
                i += 1
            if cmd:
                rules.append((header, cmd))
        else:
            i += 1
    return rules


def run_shell(cmd: str, cwd: Path, label: str) -> None:
    print(f"==> {label}", flush=True)
    res = subprocess.run(cmd, shell=True, cwd=cwd)
    if res.returncode != 0:
        sys.exit(f"error: {label} failed with exit code {res.returncode}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("build_dir", nargs="?", default="build", help="configured Ninja build directory")
    args = ap.parse_args()

    build = Path(args.build_dir).resolve()
    ninja_file = build / "build.ninja"
    if not ninja_file.is_file():
        sys.exit(f"error: {ninja_file} not found")

    subprocess.run(
        ["cmake", "--build", str(build), "--parallel", "--target", *AUTOGEN_TARGETS],
        check=True,
    )

    rules = parse_ninja_commands(ninja_file)

    def find_cmd(pattern: str) -> str:
        rx = re.compile(pattern)
        for header, cmd in rules:
            outputs = header.split(":", 1)[0]
            if rx.search(outputs):
                return cmd.replace("$$", "$")
        sys.exit(f"error: no CUSTOM_COMMAND output matching {pattern!r} in {ninja_file}")

    for target in METATYPE_TARGETS:
        extract = find_cmd(rf"\bmeta_types/{re.escape(target)}_json_file_list\.txt\b")
        run_shell(extract, build, f"extract automoc json list ({target})")
        collect = find_cmd(rf"\bmeta_types/qt6{re.escape(target)}_metatypes\.json\b")
        run_shell(collect, build, f"moc --collect-json ({target})")

    qmltypes = find_cmd(r"\bDrift/drift\.qmltypes\b")
    run_shell(qmltypes, build, "qmltyperegistrar (Drift/drift.qmltypes)")

    out = build / "Drift" / "drift.qmltypes"
    if not out.is_file() or out.stat().st_size == 0:
        sys.exit(f"error: expected non-empty {out}")
    print(f"Generated {out} ({out.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
