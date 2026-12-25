#!/usr/bin/env python3
"""Run clang-tidy, clazy and qmllint on the files changed on this branch.

Changed means: differs from the merge-base with --base (default origin/main, else main), including
uncommitted and untracked files. --all lints the whole tree. A changed header is linted through its
matching .cpp (or, without one, a few .cpp files that include it); only findings in changed files
are reported unless --all is given.

Needs a build directory configured with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON (cpp and clazy) and
generated sources, so build first. qmllint reuses the arguments of the drift_qmllint target
(<build>/.rcc/qmllint/drift.rsp). Prints findings as file:line: check: message and exits 1 on any
error-level finding. clang-tidy errors are the WarningsAsErrors groups in .clang-tidy, qmllint errors
are the "error" categories in .qmllint.ini, and clazy errors are findings of the bug-finding checks in
cmake/clazy-checks.txt; the performance and style checks in cmake/clazy-warn-checks.txt are printed
as warnings and do not fail the run. See AGENTS.md, "Linting".

Exit codes:
  0  no error-level findings
  1  error-level findings
  2  the tools could not do their job: missing build directory or tool, a tool older than the minimum
     (clang-tidy >= LLVM 18, clazy built against LLVM >= 18, Qt 6 qmllint >= 6.11), a clang-tidy or clazy
     configuration error, a finding in a file that is not C++ source (such as .clang-tidy itself), or a
     clang-tidy/clazy run that failed without reporting any finding
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
CPP_EXT = (".cpp", ".cc", ".cxx")
HEADER_EXT = (".h", ".hpp", ".hh")
MAX_INCLUDERS = 3
MIN_CLANG_TIDY_LLVM = 18
MIN_CLAZY_LLVM = 18
MIN_QMLLINT = (6, 11)
CPP_LIKE_EXT = CPP_EXT + HEADER_EXT + (".c", ".mm", ".m", ".inc", ".ipp", ".tpp", ".tcc")
CONFIG_ERROR = re.compile(r"unknown key|Error parsing|invalid configuration|unknown check|Invalid check|"
                          r"No checks were requested|no checks enabled|Could not find closing", re.I)
# The source lines clang quotes under a diagnostic, whose text may well say "unknown key".
QUOTED_SOURCE = re.compile(r"^ *\d* \|.*$", re.M)
FINDING = re.compile(r"^(?P<file>/[^:]+|[A-Za-z]:[^:]+):(?P<line>\d+):(?:\d+:)? (?P<sev>warning|error): "
                     r"(?P<msg>.*?)(?: \[(?P<check>[^\]]+)\])?$")


def die(message: str) -> None:
    """Setup problem (exit 2), as opposed to lint findings (exit 1)."""
    print(message, file=sys.stderr)
    sys.exit(2)


class ToolError(Exception):
    pass


def tool_version(exe: str, pattern: str) -> tuple[int, ...] | None:
    out = subprocess.run([exe, "--version"], capture_output=True, text=True)
    m = re.search(pattern, out.stdout + out.stderr)
    return tuple(int(x) for x in m[1].split(".")) if m else None


def require_llvm(exe: str, name: str, minimum: int) -> None:
    v = tool_version(exe, r"LLVM version (\d+(?:\.\d+)*)")
    if not v or v[0] < minimum:
        die(f"error: {name} ({exe}) is built against LLVM {'.'.join(map(str, v)) if v else 'unknown'}, "
            f"need LLVM >= {minimum}")


def git(*args: str, check: bool = True) -> str:
    out = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    if check and out.returncode != 0:
        die(f"error: git {' '.join(args)}: {out.stderr.strip()}")
    return out.stdout


def default_base() -> str:
    has_origin = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--verify", "-q", "origin/main"],
                                capture_output=True).returncode == 0
    return "origin/main" if has_origin else "main"


def changed_files(base: str) -> list[Path]:
    merge_base = git("merge-base", base, "HEAD").strip()
    names = git("diff", "--name-only", "--diff-filter=d", merge_base).splitlines()
    names += git("ls-files", "--others", "--exclude-standard").splitlines()
    return sorted({ROOT / n for n in names if (ROOT / n).is_file()})


def all_files() -> list[Path]:
    return sorted(ROOT / n for n in git("ls-files", "src").splitlines())


def jobs() -> int:
    cpus = os.cpu_count() or 1
    try:
        with open("/proc/meminfo") as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return max(1, min(cpus, int(int(line.split()[1]) / 1024 / 1024 / 2)))
    except OSError:
        pass
    return cpus


def load_compile_db(build: Path) -> set[Path]:
    db = build / "compile_commands.json"
    if not db.is_file():
        die(f"error: {db} not found. Configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "
                 f"(cmake -B {build.name} -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ...) and build first so the "
                 "generated sources exist")
    return {Path(e["file"]).resolve() for e in json.loads(db.read_text())}


def cpp_targets(files: list[Path], in_db: set[Path], everything: bool) -> list[Path]:
    src = ROOT / "src"
    sources = sorted(f for f in in_db if src in f.parents and f.suffix in CPP_EXT)
    if everything:
        return sources
    targets: set[Path] = set()
    sourceset = set(sources)
    pending_headers = []
    for f in files:
        if src not in f.parents:
            continue
        if f.suffix in CPP_EXT:
            if f in sourceset:
                targets.add(f)
            else:
                print(f"note: {f.relative_to(ROOT)} is not in the compile database, skipped")
        elif f.suffix in HEADER_EXT:
            twin = next((s for s in (f.with_suffix(e) for e in CPP_EXT) if s in sourceset), None)
            if twin:
                targets.add(twin)
            else:
                pending_headers.append(f)
    if pending_headers:
        texts = {s: s.read_text(errors="replace") for s in sources}
        for h in pending_headers:
            rel = h.relative_to(src).as_posix()
            includers = [s for s, t in texts.items() if f'"{rel}"' in t or f'"{h.name}"' in t][:MAX_INCLUDERS]
            if not includers:
                print(f"note: no .cpp includes {h.relative_to(ROOT)}, skipped")
            targets.update(includers)
    return sorted(targets)


def parse_findings(output: str, tool: str, all_errors: bool) -> list[tuple[Path, int, str, str, bool]]:
    found = []
    for line in output.splitlines():
        m = FINDING.match(line)
        if not m:
            continue
        # HeaderFilterRegex cannot hide these: clang-tidy keeps a header diagnostic when one of its
        # notes lies in the main file, as analyzer path notes into vendored code (cgltf) always do.
        if (ROOT / "third_party") in Path(m["file"]).resolve().parents:
            continue
        check = (m["check"] or "compiler").split(",")[0]
        if check.startswith("-Wclazy-"):
            check = "clazy-" + check[len("-Wclazy-"):]
        # Compiler diagnostics on a file that does not build are not lint findings, but are never silent.
        found.append((Path(m["file"]).resolve(), int(m["line"]), check, m["msg"],
                      all_errors or m["sev"] == "error"))
    return found


def read_checks(name: str) -> list[str]:
    return [c for c in (ROOT / "cmake" / name).read_text().strip().split(",") if c]


def run_tool(cmd: list[str], tool: str, all_errors: bool, error_checks: set[str] | None = None):
    out = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    text = out.stdout + "\n" + out.stderr
    if CONFIG_ERROR.search(QUOTED_SOURCE.sub("", text)):
        raise ToolError(f"error: {tool} configuration error running {' '.join(cmd)}:\n{text.strip()}")
    found = parse_findings(text, tool, all_errors)
    if error_checks is not None:
        found = [(p, ln, c, m, c.removeprefix("clazy-") in error_checks) for p, ln, c, m, _ in found]
    for path, line, _, msg, _ in found:
        if ROOT in path.parents and path.suffix.lower() not in CPP_LIKE_EXT:
            raise ToolError(f"error: {tool} reported a finding in a non-C++ file, {path}:{line}: {msg}\n"
                            "This is usually a configuration problem, not a lint finding.")
    if out.returncode != 0 and not found:
        raise ToolError(f"error: {tool} failed (exit {out.returncode}) without findings: {' '.join(cmd)}\n"
                        f"{text.strip()}")
    return found


def run_parallel(cmds: list[list[str]], tool: str, all_errors: bool, n: int, error_checks: set[str] | None = None):
    results = []
    try:
        with ThreadPoolExecutor(max_workers=n) as pool:
            for i, res in enumerate(pool.map(lambda c: run_tool(c, tool, all_errors, error_checks), cmds), 1):
                print(f"\r{tool}: {i}/{len(cmds)}", end="", file=sys.stderr, flush=True)
                results.extend(res)
    except ToolError as e:
        print(file=sys.stderr)
        die(str(e))
    print(file=sys.stderr)
    return results


def qmllint_exe() -> str | None:
    cands = [os.environ.get("QMLLINT"), "qmllint6", "/usr/lib/qt6/bin/qmllint", "qmllint"]
    seen = []
    for c in filter(None, cands):
        exe = shutil.which(c)
        if not exe:
            continue
        v = tool_version(exe, r"qmllint (\d+(?:\.\d+)*)")
        if v and v >= MIN_QMLLINT:
            return exe
        seen.append(f"{exe} ({'.'.join(map(str, v)) if v else 'unknown version'})")
    if seen:
        die(f"error: qmllint must be Qt {'.'.join(map(str, MIN_QMLLINT))} or newer, found only: {', '.join(seen)}. "
            "Put the Qt 6 one (for example /usr/lib/qt6/bin/qmllint) on PATH or set QMLLINT")
    return None


def run_qml(files: list[Path], build: Path, everything: bool, n: int):
    rsp = build / ".rcc" / "qmllint" / "drift.rsp"
    if not rsp.is_file():
        die(f"error: {rsp} not found. Configure the build directory ({build.name}) first; "
                 "it is written for the drift_qmllint target")
    exe = qmllint_exe()
    if not exe:
        die("error: Qt 6 qmllint not found; put it on PATH or set QMLLINT")
    # The response file ends with the QML files of the whole module; the options come before them.
    args = [a for a in rsp.read_text().splitlines() if a and not a.endswith((".qml", ".js"))]
    targets = [f for f in files if f.suffix == ".qml" and (ROOT / "src") in f.parents] if not everything else \
        sorted(f for f in files if f.suffix == ".qml")
    if not targets:
        return [], 0
    # One qmllint process per file: linting a module component in the same run as a file that uses
    # it makes qmllint lose that component's base type (Main.qml linted with LazyLoader.qml sees
    # LazyLoader without Loader's sourceComponent), which reports hundreds of false errors.
    def lint_one(target: Path):
        out = subprocess.run([exe, *args, "--json", "-", str(target)], capture_output=True, text=True, cwd=ROOT)
        try:
            return json.loads(out.stdout)["files"]
        except json.JSONDecodeError:
            die(f"error: qmllint gave no JSON for {target} (exit {out.returncode}):\n{out.stdout}{out.stderr}")

    found = []
    with ThreadPoolExecutor(max_workers=n) as pool:
        for i, entries in enumerate(pool.map(lint_one, targets), 1):
            print(f"\rqmllint: {i}/{len(targets)}", end="", file=sys.stderr, flush=True)
            for entry in entries:
                for w in entry["warnings"]:
                    found.append((Path(entry["filename"]).resolve(), w.get("line", 0), w.get("id") or "qmllint",
                                  w["message"], w["type"] in ("critical", "error", "fatal")))
    print(file=sys.stderr)
    return found, len(targets)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*", help="lint these files instead of the changed ones")
    ap.add_argument("--base", help="base ref (default origin/main, else main)")
    ap.add_argument("--all", action="store_true", help="lint the whole tree instead of the changed files")
    ap.add_argument("--build-dir", default="build", help="build directory (default build)")
    ap.add_argument("--only", action="append", choices=["cpp", "clazy", "qml"],
                    help="run only this tool (repeatable)")
    ap.add_argument("--require-clazy", action="store_true", help="fail when clazy-standalone is not installed")
    ap.add_argument("-j", "--jobs", type=int, default=0, help="parallel jobs (default: from free memory)")
    args = ap.parse_args()

    tools = set(args.only or ["cpp", "clazy", "qml"])
    build = Path(args.build_dir)
    build = (build if build.is_absolute() else ROOT / build).resolve()
    n = args.jobs or jobs()
    base = args.base or default_base()
    explicit = [Path(p).resolve() for p in args.paths]
    files = explicit or (all_files() if args.all else changed_files(base))
    if not args.all and not explicit:
        print(f"base: {base}, {len(files)} changed files")

    findings: list[tuple[Path, int, str, str, bool]] = []
    scanned = 0

    if tools & {"cpp", "clazy"}:
        tidy = shutil.which("clang-tidy")
        clazy = shutil.which("clazy-standalone")
        if "clazy" in tools and not clazy:
            if args.require_clazy:
                die("error: clazy-standalone is not installed (install clazy)")
            print("note: clazy-standalone is not installed, skipping clazy")
            tools.discard("clazy")
        if "cpp" in tools and not tidy:
            die("error: clang-tidy is not installed")
        if "cpp" in tools:
            require_llvm(tidy, "clang-tidy", MIN_CLANG_TIDY_LLVM)
        if "clazy" in tools:
            require_llvm(clazy, "clazy-standalone", MIN_CLAZY_LLVM)
        targets = cpp_targets(files, load_compile_db(build), args.all)
        scanned += len(targets)
        if "cpp" in tools and targets:
            findings += run_parallel([[tidy, "-p", str(build), "--quiet", str(t)] for t in targets],
                                     "clang-tidy", False, n)
        if "clazy" in tools and targets:
            error_checks = read_checks("clazy-checks.txt")
            checks = ",".join(error_checks + read_checks("clazy-warn-checks.txt"))
            findings += run_parallel([[clazy, "-p", str(build), f"--checks={checks}", str(t)] for t in targets],
                                     "clazy", True, n, set(error_checks))

    if "qml" in tools:
        qml_found, count = run_qml(files, build, args.all, n)
        findings += qml_found
        scanned += count

    if not args.all:
        changed = set(files)
        findings = [f for f in findings if f[0] in changed]

    seen = set()
    errors = Counter()
    others = Counter()
    for path, line, check, msg, is_error in sorted(findings, key=lambda f: (str(f[0]), f[1], f[2])):
        key = (path, line, check, msg)
        if key in seen:
            continue
        seen.add(key)
        try:
            shown = path.relative_to(ROOT)
        except ValueError:
            shown = path
        print(f"{shown}:{line}: {check}: {msg}{'' if is_error else ' (warning)'}")
        (errors if is_error else others)[check] += 1

    print(f"\n{scanned} files linted, {sum(errors.values())} errors, {sum(others.values())} warnings")
    for label, counter in (("errors", errors), ("warnings", others)):
        for check, count in counter.most_common():
            print(f"  {label[:-1]:7} {count:5}  {check}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
