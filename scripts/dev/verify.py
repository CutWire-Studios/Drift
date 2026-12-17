#!/usr/bin/env python3
"""Run Drift's tests for a verification profile and reconcile the evidence.

  doctor  check the tools, the build directory and the profile's CTest registrations
  pr, full  quick's machinery for the pr / full profile (--platform native only)
  qualify   repeat suites serial and parallel in several orders; fail on any difference
  release   check collected summary.json files against the required platforms
  quick   build the selected suites' test executables, run them and write a report
  schemas validate the shipped data files against the files registry, before any build
  contracts  validate the generated project schemas, a writer-made project and the MCP tool schemas
  qml     smoke-load the editor, self-test the QML check, then load every preview fixture
  memory  run the lifetime cycles and the smoke load under ASan/LSan/UBSan
  suppressions  check the sanitizer suppression counts against the recorded ones

Suites labelled `qtest` (tests/CMakeLists.txt) are run directly from the command, working
directory and environment CTest reports (`ctest --show-only=json-v1`), with QtTest's
`-o <file>,xml -o -,txt`, because CTest cannot pass extra arguments to one test. Every other
suite runs through ctest. Profiles, unsupported cases and mandatory entry points are in
tests/verification.json.

Only the selected suites' executables are built (`cmake --build --target ...`, not `drift`), from
the suite-to-target map CMake writes to <build>/verification-targets.json. --no-build skips that,
--list prints the targets and suites without building. --changed <ref> narrows the selection to the
suites whose test source changed since <ref> (plus staged, unstaged and untracked files); any other
change (src/, headers, CMake, data) selects the whole profile instead. It is refused for the `pr`
profile, which is release evidence.

-j/--jobs N runs up to N suites at once: the direct QtTest runs first, scheduled like `ctest -j`
(suites sharing a RESOURCE_LOCK never overlap, PROCESSORS counts against N), then `ctest -j N` for
the rest. The locks come from the `parallel` classification in tests/verification.json.

Reports go to <build>/verification/<run-id>/: summary.json, junit.xml (ctest's, for the suites
ctest ran), timings.json, environment.json and one log per suite.

`memory --preset asan-ubsan` runs the Lifecycle suite and the editor smoke load in a build configured
with that preset (DRIFT_SANITIZE has `address`), under ASan/LSan/UBSan with halt-on-error and the
suppressions in tools/sanitizers/. A step only counts as leak-checked when it ends with a sanitizer
report (exit 1) or reaches the ASan runtime's exit handler (`atexit=1` prints "AddressSanitizer exit
stats"); a step that was killed, timed out or died without a report did not run the leak check, and
that is exit 2 whatever else it reported. It does not build: `cmake --build --preset asan-ubsan`.

`suppressions` checks that every tools/sanitizers/*.supp holds exactly the number of entries
recorded in tests/verification.json "sanitizers", so a suppression is never added silently. With
--log it also totals the LSan "Suppressions used" tables in a test log (print_suppressions=1).

`schemas` assigns every shipped file under files.roots in tests/verification.json to the first rule
whose pattern matches: validators to run here, a loader (the suite or check that loads it) or a
class that is not validated (docs, third-party, ...). An unassigned file is incomplete evidence. It
needs jsonschema (scripts/dev/requirements-verify.txt) in a virtualenv:
  python3 -m venv ~/.venvs/drift-verify && ~/.venvs/drift-verify/bin/pip install -r scripts/dev/requirements-verify.txt

`contracts` runs <build>/tests/contractsexport (cmake --build <build> --target contractsexport), which
writes a small project folder with the real writer, the schemas ProjectSchema generates into its
.drift/schema/, and every MCP tool descriptor (mcp-tools.json). Each schema is checked against the
Draft 2020-12 metaschema, each project file against the schema its `$schema` names (local files only),
and each tool's inputSchema against the metaschema. A mutated project file, schema and tool schema
must each be rejected. --export-dir/--no-export validate an export made elsewhere (for example in a
build container), with the same jsonschema venv as `schemas`.

Exit codes: 0 every selected requirement met, 1 a test or product failure, 2 an invalid
selection, a missing prerequisite or incomplete evidence.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import random
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import types
import xml.etree.ElementTree as ET
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
POLICY = ROOT / "tests" / "verification.json"

OK, FAILED, INCOMPLETE = 0, 1, 2
# CTest's default per-test timeout when a test sets no TIMEOUT (DART_TESTING_TIMEOUT).
CTEST_DEFAULT_TIMEOUT = 1500
# The properties a direct run reproduces (RESOURCE_LOCK and PROCESSORS through run_scheduled). Any
# other one would make it differ from ctest's run.
DIRECT_RUN_PROPERTIES = {"WORKING_DIRECTORY", "ENVIRONMENT", "LABELS", "TIMEOUT", "RESOURCE_LOCK", "PROCESSORS"}
SUITE_FUNCTIONS = {"initTestCase", "cleanupTestCase"}
QT_FINISHED = re.compile(r"^\*{9} Finished testing of \S+ \*{9}$", re.M)


class SelectionError(Exception):
    pass


def platform_key() -> str:
    return {"win32": "windows", "darwin": "macos", "emscripten": "wasm"}.get(sys.platform, sys.platform)


def problem(kind: str, suite: str | None, detail: str, case: str | None = None, failure: bool = False) -> dict:
    return {"kind": kind, "suite": suite, "case": case, "detail": detail,
            "severity": "failure" if failure else "incomplete"}


# --- inventory and selection -------------------------------------------------------------------

def parse_inventory(doc: dict) -> dict[str, dict]:
    suites = {}
    for t in doc["tests"]:
        props = {p["name"]: p["value"] for p in t.get("properties", [])}
        suites[t["name"]] = {
            "command": t.get("command"),
            "cwd": props.get("WORKING_DIRECTORY"),
            "env": props.get("ENVIRONMENT", []),
            "labels": props.get("LABELS", []),
            "timeout": float(props.get("TIMEOUT", CTEST_DEFAULT_TIMEOUT)),
            "locks": props.get("RESOURCE_LOCK", []),
            "processors": int(props.get("PROCESSORS", 1)),
            "unhandled": sorted(set(props) - DIRECT_RUN_PROPERTIES),
        }
    return suites


def load_inventory(build: Path, config: str | None) -> dict[str, dict]:
    cmd = ["ctest", "--test-dir", str(build), "--show-only=json-v1"] + (["-C", config] if config else [])
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode != 0:
        raise SelectionError(f"{shlex.join(cmd)} failed:\n{out.stderr.strip()}")
    return parse_inventory(json.loads(out.stdout))


def select_suites(inventory: dict, requested: list[str], required: list[str]) -> list[str]:
    """The suites to run: --suite names, else the profile's. Raises on anything not registered."""
    names = requested or required
    unknown = [n for n in names if n not in inventory]
    if unknown:
        kind = "unknown --suite" if requested else "required suite not registered"
        raise SelectionError(f"{kind}: {', '.join(unknown)}\nvalid suites: {', '.join(sorted(inventory))}")
    if not names:
        raise SelectionError("empty selection: no suites to run")
    return list(dict.fromkeys(names))


def build_config(cache: dict) -> tuple[bool, str | None]:
    gen = cache.get("CMAKE_GENERATOR", "")
    multi = "Multi-Config" in gen or gen.startswith(("Visual Studio", "Xcode"))
    return multi, cache.get("CMAKE_BUILD_TYPE") or None


def read_cache(build: Path) -> dict:
    cache = {}
    path = build / "CMakeCache.txt"
    if not path.is_file():
        return cache
    for line in path.read_text(errors="replace").splitlines():
        m = re.match(r"^([A-Za-z_][\w.-]*):[A-Z]+=(.*)$", line)
        if m:
            cache[m.group(1)] = m.group(2)
    return cache


# --- QtTest XML --------------------------------------------------------------------------------

def parse_qtest_xml(text: str) -> list[dict]:
    """Results from QtTest's `-o file,xml` (QXmlTestLogger) output; raises ET.ParseError when truncated.

    Each data row is one Incident (pass, fail, skip, xfail, xpass or a blacklisted b* variant)
    carrying its DataTag; an expected failure logs xfail and then the row's final incident.
    """
    root = ET.fromstring(text)
    results = []
    for fn in root.iter("TestFunction"):
        name = fn.get("name")
        dur = fn.find("Duration")
        msecs = float(dur.get("msecs")) if dur is not None else None
        for inc in fn.findall("Incident"):
            tag = (inc.findtext("DataTag") or "").strip()
            results.append({
                "id": f"{name}:{tag}" if tag else name,
                "function": name,
                "tag": tag,
                "outcome": inc.get("type"),
                "reason": (inc.findtext("Description") or "").strip(),
                "functionMsecs": msecs,
            })
    return results


def match_unsupported(entries: list[dict], suite: str, result: dict) -> dict | None:
    for e in entries:
        if e.get("suite") == suite and e["case"] in (result["id"], result["function"]) and e.get("reason"):
            return e
    return None


def reconcile_qtest(suite: str, exit_code: int | None, xml_text: str | None, txt: str,
                    unsupported: list[dict], mandatory: list[str], case: str | None) -> tuple[list[dict], list[dict]]:
    """Results and problems of one direct QtTest run. exit_code None means it timed out."""
    problems = []
    if exit_code is None:
        problems.append(problem("timeout", suite, "the process timed out", failure=True))
    elif exit_code != 0:
        problems.append(problem("process-failed", suite, f"exit code {exit_code}", failure=True))
    if not QT_FINISHED.search(txt):
        problems.append(problem("truncated-output", suite, "no 'Finished testing' line in the text output"))
    if xml_text is None:
        problems.append(problem("missing-report", suite, "QtTest wrote no XML report"))
        return [], problems
    try:
        raw = parse_qtest_xml(xml_text)
    except ET.ParseError as e:
        problems.append(problem("truncated-report", suite, f"QtTest XML does not parse: {e}"))
        return [], problems

    # An expected failure logs xfail and then the row's own pass: fold them into one result.
    results: dict[str, dict] = {}
    for r in raw:
        prev = results.get(r["id"])
        if prev is None:
            results[r["id"]] = r
        elif prev["outcome"] == "xfail" and r["outcome"] in ("xfail", "pass"):
            prev["outcome"] = "xfail"
        else:
            problems.append(problem("duplicate-result", suite, f"{r['id']} reported {prev['outcome']} and {r['outcome']}", r["id"]))
            if r["outcome"] in ("fail", "xpass"):
                results[r["id"]] = r

    any_fail = False
    for r in results.values():
        o = r["outcome"]
        if o in ("fail", "xpass"):
            any_fail = True
            detail = r["reason"] or o
            if r["function"] == "initTestCase":
                detail = f"initTestCase failed, so no test function ran: {detail}"
            problems.append(problem("failed", suite, detail, r["id"], failure=True))
        elif o.startswith("b"):
            problems.append(problem("blacklisted", suite, f"{o}: QtTest BLACKLIST hides this result", r["id"]))
        elif o == "skip":
            entry = match_unsupported(unsupported, suite, r)
            if entry:
                r["outcome"] = "unsupported"
                r["declaredReason"] = entry["reason"]
            else:
                problems.append(problem("unexpected-skip", suite, f"QSKIP not declared unsupported for {platform_key()}: {r['reason']}", r["id"]))

    if exit_code == 0 and any_fail:
        problems.append(problem("green-process-failed-xml", suite, "exit code 0 but the XML reports failures", failure=True))
    if exit_code not in (0, None) and not any_fail:
        problems.append(problem("failed-process-green-xml", suite, "the process failed but its XML has no failure", failure=True))

    functions = {r["function"] for r in results.values()}
    if not any_fail and not functions - SUITE_FUNCTIONS:
        problems.append(problem("empty-selection", suite, f"no test function ran{f' for --case {case}' if case else ''}"))
    if case is None:
        for fn in mandatory:
            if fn not in functions:
                problems.append(problem("missing-entry-point", suite, f"mandatory entry point {fn} did not run", fn))
    return list(results.values()), problems


# --- build and change selection ---------------------------------------------------------------

def load_targets(build: Path) -> dict:
    path = build / "verification-targets.json"
    if not path.is_file():
        raise SelectionError(f"{path} is missing; reconfigure {build} to generate it")
    return json.loads(path.read_text())


def suite_targets(targets: dict, names: list[str]) -> tuple[list[str], list[str]]:
    """The executable targets that build `names`, and the suites with no target (they run as is)."""
    found = [targets["tests"].get(n) for n in names]
    return list(dict.fromkeys(t for t in found if t)), [n for n, t in zip(names, found) if not t]


def changed_files(ref: str) -> list[str]:
    def git(*cmd: str) -> list[str]:
        out = subprocess.run(["git", *cmd], cwd=ROOT, capture_output=True, text=True)
        if out.returncode != 0:
            raise SelectionError(f"git {' '.join(cmd)} failed: {out.stderr.strip()}")
        return out.stdout.splitlines()
    return sorted(set(git("diff", "--name-only", ref) + git("diff", "--name-only", "--cached")
                      + git("diff", "--name-only") + git("ls-files", "--others", "--exclude-standard")))


def select_changed(files: list[str], targets: dict, profile_suites: list[str]) -> tuple[list[str], list[str]]:
    """Suites for a change set and the reasons the selection was broadened to the whole profile.

    A file narrows the selection only when it is a tests/ source of a test executable. Anything
    else could affect any suite, so it selects the whole profile."""
    owners: dict[str, list[str]] = {}
    for target, sources in targets["sources"].items():
        for src in sources:
            if src.startswith("tests/"):
                owners.setdefault(src, []).append(target)
    by_target: dict[str, list[str]] = {}
    for test, target in targets["tests"].items():
        if target:
            by_target.setdefault(target, []).append(test)
    affected: list[str] = []
    reasons = []
    for f in files:
        if f in owners:
            affected += [t for target in owners[f] for t in by_target.get(target, [])]
        else:
            reasons.append(f"{f} is not a test source, so any suite may be affected")
    if reasons:
        affected += profile_suites
    return list(dict.fromkeys(affected)), reasons


def build_targets(build: Path, config: str | None, targets: list[str]) -> int:
    jobs = subprocess.run([sys.executable, str(Path(__file__).with_name("jobs.py"))],
                          capture_output=True, text=True).stdout.strip() or "1"
    cmd = ["cmake", "--build", str(build), "--target", *targets, "-j", jobs] + (["--config", config] if config else [])
    print(f"$ {shlex.join(cmd)}", flush=True)
    return subprocess.run(cmd).returncode


def exit_code_for(problems: list[dict]) -> int:
    if any(p["severity"] == "failure" for p in problems):
        return FAILED
    return INCOMPLETE if problems else OK


# --- running -----------------------------------------------------------------------------------

def qtest_functions(info: dict) -> list[str]:
    out = subprocess.run(info["command"] + ["-functions"], cwd=info["cwd"], env=suite_env(info),
                         capture_output=True, text=True, timeout=120)
    return [l.strip().removesuffix("()") for l in out.stdout.splitlines() if l.strip().endswith("()")]


def suite_env(info: dict) -> dict:
    env = dict(os.environ)
    for kv in info["env"]:
        k, _, v = kv.partition("=")
        env[k] = v
    return env


def run_qtest(name: str, info: dict, case: str | None, out_dir: Path) -> tuple[int | None, str | None, str, float]:
    xml_path = out_dir / f"{name}.qtest.xml"
    log_path = out_dir / f"{name}.log"
    cmd = info["command"] + ([case] if case else []) + ["-o", f"{xml_path},xml", "-o", "-,txt"]
    start = time.monotonic()
    with open(log_path, "w") as log:
        log.write(f"$ {shlex.join(cmd)}\n")
        log.flush()
        proc = subprocess.Popen(cmd, cwd=info["cwd"], env=suite_env(info), stdout=log, stderr=subprocess.STDOUT)
        try:
            code = proc.wait(timeout=info["timeout"])
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            code = None
    elapsed = time.monotonic() - start
    xml_text = xml_path.read_text(errors="replace") if xml_path.is_file() else None
    return code, xml_text, log_path.read_text(errors="replace"), elapsed


def run_scheduled(names: list[str], inventory: dict, jobs: int, run_one) -> dict:
    """run_one(name) for every suite on up to `jobs` threads, the way `ctest -j` schedules: a suite
    starts, in order, once none of its RESOURCE_LOCKs is held and its PROCESSORS (capped at `jobs`)
    fit in the free slots. Returns {name: run_one's result}."""
    pending = list(names)
    running: dict = {}
    held: set[str] = set()
    used = 0
    results = {}
    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        while pending or running:
            for n in list(pending):
                locks = set(inventory[n]["locks"])
                cost = min(inventory[n]["processors"], jobs)
                if locks & held or used + cost > jobs:
                    continue
                pending.remove(n)
                held |= locks
                used += cost
                running[pool.submit(run_one, n)] = (n, locks, cost)
            done, _ = wait(running, return_when=FIRST_COMPLETED)
            for fut in done:
                n, locks, cost = running.pop(fut)
                held -= locks
                used -= cost
                results[n] = fut.result()
    return results


def run_ctest(build: Path, names: list[str], config: str | None, out_dir: Path, jobs: int = 1) -> tuple[int, dict[str, dict], list[dict]]:
    junit = out_dir / "junit.xml"
    log_path = out_dir / "ctest.log"
    regex = "^(" + "|".join(re.escape(n) for n in names) + ")$"
    cmd = ["ctest", "--test-dir", str(build), "--no-tests=error", "--output-on-failure",
           "--output-junit", str(junit), "-R", regex] + (["-C", config] if config else []) + (["-j", str(jobs)] if jobs > 1 else [])
    with open(log_path, "w") as log:
        log.write(f"$ {shlex.join(cmd)}\n")
        log.flush()
        code = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT).returncode
    statuses: dict[str, dict] = {}
    problems = []
    if not junit.is_file():
        problems.append(problem("missing-report", None, f"ctest wrote no {junit.name} (exit {code}); see ctest.log"))
    else:
        try:
            for tc in ET.parse(junit).getroot().iter("testcase"):
                statuses[tc.get("name")] = {"status": tc.get("status"), "seconds": float(tc.get("time") or 0)}
        except ET.ParseError as e:
            problems.append(problem("truncated-report", None, f"{junit.name} does not parse: {e}"))
    for n in names:
        st = statuses.get(n)
        if st is None:
            if junit.is_file():
                problems.append(problem("missing-result", n, "ctest reported no result"))
        elif st["status"] == "fail":
            problems.append(problem("failed", n, "ctest reported failure; see ctest.log", failure=True))
        elif st["status"] != "run":
            problems.append(problem("unexpected-skip", n, f"ctest status {st['status']}"))
    if code != 0 and not any(p["severity"] == "failure" for p in problems):
        problems.append(problem("failed-process-green-xml", None, f"ctest exit code {code} but no failed test in junit.xml", failure=True))
    return code, statuses, problems


# --- timings and environment -------------------------------------------------------------------

def ninja_last_session(log_text: str) -> dict | None:
    """Steps of the last ninja run in a .ninja_log. Ninja appends each step as it finishes with
    times relative to its own start, so a new run begins where the end time drops."""
    rows = []
    for line in log_text.splitlines():
        parts = line.split("\t")
        if line.startswith("#") or len(parts) < 5:
            continue
        start, end = int(parts[0]), int(parts[1])
        if rows and end < rows[-1][1]:
            rows = []
        rows.append((start, end, parts[3], parts[4]))
    if not rows:
        return None
    steps = {}
    for start, end, output, cmd_hash in rows:
        # A step with several outputs logs one line per output.
        steps.setdefault((start, end, cmd_hash), output)
    durations = sorted(((e - s, o) for (s, e, _), o in steps.items()), reverse=True)
    return {
        "steps": len(steps),
        "wallMs": max(e for _, e, _ in steps) - min(s for s, _, _ in steps),
        "summedMs": sum(d for d, _ in durations),
        "slowest": [{"output": o, "ms": d} for d, o in durations[:15]],
    }


def run_text(cmd: list[str], cwd: Path | None = None) -> str | None:
    if not shutil.which(cmd[0]):
        return None
    out = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return out.stdout.strip() if out.returncode == 0 else None


def environment(build: Path, cache: dict, config: str | None, multi: bool, jobs: int = 1) -> dict:
    compiler = cache.get("CMAKE_CXX_COMPILER")
    version = run_text([compiler, "--version"]) if compiler else None
    return {
        "commit": run_text(["git", "rev-parse", "HEAD"], ROOT),
        "dirty": bool(run_text(["git", "status", "--porcelain"], ROOT)),
        "platform": platform_key(),
        "machine": platform.platform(),
        "python": platform.python_version(),
        "buildDir": str(build),
        "generator": cache.get("CMAKE_GENERATOR"),
        "multiConfig": multi,
        "config": config,
        "buildType": cache.get("CMAKE_BUILD_TYPE"),
        "compiler": compiler,
        "compilerVersion": version.splitlines()[0] if version else None,
        "cxxFlags": cache.get("CMAKE_CXX_FLAGS"),
        "qtDir": cache.get("Qt6_DIR"),
        "ccacheStats": run_text(["ccache", "--show-stats"]),
        "cpuCount": os.cpu_count(),
        "testWorkers": jobs,
        "env": {k: os.environ[k] for k in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM") if k in os.environ},
    }


# --- commands ----------------------------------------------------------------------------------

# The fixtures and exports need each of these separately: one matching encoder name must not stand in
# for another. A hardware HEVC encoder counts as "hevc-capable"; the fixtures still need libx265's CLI path.
CODEC_CAPABILITIES = [
    ("h264-encoder", "encoders", lambda n: n == "libx264"),
    ("hevc-encoder", "encoders", lambda n: n == "libx265" or n.startswith("hevc_")),
    ("aac-encoder", "encoders", lambda n: n in ("aac", "libfdk_aac")),
    ("h264-decoder", "decoders", lambda n: n == "h264"),
    ("hevc-decoder", "decoders", lambda n: n == "hevc"),
    ("aac-decoder", "decoders", lambda n: n == "aac"),
]


def parse_codec_names(text: str) -> set[str]:
    """Codec names from `ffmpeg -encoders` / `-decoders`: rows of ` <6 flag chars> <name> <description>`."""
    names = set()
    for line in text.splitlines():
        m = re.match(r"^\s([VASDX.][A-Z.]{5})\s+([^\s=]\S*)", line)
        if m:
            names.add(m.group(2))
    return names


def codec_capabilities(listings: dict[str, str]) -> dict[str, list[str]]:
    """{capability: sorted matching codec names} from {"encoders": text, "decoders": text}."""
    names = {kind: parse_codec_names(text) for kind, text in listings.items()}
    return {cap: sorted(n for n in names[kind] if match(n))
            for cap, kind, match in CODEC_CAPABILITIES}


def load_policy() -> dict:
    return json.loads(POLICY.read_text())


def resolve_config(build: Path, requested: str | None) -> tuple[dict, bool, str | None]:
    cache = read_cache(build)
    if not cache:
        raise SelectionError(f"{build} is not a configured build directory (no CMakeCache.txt)")
    multi, build_type = build_config(cache)
    if multi and not requested:
        raise SelectionError(f"{cache.get('CMAKE_GENERATOR')} is multi-config: pass --config "
                             f"({cache.get('CMAKE_CONFIGURATION_TYPES', '')})")
    return cache, multi, requested if multi else build_type


def cmd_doctor(args) -> int:
    issues = 0

    def report(ok: bool, what: str, detail: str = "", warn_only: bool = False) -> None:
        nonlocal issues
        mark = "ok  " if ok else ("warn" if warn_only else "FAIL")
        if not ok and not warn_only:
            issues += 1
        print(f"[{mark}] {what}{': ' + detail if detail else ''}")

    for tool in ("cmake", "ctest"):
        v = run_text([tool, "--version"])
        report(v is not None, tool, v.splitlines()[0] if v else "not on PATH")
    declared = {e["capability"]: e["reason"] for e in load_policy()["unsupported"].get(platform_key(), [])
                if e.get("capability") and e.get("reason")}
    for tool in ("ffmpeg", "ffprobe"):
        v = run_text([tool, "-version"])
        report(v is not None, tool, v.splitlines()[0] if v else "not on PATH")
    listings = {kind: run_text(["ffmpeg", "-hide_banner", f"-{kind}"]) for kind in ("encoders", "decoders")}
    if all(listings.values()):
        for cap, found in codec_capabilities(listings).items():
            if found:
                report(True, cap, ", ".join(found))
            elif cap in declared:
                report(True, cap, f"unsupported on {platform_key()} (declared): {declared[cap]}")
            else:
                report(False, cap, "missing from ffmpeg")
    else:
        for cap, _, _ in CODEC_CAPABILITIES:
            if cap in declared:
                report(True, cap, f"unsupported on {platform_key()} (declared): {declared[cap]}")
            else:
                report(False, cap, "cannot list codecs: ffmpeg missing or failed")
    build = Path(args.build_dir)
    cache = read_cache(build)
    report(bool(cache), "build directory configured", str(build))
    if not cache:
        return INCOMPLETE
    gen = cache.get("CMAKE_GENERATOR", "")
    report(True, "generator", f"{gen}, CMAKE_BUILD_TYPE={cache.get('CMAKE_BUILD_TYPE', '')}")
    if "Ninja" in gen:
        make = cache.get("CMAKE_MAKE_PROGRAM", "ninja")
        report(Path(make).is_file() or shutil.which(make) is not None, "ninja", make)
    compiler = cache.get("CMAKE_CXX_COMPILER", "")
    report(bool(compiler) and Path(compiler).is_file(), "C++ compiler", compiler or "not in CMakeCache.txt")
    try:
        _, _, config = resolve_config(build, args.config)
        inventory = load_inventory(build, config)
    except SelectionError as e:
        report(False, "test inventory", str(e))
        return INCOMPLETE
    profiles = load_policy()["profiles"]
    if args.profile not in profiles:
        report(False, "profile", f"unknown {args.profile}; valid: {', '.join(profiles)}")
        return INCOMPLETE
    required = profiles[args.profile]["requiredSuites"]
    missing = [n for n in required if n not in inventory]
    report(not missing, f"required suites of profile '{args.profile}' registered",
           f"missing {', '.join(missing)}" if missing else f"{len(required)} of {len(inventory)} registered")
    unbuilt = [n for n in required if n in inventory and not inventory[n]["command"]]
    report(not unbuilt, "required suites built", f"no executable for {', '.join(unbuilt)}" if unbuilt else "")
    unlabelled = [n for n in required if n in inventory and "qtest" not in inventory[n]["labels"]]
    report(not unlabelled, "required suites labelled qtest",
           f"{', '.join(unlabelled)} (reconfigure; they run through ctest without case results)" if unlabelled else "",
           warn_only=True)
    if sys.platform.startswith("linux"):
        display = os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")
        xvfb = shutil.which("xvfb-run")
        report(bool(display or xvfb), "display",
               f"DISPLAY/WAYLAND_DISPLAY={display}" if display else
               (f"none; GL suites need `xvfb-run -a` ({xvfb})" if xvfb else "no display and no xvfb-run"),
               warn_only=True)
    return INCOMPLETE if issues else OK


def replay(args, suite: str, case: str | None) -> str:
    cmd = ["python3", "scripts/dev/verify.py", "quick", "--build-dir", args.build_dir, "--suite", suite]
    if case:
        cmd += ["--case", case]
    if args.config:
        cmd += ["--config", args.config]
    if getattr(args, "order", "declared") != "declared":
        cmd += ["--order", args.order, "--seed", str(args.seed)]
    if getattr(args, "jobs", 1) > 1:
        cmd += ["-j", str(args.jobs)]
    return shlex.join(cmd)


def order_suites(names: list[str], order: str, seed: int) -> list[str]:
    """The suites in a reproducible order. Direct QtTest runs start in this order; suites that run
    through ctest are one `ctest -R` call, whose own ordering is not controlled here."""
    if order == "reverse":
        return names[::-1]
    if order == "shuffle":
        shuffled = list(names)
        random.Random(seed).shuffle(shuffled)
        return shuffled
    return list(names)


def run_quick(args) -> tuple[int, dict | None]:
    """One quick run: (exit code, summary.json's content), or (code, None) before anything ran."""
    policy = load_policy()
    build = Path(args.build_dir).resolve()
    plat = platform_key()
    try:
        if args.profile not in policy["profiles"]:
            raise SelectionError(f"unknown --profile {args.profile}; valid: {', '.join(policy['profiles'])}")
        cache, multi, config = resolve_config(build, args.config)
        inventory = load_inventory(build, config)
        targets = load_targets(build)
        required = policy["profiles"][args.profile]["requiredSuites"]
        if args.changed:
            if args.profile == "pr" or args.suite:
                raise SelectionError("--changed is a local shortcut: not for the pr profile (release evidence) or with --suite")
            files = changed_files(args.changed)
            if not files:
                raise SelectionError(f"no changes against {args.changed}")
            requested, reasons = select_changed(files, targets, required)
            for r in reasons:
                print(f"broadened to profile '{args.profile}': {r}")
            names = select_suites(inventory, requested, required)
        else:
            names = select_suites(inventory, args.suite or [], required)
        if args.case and len(names) != 1:
            raise SelectionError("--case needs exactly one --suite")
        if args.jobs < 1:
            raise SelectionError(f"--jobs must be at least 1, not {args.jobs}")
        if args.order == "shuffle" and args.seed is None:
            args.seed = random.SystemRandom().randrange(2**31)
        elif args.seed is None:
            args.seed = 0
        names = order_suites(names, args.order, args.seed)
        exe_targets, no_target = suite_targets(targets, names)
    except SelectionError as e:
        print(f"error: {e}", file=sys.stderr)
        return INCOMPLETE, None

    mandatory = {}
    for e in policy["mandatoryEntryPoints"]:
        mandatory.setdefault(e["suite"], []).append(e["case"])

    if args.list:
        print(f"build targets: {', '.join(exe_targets) or 'none'}"
              + (f"  (no target for: {', '.join(no_target)})" if no_target else ""))
        for n in names:
            info = inventory[n]
            runner = "qtest" if "qtest" in info["labels"] else "ctest"
            built = "built" if info["command"] else "NOT BUILT"
            extra = f"  entry points: {', '.join(mandatory[n])}" if n in mandatory else ""
            print(f"{n:24} {runner:6} {built}{extra}")
        return OK, None

    if not args.no_build and exe_targets:
        if build_targets(build, config, exe_targets) != 0:
            print("error: build failed", file=sys.stderr)
            return INCOMPLETE, None
        inventory = load_inventory(build, config)

    run_id = time.strftime("%Y%m%dT%H%M%S") + f"-{os.getpid()}"
    out_dir = build / "verification" / run_id
    out_dir.mkdir(parents=True)
    problems: list[dict] = []
    suites: list[dict] = []
    ctest_names = []
    qtest_names = []
    for n in names:
        info = inventory[n]
        if "qtest" not in info["labels"]:
            ctest_names.append(n)
            continue
        if not info["command"]:
            problems.append(problem("not-built", n, "ctest knows no executable for it; build the tests"))
            continue
        if info["unhandled"]:
            problems.append(problem("unsupported-property", n, f"direct run cannot reproduce {', '.join(info['unhandled'])}"))
            continue
        if args.case:
            # QtTest takes `function` or `function:datatag`; only the function can be checked here.
            functions = qtest_functions(info)
            function = args.case.partition(":")[0]
            if function not in functions:
                print(f"error: {n} has no test function {function}\nvalid functions: {', '.join(functions)}", file=sys.stderr)
                return INCOMPLETE, None
        qtest_names.append(n)

    def run_one(n: str):
        print(f"--- {n}", flush=True)
        return run_qtest(n, inventory[n], args.case, out_dir)

    runs = run_scheduled(qtest_names, inventory, args.jobs, run_one)
    for n in qtest_names:
        code, xml_text, txt, elapsed = runs[n]
        results, found = reconcile_qtest(n, code, xml_text, txt, policy["unsupported"].get(plat, []),
                                         mandatory.get(n, []), args.case)
        problems += found
        suites.append({"name": n, "runner": "qtest", "exitCode": code, "seconds": round(elapsed, 3),
                       "log": f"{n}.log", "report": f"{n}.qtest.xml" if xml_text is not None else None,
                       "results": results})
    if ctest_names:
        for n in ctest_names:
            if n in mandatory and not args.case:
                problems.append(problem("missing-entry-point", n, "suite is not labelled qtest, so its entry points cannot be checked"))
        print(f"--- ctest: {', '.join(ctest_names)}", flush=True)
        code, statuses, found = run_ctest(build, ctest_names, config, out_dir, args.jobs)
        problems += found
        for n in ctest_names:
            st = statuses.get(n, {})
            suites.append({"name": n, "runner": "ctest", "exitCode": code, "seconds": st.get("seconds"),
                           "status": st.get("status"), "log": "ctest.log", "results": []})

    for p in problems:
        p["replay"] = replay(args, p["suite"], p["case"]) if p["suite"] else replay(args, ctest_names[0], None)
    exit_code = exit_code_for(problems)
    env = environment(build, cache, config, multi, args.jobs)
    summary = {
        "schemaVersion": 1,
        "runId": run_id,
        "profile": args.profile,
        "platform": plat,
        "config": config,
        "selection": names,
        "case": args.case,
        "order": args.order,
        "seed": args.seed,
        "jobs": args.jobs,
        "commit": env.get("commit"),
        "dirty": env.get("dirty"),
        "status": {OK: "passed", FAILED: "failed", INCOMPLETE: "incomplete"}[exit_code],
        "exitCode": exit_code,
        "problems": problems,
        "suites": suites,
    }
    ninja_log = build / ".ninja_log"
    timings = {
        "suites": {s["name"]: s["seconds"] for s in suites},
        "cases": {f"{s['name']}::{r['function']}": r["functionMsecs"] for s in suites for r in s["results"]},
        "ninja": ninja_last_session(ninja_log.read_text(errors="replace")) if ninja_log.is_file() else None,
    }
    (out_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    (out_dir / "timings.json").write_text(json.dumps(timings, indent=2) + "\n")
    (out_dir / "environment.json").write_text(json.dumps(env, indent=2) + "\n")

    for p in problems:
        print(f"{p['severity'].upper():10} {p['kind']:26} {p['suite'] or ''}{'::' + p['case'] if p['case'] else ''}: {p['detail']}")
        print(f"{'':10} replay: {p['replay']}")
    print(f"{summary['status']}: {len(names)} suite(s); order {args.order} (seed {args.seed}); report in {out_dir}")
    return exit_code, summary


def cmd_quick(args) -> int:
    return run_quick(args)[0]


def run_profile(args, profile: str) -> int:
    if args.platform != "native":
        print(f"error: --platform {args.platform} is not implemented here; only the native lane runs "
              "from this script (other platforms are CI lanes)", file=sys.stderr)
        return INCOMPLETE
    for attr, default in (("profile", profile), ("suite", None), ("case", None), ("changed", None)):
        setattr(args, attr, default)
    return cmd_quick(args)


def cmd_pr(args) -> int:
    return run_profile(args, "pr")


def cmd_full(args) -> int:
    return run_profile(args, "full")


def run_signature(summary: dict) -> dict:
    """What must be identical between qualification runs: outcomes and case IDs, not timings."""
    return {
        "status": summary["status"],
        "cases": {f"{s['name']}::{r['id']}": r["outcome"] for s in summary["suites"] for r in s["results"]},
        "suites": {s["name"]: s.get("status") or s["exitCode"] for s in summary["suites"]},
        "problems": sorted(f"{p['kind']} {p['suite']}::{p['case']}" for p in summary["problems"]),
    }


def diff_signatures(base: dict, other: dict) -> list[str]:
    diffs = []
    if base["status"] != other["status"]:
        diffs.append(f"status {base['status']} -> {other['status']}")
    for key in ("cases", "suites"):
        for k in sorted(base[key].keys() | other[key].keys()):
            if base[key].get(k) != other[key].get(k):
                diffs.append(f"{key[:-1]} {k}: {base[key].get(k, 'absent')} -> {other[key].get(k, 'absent')}")
    for p in sorted(set(base["problems"]) ^ set(other["problems"])):
        diffs.append(f"problem {p}: {'only in first run' if p in base['problems'] else 'only in this run'}")
    return diffs


def cmd_qualify(args) -> int:
    if args.repeat < 1 or args.jobs < 2:
        print("error: --repeat must be at least 1 and -j at least 2 (the parallel leg)", file=sys.stderr)
        return INCOMPLETE
    orders = args.order or ["declared", "shuffle"]
    runs = [(r, j, o) for r in range(1, args.repeat + 1) for j in (1, args.jobs) for o in orders]
    base_sig = None
    worst = OK
    differences = []
    for i, (rep, jobs, order) in enumerate(runs):
        label = f"repeat {rep} jobs {jobs} order {order}"
        print(f"=== {label}", flush=True)
        run_args = types.SimpleNamespace(**vars(args))
        run_args.jobs, run_args.order, run_args.seed = jobs, order, args.seed
        run_args.case, run_args.changed, run_args.list = None, None, False
        run_args.no_build = args.no_build or i > 0
        code, summary = run_quick(run_args)
        if summary is None:
            return code
        worst = max(worst, code)
        sig = run_signature(summary)
        if base_sig is None:
            base_sig = sig
            continue
        for d in diff_signatures(base_sig, sig):
            differences.append(f"{label}: {d}")
    for d in differences:
        print(f"DIFFERENCE {d}")
    print(f"qualify: {len(runs)} run(s), {len(differences)} difference(s) from the first run")
    return FAILED if differences else worst


def required_platforms(policy: dict) -> list[str]:
    return policy.get("release", {}).get("requiredReports", [{"platform": "linux", "profile": "pr"}])


def release_problems(reports: list[dict], required: list[dict]) -> tuple[list[str], list[str]]:
    """(incomplete-evidence reasons, failure reasons) of the collected summary.json files."""
    incomplete, failures = [], []
    by_key = {(r.get("platform"), r.get("profile")): r for r in reports}
    for req in required:
        if (req["platform"], req["profile"]) not in by_key:
            incomplete.append(f"missing report: {req['platform']}/{req['profile']}")
    wanted = [by_key[(q["platform"], q["profile"])] for q in required if (q["platform"], q["profile"]) in by_key]
    for r in wanted:
        tag = f"{r['platform']}/{r['profile']}"
        if r.get("dirty"):
            incomplete.append(f"{tag}: report is from a dirty tree")
        if r.get("status") == "failed":
            failures.append(f"{tag}: status failed")
        elif r.get("status") != "passed":
            incomplete.append(f"{tag}: status {r.get('status')}")
    if len({r.get("commit") for r in wanted}) > 1:
        incomplete.append("commits differ: " + ", ".join(sorted(f"{r['platform']}/{r['profile']}={r.get('commit')}" for r in wanted)))
    return incomplete, failures


def cmd_release(args) -> int:
    reports = []
    for path in sorted(Path(args.reports).rglob("summary.json")):
        try:
            doc = json.loads(path.read_text())
        except json.JSONDecodeError as e:
            print(f"error: {path} does not parse: {e}", file=sys.stderr)
            return INCOMPLETE
        if isinstance(doc, dict) and "profile" in doc and "platform" in doc:
            reports.append(doc)
    incomplete, failures = release_problems(reports, required_platforms(load_policy()))
    for m in incomplete + failures:
        print(f"{'FAILURE' if m in failures else 'INCOMPLETE':10} {m}")
    if failures:
        return FAILED
    if incomplete:
        return INCOMPLETE
    print(f"release: {len(reports)} report(s) satisfy the required platforms")
    return OK


# --- QML runtime --------------------------------------------------------------------------------

HARNESS_DIR = ROOT / "tests" / "qml-harness"
DEV = Path(__file__).resolve().parent


def run_json(cmd: list[str]) -> tuple[int, dict | None, str]:
    print(f"$ {shlex.join(cmd)}", flush=True)
    out = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    try:
        return out.returncode, json.loads(out.stdout), out.stderr
    except json.JSONDecodeError:
        return out.returncode, None, out.stdout + out.stderr


def harness_problems(case: dict, code: int, data: dict | None, log: str) -> list[dict]:
    """A self-test case passes only when previews.py reported every file and the outcome matches."""
    name = case["name"]
    results = (data or {}).get("results", [])
    if data is None or len(results) != len(case["files"]):
        return [problem("harness-no-report", "qml:harness", f"previews.py exit {code}, no report: {log.strip()[-300:]}", name)]
    failed = any(r["status"] == "fail" for r in results)
    if case["expect"] == "fail" and not (failed and code == 1):
        return [problem("harness-not-failing", "qml:harness", "a deliberately invalid fixture passed the QML check", name, True)]
    if case["expect"] == "pass" and (failed or code != 0):
        errors = [e for r in results for e in r["errors"]]
        return [problem("harness-failing", "qml:harness", "; ".join(errors[:3]) or f"exit {code}", name, True)]
    return []


def cmd_qml(args) -> int:
    build = Path(args.build_dir).resolve()
    cache = read_cache(build)
    policy = load_policy().get("qml", {})
    plat = platform_key()
    if not cache:
        print(f"error: {build} is not a configured build directory (no CMakeCache.txt)", file=sys.stderr)
        return INCOMPLETE
    if cache.get("DRIFT_QML_PREVIEWS", "").upper() not in ("ON", "TRUE", "1"):
        print(f"error: {build} needs -DDRIFT_QML_PREVIEWS=ON for the fixtures", file=sys.stderr)
        return INCOMPLETE
    # The previews and the editor need the real graphics path (Xvfb with Mesa on Linux, native
    # windows elsewhere); offscreen draws GPU content blank and crashes in timeline painting.
    if plat == "linux" and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
        print("error: no display; run under xvfb-run -a -s '-screen 0 1280x1024x24'", file=sys.stderr)
        return INCOMPLETE

    run_id = time.strftime("%Y%m%dT%H%M%S") + f"-{os.getpid()}"
    out_dir = build / "verification" / run_id
    out_dir.mkdir(parents=True)
    common = ["--build-dir", str(build), "--no-offscreen"]
    py = sys.executable
    problems: list[dict] = []
    steps: dict = {}

    smoke = [py, str(DEV / "smoke_load.py"), *common]
    code, data, log = run_json([*smoke, "--json"])
    (out_dir / "smoke.json").write_text(json.dumps(data, indent=1) if data else log)
    steps["smoke"] = data
    if data is None:
        problems.append(problem("no-report", "qml:smoke", f"smoke_load.py exit {code}: {log.strip()[-300:]}"))
    elif data["status"] != "ok":
        problems.append(problem("smoke-failed", "qml:smoke", "; ".join((data["problems"] + data["issues"])[:3]),
                                "Shell", True))
    replays = {("qml:smoke", "Shell"): shlex.join([*smoke, "--keep"]), ("qml:smoke", None): shlex.join([*smoke, "--keep"])}

    steps["harness"] = {}
    for case in policy.get("harness", []):
        files = [str(HARNESS_DIR / f) for f in case["files"]]
        cmd = [py, str(DEV / "previews.py"), *common, "--load-only", "--out", str(out_dir / "harness" / case["name"]),
               *[a for f in files for a in ("--file", f)]]
        code, data, log = run_json([*cmd, "--json"])
        found = harness_problems(case, code, data, log)
        steps["harness"][case["name"]] = {"expect": case["expect"], "exit": code, "ok": not found}
        problems += found
        replays[("qml:harness", case["name"])] = shlex.join(cmd)

    previews = [py, str(DEV / "previews.py"), *common, "--load-only"]
    code, data, log = run_json([*previews, "--out", str(out_dir / "previews"), "--json"])
    if data is None:
        problems.append(problem("no-report", "qml:previews", f"previews.py exit {code}: {log.strip()[-300:]}"))
        replays[("qml:previews", None)] = shlex.join(previews)
    else:
        results = data["results"]
        steps["previews"] = {"total": len(results), "failed": sum(r["status"] == "fail" for r in results)}
        for r in results:
            if r["status"] == "fail":
                problems.append(problem("fixture-failed", "qml:previews", "; ".join(r["errors"][:3]), r["label"], True))
                replays[("qml:previews", r["label"])] = shlex.join([*previews, r["name"]])
        if code != 0 and not steps["previews"]["failed"]:
            problems.append(problem("no-report", "qml:previews", f"previews.py exit {code} with no failed fixture"))
            replays[("qml:previews", None)] = shlex.join(previews)

    # Reported, not enforced, until the types without a fixture are classified.
    code, data, log = run_json([py, str(DEV / "previews.py"), "--inventory", "--json"])
    steps["inventory"] = data["counts"] if data else None
    if code == 2 and data and data["errors"]:
        problems += [problem("inventory-policy", "qml:inventory", e) for e in data["errors"]]
        replays[("qml:inventory", None)] = shlex.join([py, str(DEV / "previews.py"), "--inventory"])

    for p in problems:
        p["replay"] = replays[(p["suite"], p["case"])]
    exit_code = exit_code_for(problems)
    summary = {
        "schemaVersion": 1,
        "runId": run_id,
        "profile": "qml",
        "platform": plat,
        "status": {OK: "passed", FAILED: "failed", INCOMPLETE: "incomplete"}[exit_code],
        "exitCode": exit_code,
        "problems": problems,
        "steps": steps,
    }
    (out_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    (out_dir / "environment.json").write_text(json.dumps(environment(build, cache, cache.get("CMAKE_BUILD_TYPE"), False), indent=2) + "\n")
    for p in problems:
        print(f"{p['severity'].upper():10} {p['kind']:26} {p['suite']}{'::' + p['case'] if p['case'] else ''}: {p['detail']}")
        print(f"{'':10} replay: {p['replay']}")
    if steps.get("inventory"):
        print("inventory: " + ", ".join(f"{n} {c}" for c, n in steps["inventory"].items()))
    print(f"{summary['status']}: report in {out_dir}")
    return exit_code


# --- sanitizers --------------------------------------------------------------------------------

SANITIZERS = ROOT / "tools" / "sanitizers"
PRESET_DIRS = {"asan-ubsan": "build-asan"}
# The first line of an ASan/LSan/UBSan finding.
SANITIZER_REPORT = re.compile(r"^.*(?:==\d+==ERROR: (?:AddressSanitizer|LeakSanitizer)|: runtime error: ).*$", re.M)
# Printed by the ASan runtime's own atexit handler (ASAN_OPTIONS atexit=1), next to LSan's exit-time
# leak check. Without it the process left by _exit, a signal or a kill, and no leak check ran.
ASAN_EXIT_MARK = "AddressSanitizer exit stats:"
SUPPRESSIONS_USED = re.compile(r"^Suppressions used:\n\s*count\s+bytes\s+template\n((?:[ \t]*\d+[ \t]+\d+[ \t]+\S.*\n?)*)", re.M)
NO_LEAK_CHECK = {"terminated", "no-leak-check"}


def sanitizer_env() -> dict:
    return {
        "ASAN_OPTIONS": "detect_leaks=1:halt_on_error=1:abort_on_error=1:atexit=1:"
                        "detect_stack_use_after_return=1:check_initialization_order=1",
        "LSAN_OPTIONS": f"suppressions={SANITIZERS / 'lsan.supp'}:print_suppressions=1",
        "UBSAN_OPTIONS": f"print_stacktrace=1:halt_on_error=1:suppressions={SANITIZERS / 'ubsan.supp'}",
    }


def sanitizer_problems(step: str, code: int | None, log: str) -> list[dict]:
    """Whether a run under the sanitizers produced a leak-check verdict. code None means it timed out."""
    report = SANITIZER_REPORT.search(log)
    if report:
        return [problem("sanitizer-report", step, report.group(0).strip(), failure=True)]
    if code is None:
        return [problem("terminated", step, "timed out and was killed with no sanitizer report; no leak check ran")]
    if code < 0:
        return [problem("terminated", step, f"died of signal {-code} with no sanitizer report; no leak check ran")]
    if ASAN_EXIT_MARK not in log:
        return [problem("no-leak-check", step, f"exit {code} without '{ASAN_EXIT_MARK}': the ASan exit "
                        "handlers never ran, so neither did the leak check (not an ASan build, or _exit)")]
    return []


def memory_exit_code(problems: list[dict]) -> int:
    # A step with no leak-check verdict leaves the run unproven even when it also failed.
    if any(p["kind"] in NO_LEAK_CHECK for p in problems):
        return INCOMPLETE
    return exit_code_for(problems)


def suppression_entries(path: Path) -> int:
    return sum(1 for line in path.read_text().splitlines() if line.strip() and not line.lstrip().startswith("#"))


def suppression_problems(policy: dict, root: Path = SANITIZERS) -> list[dict]:
    recorded = policy.get("sanitizers", {})
    out = []
    for tool in ("lsan", "ubsan", "tsan"):
        key, path = f"{tool}SuppressionCount", root / f"{tool}.supp"
        if key not in recorded:
            out.append(problem("suppression-policy", path.name, f"tests/verification.json has no sanitizers.{key}"))
            continue
        n = suppression_entries(path)
        if n > recorded[key]:
            out.append(problem("suppressions-grew", path.name, f"{n} entries, {recorded[key]} recorded in "
                               f"sanitizers.{key}: review the new entry and raise the count with it", failure=True))
        elif n < recorded[key]:
            out.append(problem("suppressions-shrank", path.name, f"{n} entries, {recorded[key]} recorded: "
                               f"lower sanitizers.{key} so a later addition cannot reuse the slot"))
    return out


def suppressions_used(log: str) -> dict[str, int]:
    """Leak counts per suppression template, summed over every LSan table in the log."""
    used: dict[str, int] = {}
    for table in SUPPRESSIONS_USED.finditer(log):
        for line in table.group(1).splitlines():
            count, _, template = line.split(None, 2)
            used[template.strip()] = used.get(template.strip(), 0) + int(count)
    return used


def print_problems(problems: list[dict]) -> None:
    for p in problems:
        print(f"{p['severity'].upper():10} {p['kind']:26} {p['suite']}{'::' + p['case'] if p['case'] else ''}: {p['detail']}")


def cmd_suppressions(args) -> int:
    problems = suppression_problems(load_policy())
    if args.log:
        used = suppressions_used(Path(args.log).read_text(errors="replace"))
        templates = [l.split(":", 1)[1].strip() for l in (SANITIZERS / "lsan.supp").read_text().splitlines()
                     if l.strip() and not l.lstrip().startswith("#")]
        for t in templates:
            print(f"{used.get(t, 0):8} {t}")
        for t in sorted(set(used) - set(templates)):
            print(f"{used[t]:8} {t} (not in lsan.supp)")
    print_problems(problems)
    return exit_code_for(problems)


def cmd_memory(args) -> int:
    build = Path(args.build_dir or ROOT / PRESET_DIRS[args.preset]).resolve()
    cache = read_cache(build)
    if not cache:
        print(f"error: {build} is not a configured build directory; run cmake --preset {args.preset}", file=sys.stderr)
        return INCOMPLETE
    if "address" not in cache.get("DRIFT_SANITIZE", "").split(";"):
        print(f"error: {build} is not an ASan build (DRIFT_SANITIZE={cache.get('DRIFT_SANITIZE', '')!r}); "
              f"configure it with cmake --preset {args.preset}", file=sys.stderr)
        return INCOMPLETE
    if platform_key() == "linux" and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
        print("error: no display; run under xvfb-run -a -s '-screen 0 1280x1024x24'", file=sys.stderr)
        return INCOMPLETE
    try:
        inventory = load_inventory(build, None)
    except SelectionError as e:
        print(f"error: {e}", file=sys.stderr)
        return INCOMPLETE
    if "Lifecycle" not in inventory:
        print(f"error: {build} has no Lifecycle test registered", file=sys.stderr)
        return INCOMPLETE

    policy = load_policy()
    run_id = time.strftime("%Y%m%dT%H%M%S") + f"-{os.getpid()}"
    out_dir = build / "verification" / run_id
    out_dir.mkdir(parents=True)
    os.environ.update(sanitizer_env())  # inherited by both steps
    problems = suppression_problems(policy)
    logs = []

    code, xml_text, txt, _ = run_qtest("Lifecycle", inventory["Lifecycle"], None, out_dir)
    _, found = reconcile_qtest("Lifecycle", code, xml_text, txt, policy["unsupported"].get(platform_key(), []), [], None)
    problems += found + sanitizer_problems("Lifecycle", code, txt)
    logs.append(txt)

    smoke = [sys.executable, str(DEV / "smoke_load.py"), "--build-dir", str(build), "--no-offscreen",
             "--timeout", str(args.timeout), "--keep"]
    code, data, log = run_json([*smoke, "--json"])
    if data is None:
        problems.append(problem("no-report", "smoke", f"smoke_load.py exit {code}: {log.strip()[-300:]}"))
    else:
        drift_log = Path(data["log"]).read_text(errors="replace") if data.get("log") else ""
        logs.append(drift_log)
        (out_dir / "smoke.log").write_text(drift_log)
        if data["status"] != "ok":
            problems.append(problem("smoke-failed", "smoke", "; ".join((data["problems"] + data["issues"])[:3]), failure=True))
        problems += sanitizer_problems("smoke", None if data["timedOut"] else data["exit"], drift_log)

    used = suppressions_used("".join(logs))
    exit_code = memory_exit_code(problems)
    summary = {"schemaVersion": 1, "runId": run_id, "profile": "memory", "preset": args.preset,
               "platform": platform_key(), "status": {OK: "passed", FAILED: "failed", INCOMPLETE: "incomplete"}[exit_code],
               "exitCode": exit_code, "problems": problems, "suppressionsUsed": used}
    (out_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    (out_dir / "environment.json").write_text(json.dumps(environment(build, cache, cache.get("CMAKE_BUILD_TYPE"), False), indent=2) + "\n")
    print_problems(problems)
    for template, n in sorted(used.items()):
        print(f"suppressed: {n:6} {template}")
    print(f"{summary['status']}: report in {out_dir}")
    return exit_code


# --- file formats ------------------------------------------------------------------------------

SETUP_HINT = ("python3 -m venv ~/.venvs/drift-verify && "
              "~/.venvs/drift-verify/bin/pip install -r scripts/dev/requirements-verify.txt")
FILE_CLASSES = {"docs", "generated", "third-party", "invalid-fixture", "build-inputs"}
MAGIC = {
    ".png": lambda b: b.startswith(b"\x89PNG\r\n\x1a\n"),
    ".webp": lambda b: b[:4] == b"RIFF" and b[8:12] == b"WEBP",
    ".wav": lambda b: b[:4] == b"RIFF" and b[8:12] == b"WAVE",
    ".mp4": lambda b: b[4:8] == b"ftyp",
    ".ico": lambda b: b.startswith(b"\x00\x00\x01\x00"),
    ".icns": lambda b: b.startswith(b"icns"),
    ".ttf": lambda b: b[:4] in (b"\x00\x01\x00\x00", b"true", b"OTTO"),
}
TS_ARG = re.compile(r"%L?([1-9])")
TS_NUMERUS = re.compile(r"%L?n")


def glob_regex(pattern: str) -> re.Pattern:
    out = ""
    i = 0
    while i < len(pattern):
        if pattern.startswith("**/", i):
            out += "(?:.*/)?"
            i += 3
        elif pattern[i] == "*":
            out += "[^/]*"
            i += 1
        else:
            out += re.escape(pattern[i])
            i += 1
    return re.compile(out + r"\Z")


def check_file_policy(policy: dict) -> list[str]:
    errors = []
    for rule in policy["rules"]:
        kinds = [k for k in ("validators", "class", "loader") if k in rule]
        if len(kinds) != 1:
            errors.append(f"rule {rule['pattern']}: needs exactly one of validators, class, loader")
        unknown = set(rule.get("validators", [])) - set(VALIDATORS)
        if unknown:
            errors.append(f"rule {rule['pattern']}: unknown validator {', '.join(sorted(unknown))}; "
                          f"valid: {', '.join(VALIDATORS)}")
        if "class" in rule and rule["class"] not in FILE_CLASSES:
            errors.append(f"rule {rule['pattern']}: unknown class {rule['class']}; "
                          f"valid: {', '.join(sorted(FILE_CLASSES))}")
        if "schema" in rule and "json" not in rule.get("validators", []):
            errors.append(f"rule {rule['pattern']}: schema needs the json validator")
    return errors


def assign_files(files: list[str], rules: list[dict]) -> tuple[dict[str, dict], list[str]]:
    compiled = [(glob_regex(r["pattern"]), r) for r in rules]
    assigned, unassigned = {}, []
    for f in files:
        rule = next((r for rx, r in compiled if rx.match(f)), None)
        if rule is None:
            unassigned.append(f)
        else:
            assigned[f] = rule
    return assigned, unassigned


def shipped_files(roots: list[str]) -> list[str]:
    # Tracked plus untracked-but-not-ignored, so a new file is caught before it is committed.
    out = subprocess.run(["git", "ls-files", "--cached", "--others", "--exclude-standard", "--", *roots],
                         cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return sorted({f for f in out.splitlines() if (ROOT / f).is_file()})


def load_json(data: bytes) -> object:
    def no_duplicates(pairs):
        keys = [k for k, _ in pairs]
        dup = sorted({k for k in keys if keys.count(k) > 1})
        if dup:
            raise ValueError(f"duplicate key {', '.join(map(repr, dup))}")
        return dict(pairs)

    def no_nonfinite(name):
        raise ValueError(f"nonfinite number {name}")

    return json.loads(data.decode("utf-8"), object_pairs_hook=no_duplicates, parse_constant=no_nonfinite)


def validate_json(path: Path, ctx: dict) -> list[dict]:
    try:
        load_json(path.read_bytes())
    except (UnicodeDecodeError, ValueError) as e:
        return [{"severity": "error", "detail": str(e)}]
    return []


def external_refs(node: object) -> list[str]:
    if isinstance(node, dict):
        own = [v for k, v in node.items() if k in ("$ref", "$dynamicRef") and not str(v).startswith("#")]
        return own + [r for v in node.values() for r in external_refs(v)]
    if isinstance(node, list):
        return [r for v in node for r in external_refs(v)]
    return []


def validate_json_schema(path: Path, ctx: dict) -> list[dict]:
    try:
        schema = load_json(path.read_bytes())
    except (UnicodeDecodeError, ValueError) as e:
        return [{"severity": "error", "detail": str(e)}]
    jsonschema = ctx["jsonschema"]
    if not isinstance(schema, dict) or schema.get("$schema") != "https://json-schema.org/draft/2020-12/schema":
        return [{"severity": "error", "detail": "not a Draft 2020-12 schema ($schema)"}]
    found = [{"severity": "error", "detail": f"non-local reference {r}"} for r in external_refs(schema)]
    try:
        jsonschema.Draft202012Validator.check_schema(schema)
    except jsonschema.SchemaError as e:
        found.append({"severity": "error", "detail": f"invalid schema at /{'/'.join(map(str, e.path))}: {e.message}"})
    return found


def schema_errors(doc: object, schema_path: Path, ctx: dict) -> list[dict]:
    jsonschema = ctx["jsonschema"]
    if schema_path not in ctx["schemas"]:
        ctx["schemas"][schema_path] = jsonschema.Draft202012Validator(load_json(schema_path.read_bytes()))
    return [{"severity": "error", "detail": f"/{'/'.join(map(str, e.absolute_path))}: {e.message}"}
            for e in sorted(ctx["schemas"][schema_path].iter_errors(doc), key=lambda e: list(map(str, e.absolute_path)))]


def validate_against_schema(path: Path, schema_path: Path, ctx: dict) -> list[dict]:
    return schema_errors(load_json(path.read_bytes()), schema_path, ctx)


def validate_xml(path: Path, ctx: dict) -> list[dict]:
    try:
        ET.parse(path)
    except ET.ParseError as e:
        return [{"severity": "error", "detail": f"not well-formed XML: {e}"}]
    return []


def validate_ts(path: Path, ctx: dict) -> list[dict]:
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as e:
        return [{"severity": "error", "detail": f"not well-formed XML: {e}"}]
    found = []
    for context in root.iter("context"):
        for msg in context.iter("message"):
            source = msg.findtext("source") or ""
            tr = msg.find("translation")
            if tr is None or tr.get("type") in ("vanished", "obsolete"):
                continue
            forms = [n.text or "" for n in tr.findall("numerusform")] if msg.get("numerus") == "yes" else [tr.text or ""]
            forms = [f for f in forms if f]
            where = f"{context.findtext('name')}: {source!r}"
            want = set(TS_ARG.findall(source))
            for form in forms:
                have = set(TS_ARG.findall(form))
                if want - have:
                    found.append({"severity": "error", "detail": f"{where}: translation {form!r} drops "
                                  + ", ".join(f"%{d}" for d in sorted(want - have))})
                if have - want:
                    found.append({"severity": "error", "detail": f"{where}: translation {form!r} adds "
                                  + ", ".join(f"%{d}" for d in sorted(have - want))})
            if msg.get("numerus") == "yes" and TS_NUMERUS.search(source):
                found += [{"severity": "warning", "kind": "plural-omits-%n",
                           "detail": f"{where}: plural form {form!r} omits %n"}
                          for form in forms if not TS_NUMERUS.search(form)]
    return found


def validate_magic(path: Path, ctx: dict) -> list[dict]:
    check = MAGIC.get(path.suffix.lower())
    if check is None:
        return [{"severity": "error", "detail": f"no magic-byte signature for {path.suffix or 'files without an extension'}"}]
    with path.open("rb") as fh:
        head = fh.read(16)
    return [] if check(head) else [{"severity": "error", "detail": f"content is not {path.suffix} (header {head[:12]!r})"}]


VALIDATORS = {
    "json": validate_json,
    "json-schema": validate_json_schema,
    "xml": validate_xml,
    "ts": validate_ts,
    "magic": validate_magic,
}


def check_files(assigned: dict[str, dict], ctx: dict) -> dict[str, list[dict]]:
    results = {}
    for f, rule in assigned.items():
        path = ROOT / f
        found = []
        for vid in rule.get("validators", []):
            found += VALIDATORS[vid](path, ctx)
        if "schema" in rule and not found:
            found += validate_against_schema(path, ROOT / rule["schema"], ctx)
        if found:
            results[f] = found
    return results


def cmd_schemas(args) -> int:
    try:
        import jsonschema
    except ImportError:
        print(f"jsonschema is not installed for {sys.executable}. Set up the verification venv:\n  {SETUP_HINT}\n"
              f"then run: ~/.venvs/drift-verify/bin/python scripts/dev/verify.py schemas", file=sys.stderr)
        return INCOMPLETE
    policy = load_policy()["files"]
    errors = check_file_policy(policy)
    for e in errors:
        print(f"INCOMPLETE policy: {e}")
    if errors:
        return INCOMPLETE
    assigned, unassigned = assign_files(shipped_files(policy["roots"]), policy["rules"])
    results = check_files(assigned, {"jsonschema": jsonschema, "schemas": {}})

    errors = [(f, p) for f, ps in results.items() for p in ps if p["severity"] == "error"]
    warnings: dict[str, list[tuple[str, dict]]] = {}
    for f, ps in results.items():
        for p in ps:
            if p["severity"] == "warning":
                warnings.setdefault(p["kind"], []).append((f, p))
    for f, p in errors:
        print(f"FAILED     {f}: {p['detail']}")
    for f in unassigned:
        print(f"INCOMPLETE {f}: no validator or class in tests/verification.json files.rules")
    for kind, items in warnings.items():
        per_file = {}
        for f, _ in items:
            per_file[f] = per_file.get(f, 0) + 1
        print(f"WARNING    {kind}: {len(items)} ({', '.join(f'{f} {n}' for f, n in sorted(per_file.items()))})")
        if args.verbose:
            for f, p in items:
                print(f"{'':11}{f}: {p['detail']}")
    validated = sum(1 for r in assigned.values() if "validators" in r)
    print(f"{len(assigned) + len(unassigned)} shipped file(s): {validated} validated, "
          f"{len(assigned) - validated} assigned to a loader or class, {len(unassigned)} unassigned; "
          f"{len(errors)} error(s), {sum(map(len, warnings.values()))} warning(s)")
    if errors:
        return FAILED
    return INCOMPLETE if unassigned else OK


# --- generated contracts -----------------------------------------------------------------------

# Schemas the exported sample project must use, so a writer that stops producing a kind (or an
# export that writes nothing) cannot pass by validating less.
CONTRACT_SCHEMAS = {"project", "asset", "bin", "markers", "track", "sequence", "sidecar.effects", "sidecar.keyframes"}
SCHEMA_DIR = Path(".drift/schema")


def project_folder_problems(folder: Path, ctx: dict) -> tuple[dict[str, list[dict]], set[str]]:
    """Every generated schema against the Draft 2020-12 metaschema, every other file against its own
    `$schema`. Returns the problems per relative path and the schema kinds the files used."""
    results: dict[str, list[dict]] = {}
    used: set[str] = set()
    schema_root = (folder / SCHEMA_DIR).resolve()
    paths = sorted(folder.rglob("*.json"))
    schemas = [p for p in paths if p.parent.resolve() == schema_root]
    for path in schemas:
        if found := validate_json_schema(path, ctx):
            results[path.relative_to(folder).as_posix()] = found
    for path in paths:
        if path in schemas:
            continue
        rel = path.relative_to(folder).as_posix()
        try:
            doc = load_json(path.read_bytes())
        except (UnicodeDecodeError, ValueError) as e:
            found = [{"severity": "error", "detail": str(e)}]
        else:
            ref = doc.get("$schema") if isinstance(doc, dict) else None
            target = (path.parent / ref).resolve() if isinstance(ref, str) else None
            if target is None:
                found = [{"severity": "error", "detail": "no $schema"}]
            elif target.parent != schema_root or not target.is_file():
                found = [{"severity": "error", "detail": f"$schema {ref} is not a schema in {SCHEMA_DIR}"}]
            elif target.relative_to(folder.resolve()).as_posix() in results:
                found = [{"severity": "error", "detail": f"$schema {ref} is invalid"}]
            else:
                used.add(target.name.removesuffix(".schema.json"))
                found = schema_errors(doc, target, ctx)
        if found:
            results[rel] = found
    return results, used


def mcp_tool_problems(tools: object, ctx: dict) -> dict[str, list[dict]]:
    """Every MCP tool descriptor's inputSchema against the Draft 2020-12 metaschema (MCP's default
    dialect), with local references only and unique tool names."""
    jsonschema = ctx["jsonschema"]
    if not isinstance(tools, list) or not tools:
        return {"mcp-tools.json": [{"severity": "error", "detail": "expected a non-empty list of tools"}]}
    results: dict[str, list[dict]] = {}
    seen: set[str] = set()
    for i, tool in enumerate(tools):
        name = tool.get("name") if isinstance(tool, dict) else None
        key = f"mcp:{name}" if isinstance(name, str) and name else f"mcp:#{i}"
        schema = tool.get("inputSchema") if isinstance(tool, dict) else None
        found = []
        if key in seen:
            found.append({"severity": "error", "detail": "duplicate tool name"})
        seen.add(key)
        if not isinstance(schema, dict) or schema.get("type") != "object":
            found.append({"severity": "error", "detail": "inputSchema is not an object schema"})
        else:
            found += [{"severity": "error", "detail": f"non-local reference {r}"} for r in external_refs(schema)]
            try:
                jsonschema.Draft202012Validator.check_schema(schema)
            except jsonschema.SchemaError as e:
                found.append({"severity": "error",
                              "detail": f"invalid inputSchema at /{'/'.join(map(str, e.path))}: {e.message}"})
        if found:
            results[key] = found
    return results


def contract_controls(folder: Path, tools: list, ctx: dict) -> list[str]:
    """Deliberately invalid variants of the exported files. Each must be rejected, or a validator that
    accepts everything would pass the real ones too. Returns the controls that were accepted."""
    accepted = []
    project = load_json((folder / "project.json").read_bytes())
    project["contractProbe"] = True  # project.json is a closed kind
    if not schema_errors(project, (folder / SCHEMA_DIR / "project.schema.json").resolve(), ctx):
        accepted.append("project.json with an unknown key")
    schema = load_json((folder / SCHEMA_DIR / "track.schema.json").read_bytes())
    schema["type"] = "objekt"
    with tempfile.TemporaryDirectory() as tmp:
        bad = Path(tmp) / "track.schema.json"
        bad.write_text(json.dumps(schema))
        if not validate_json_schema(bad, ctx):
            accepted.append("track.schema.json with type 'objekt'")
    tool = dict(tools[0], inputSchema=dict(tools[0]["inputSchema"], type=5))
    if not mcp_tool_problems([tool], ctx):
        accepted.append(f"{tool['name']} inputSchema with type 5")
    return accepted


def cmd_contracts(args) -> int:
    try:
        import jsonschema
    except ImportError:
        print(f"jsonschema is not installed for {sys.executable}. Set up the verification venv:\n  {SETUP_HINT}",
              file=sys.stderr)
        return INCOMPLETE
    build = Path(args.build_dir).resolve()
    out = Path(args.export_dir).resolve() if args.export_dir else build / "contracts"
    if not args.no_export:
        exe = build / "tests" / ("contractsexport.exe" if os.name == "nt" else "contractsexport")
        if not exe.is_file():
            print(f"INCOMPLETE {exe} is not built: cmake --build {args.build_dir} --target contractsexport")
            return INCOMPLETE
        proc = subprocess.run([str(exe), str(out)], capture_output=True, text=True)
        if proc.returncode != 0:
            print(f"FAILED     contractsexport exited {proc.returncode}:\n{proc.stderr}")
            return FAILED
    folder = out / "sample.driftproj"
    tools_path = out / "mcp-tools.json"
    if not (folder / "project.json").is_file() or not tools_path.is_file():
        print(f"INCOMPLETE {out} holds no export (sample.driftproj/project.json, mcp-tools.json)")
        return INCOMPLETE

    ctx = {"jsonschema": jsonschema, "schemas": {}}
    results, used = project_folder_problems(folder, ctx)
    try:
        tools = load_json(tools_path.read_bytes())
    except (UnicodeDecodeError, ValueError) as e:
        tools = None
        results["mcp-tools.json"] = [{"severity": "error", "detail": str(e)}]
    else:
        results.update(mcp_tool_problems(tools, ctx))
    errors = [(f, p) for f, ps in results.items() for p in ps]
    for f, p in errors:
        print(f"FAILED     {f}: {p['detail']}")
    if errors:
        return FAILED

    incomplete = [f"the sample project uses no {k}.schema.json" for k in sorted(CONTRACT_SCHEMAS - used)]
    incomplete += [f"a validator accepted {c}" for c in contract_controls(folder, tools, ctx)]
    for line in incomplete:
        print(f"INCOMPLETE {line}")
    files = sum(1 for _ in folder.rglob("*.json"))
    print(f"{files} project file(s) and {len(tools)} MCP tool schema(s) valid; {len(incomplete)} incomplete")
    return INCOMPLETE if incomplete else OK


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)
    for name, helptext in (("doctor", "check tools, build directory and registrations"),
                           ("quick", "run the profile's suites and write a report")):
        p = sub.add_parser(name, help=helptext)
        p.add_argument("--build-dir", default="build-dev", help="configured CMake build directory (default: build-dev)")
        p.add_argument("--profile", default="quick", help="profile in tests/verification.json (default: quick)")
        p.add_argument("--config", help="configuration to test on a multi-config generator")
    quick = sub.choices["quick"]
    quick.add_argument("--suite", action="append", help="CTest suite name instead of the profile's (repeatable)")
    quick.add_argument("--case", help="run only this test function (or function:datatag row) of the one --suite")
    quick.add_argument("--changed", metavar="REF", help="select the suites whose test source changed since REF, "
                       "or the whole profile for any other change (not for the pr profile)")
    quick.add_argument("--list", action="store_true", help="list the build targets and selected suites, then exit")

    def run_options(p):
        p.add_argument("-j", "--jobs", type=int, default=1, metavar="N",
                       help="run up to N suites at once, honouring their CTest RESOURCE_LOCK and PROCESSORS (default: 1)")
        p.add_argument("--no-build", action="store_true", help="run what is already built")

    run_options(quick)
    quick.add_argument("--order", choices=["declared", "reverse", "shuffle"], default="declared",
                       help="order of the selected suites (default: declared); recorded in summary.json")
    quick.add_argument("--seed", type=int, help="seed of --order shuffle (default: random, recorded in summary.json)")
    for name, helptext in (("pr", "the pr profile's suites (release evidence) on one platform"),
                           ("full", "every registered suite on one platform")):
        p = sub.add_parser(name, help=helptext)
        p.add_argument("--platform", default="native", help="only 'native' runs here; other lanes are CI jobs")
        p.add_argument("--build-dir", default="build-dev", help="configured CMake build directory (default: build-dev)")
        p.add_argument("--config", help="configuration to test on a multi-config generator")
        p.add_argument("--list", action="store_true", help="list the build targets and selected suites, then exit")
        p.add_argument("--order", choices=["declared", "reverse", "shuffle"], default="declared")
        p.add_argument("--seed", type=int)
        run_options(p)
    qual = sub.add_parser("qualify", help="repeat suites serial and parallel in several orders and fail on any difference")
    qual.add_argument("--build-dir", default="build-dev", help="configured CMake build directory (default: build-dev)")
    qual.add_argument("--profile", default="quick", help="profile in tests/verification.json (default: quick)")
    qual.add_argument("--config", help="configuration to test on a multi-config generator")
    qual.add_argument("--suite", action="append", help="suite instead of the profile's (repeatable)")
    qual.add_argument("--repeat", type=int, default=3, metavar="N", help="repetitions of the whole matrix (default: 3)")
    qual.add_argument("-j", "--jobs", type=int, default=2, metavar="N", help="workers of the parallel leg (default: 2)")
    qual.add_argument("--order", action="append", choices=["declared", "reverse", "shuffle"],
                      help="orders to cover (repeatable; default: declared and shuffle)")
    qual.add_argument("--seed", type=int, default=1, help="seed of the shuffle order (default: 1)")
    qual.add_argument("--no-build", action="store_true", help="run what is already built")
    release = sub.add_parser("release", help="check the collected summary.json files of every required platform")
    release.add_argument("--reports", required=True, help="directory holding the collected reports (searched recursively)")
    schemas = sub.add_parser("schemas", help="validate the shipped data files before any build")
    schemas.add_argument("--verbose", action="store_true", help="list every warning, not only the counts")
    contracts = sub.add_parser("contracts", help="validate the generated project and MCP schemas and a written project")
    contracts.add_argument("--build-dir", default="build-dev", help="build directory with contractsexport (default: build-dev)")
    contracts.add_argument("--export-dir", help="where the export goes (default: <build-dir>/contracts)")
    contracts.add_argument("--no-export", action="store_true", help="validate what --export-dir already holds")
    qml = sub.add_parser("qml", help="smoke-load the editor and load every preview fixture under the QML check")
    qml.add_argument("--build-dir", default="build-dev", help="build directory with DRIFT_QML_PREVIEWS=ON (default: build-dev)")
    memory = sub.add_parser("memory", help="run the Lifecycle suite and the smoke load under ASan/LSan/UBSan")
    memory.add_argument("--preset", required=True, choices=sorted(PRESET_DIRS), help="the sanitizer preset the build uses")
    memory.add_argument("--build-dir", help="build directory configured with the preset (default: the preset's binaryDir)")
    memory.add_argument("--timeout", type=int, default=600, help="seconds for the instrumented smoke load (default: 600)")
    supp = sub.add_parser("suppressions", help="check the sanitizer suppression counts; --log totals LSan's use of them")
    supp.add_argument("--log", help="test log with LSan 'Suppressions used' tables (ctest's LastTest.log)")
    args = ap.parse_args(argv)
    return {"doctor": cmd_doctor, "quick": cmd_quick, "pr": cmd_pr, "full": cmd_full,
            "qualify": cmd_qualify, "release": cmd_release, "schemas": cmd_schemas, "contracts": cmd_contracts,
            "qml": cmd_qml,
            "memory": cmd_memory, "suppressions": cmd_suppressions}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
