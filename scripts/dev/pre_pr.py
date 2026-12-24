#!/usr/bin/env python3
"""Mechanical pre-PR checks for the commits on this branch (BASE...HEAD).

Checks commit style, generated files, preview fixtures, colour literals, JS state in QML, scene
template thumbnails, effect files and files that must not change. Prints a PASS/WARN/FAIL checklist; exits 1 on any FAIL.
It does not run the tests: use ctest for that (see AGENTS.md, "Build and test").
"""

from __future__ import annotations

import argparse
import contextlib
import io
import importlib.util
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
TYPES = "feat|fix|perf|refactor|docs|test|chore|ci"
SUBJECT = re.compile(rf"^(?:{TYPES})(?:\([^)\s]+\))?!?: (?P<summary>\S.*)$")
ISSUE_REF = re.compile(r"\s*(?:,?\s*closes #\d+)+$|\s*\(#\d+\)$")
COLOUR = re.compile(r"""["']#[0-9a-fA-F]{3,8}["']|\bQt\.(?:rgba?|hsla|hsva)\(\s*[\d.]|["']rgba?\(""")
JS_STATE = re.compile(r"\bproperty\s+var\s+\w+\s*:\s*\(?\s*[\[{]")
EFFECT_DIRS = ("effects/", "transitions/", "effect-templates/", "audio-effects/")


def git(*args: str, check: bool = True) -> str:
    out = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    if check and out.returncode != 0:
        sys.exit(f"error: git {' '.join(args)}: {out.stderr.strip()}")
    return out.stdout


def default_base() -> str:
    has_origin = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--verify", "-q", "origin/main"],
                                capture_output=True).returncode == 0
    return "origin/main" if has_origin else "main"


def check_commits(base: str) -> tuple[str, list[str]]:
    raw = git("log", "--format=%h%x00%B%x01", f"{base}..HEAD")
    problems = []
    commits = [c.strip("\n") for c in raw.split("\x01") if c.strip()]
    for entry in commits:
        sha, message = entry.split("\x00", 1)
        lines = message.strip("\n").splitlines()
        subject = lines[0] if lines else ""
        m = SUBJECT.match(subject)
        if not m:
            problems.append(f"{sha} not '<type>(scope): summary' with type {TYPES.replace('|', '/')}: {subject}")
            continue
        summary = ISSUE_REF.sub("", m.group("summary"))
        words = len(summary.split())
        if words > 10:
            problems.append(f"{sha} {words} words after the prefix (max 10): {subject}")
        if summary.endswith("."):
            problems.append(f"{sha} trailing period: {subject}")
        if summary[:1].isupper() and not summary.split()[0].isupper():
            problems.append(f"{sha} summary should start lowercase: {subject}")
        if any(line.strip() for line in lines[1:]):
            problems.append(f"{sha} has a body or trailers (one line only): {subject}")
        files = git("show", "--format=", "--name-only", sha).split()
        if any(f.startswith("i18n/") for f in files) and any(not f.startswith("i18n/") for f in files):
            problems.append(f"{sha} mixes i18n/*.ts with other files (translations get their own commit)")
    if not commits:
        return "WARN", [f"no commits in {base}..HEAD"]
    return ("FAIL" if problems else "PASS"), problems


def check_search_index() -> tuple[str, list[str]]:
    out = subprocess.run([sys.executable, str(ROOT / "scripts" / "gen-search-index.py"), "--check"],
                         capture_output=True, text=True)
    return ("PASS", []) if out.returncode == 0 else ("FAIL", [out.stderr.strip() or out.stdout.strip()])


def check_theme_tokens() -> tuple[str, list[str]]:
    spec = importlib.util.spec_from_file_location("gen_theme_tokens", ROOT / "scripts" / "gen-theme-tokens.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    docs, cpp_dir = module.OUT_PATH, module.CPP_DIR
    stale = []
    with tempfile.TemporaryDirectory() as tmp:
        module.OUT_PATH = Path(tmp) / docs.name
        module.CPP_DIR = Path(tmp) / "cpp"
        module.CPP_DIR.mkdir()
        with contextlib.redirect_stdout(io.StringIO()):
            module.main()
        fresh = [(module.OUT_PATH, docs)] + [(f, cpp_dir / f.name) for f in sorted(module.CPP_DIR.iterdir())]
        for generated, current in fresh:
            if not current.exists() or current.read_text(encoding="utf-8") != generated.read_text(encoding="utf-8"):
                stale.append(f"{current.relative_to(ROOT)} is stale (run python3 scripts/gen-theme-tokens.py)")
    return ("FAIL", stale) if stale else ("PASS", [])


def added_lines(base: str, pathspec: str) -> list[tuple[str, str]]:
    out, path = [], ""
    for line in git("diff", "--unified=0", f"{base}...HEAD", "--", pathspec).splitlines():
        if line.startswith("+++ b/"):
            path = line[6:]
        elif line.startswith("+") and not line.startswith("+++"):
            out.append((path, line[1:]))
    return out


def check_lint(base: str, build_dir: str) -> tuple[str, list[str]]:
    out = subprocess.run([sys.executable, str(ROOT / "scripts" / "dev" / "lint.py"), "--base", base,
                          "--build-dir", build_dir], capture_output=True, text=True)
    if out.returncode == 0:
        return "PASS", []
    if out.returncode == 1:
        findings = [line for line in out.stdout.splitlines() if re.match(r"\S+:\d+: ", line) and "(warning)" not in line]
        return "FAIL", findings[:30] + (["... see scripts/dev/lint.py"] if len(findings) > 30 else [])
    return "WARN", ["lint did not run: " + (out.stderr.strip().splitlines() or ["unknown error"])[-1]]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", help="base ref (default origin/main, else main)")
    ap.add_argument("--build-dir", default="build", help="build directory for lint.py (default build)")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    base = args.base or default_base()

    changed = git("diff", "--name-status", f"{base}...HEAD").splitlines()
    added = [line.split("\t")[-1] for line in changed if line.startswith("A")]
    touched = [line.split("\t")[-1] for line in changed]
    checks: list[tuple[str, str, list[str]]] = []

    checks.append(("commit subjects", *check_commits(base)))
    checks.append(("search index fresh", *check_search_index()))
    checks.append(("theming-tokens.md fresh", *check_theme_tokens()))

    forbidden = [f for f in touched if f == "CHANGELOG.md" or f.endswith(".qm")]
    checks.append(("no CHANGELOG.md or .qm changes", "FAIL" if forbidden else "PASS", forbidden))

    fixtures = {p.stem.removesuffix("_Preview") for p in (ROOT / "src" / "qml").rglob("*_Preview.qml")}
    no_fixture = [f for f in added if f.startswith("src/qml/") and f.endswith(".qml")
                  and not f.endswith("_Preview.qml") and Path(f).stem not in fixtures]
    checks.append(("new components have a _Preview.qml", "WARN" if no_fixture else "PASS",
                   [f"{f}: no {Path(f).stem}_Preview.qml (add one, or say why in the PR)" for f in no_fixture]))

    qml_added = added_lines(base, "*.qml")
    colours = [f"{p}: {t.strip()}" for p, t in qml_added if COLOUR.search(t)]
    checks.append(("no colour literals in QML", "FAIL" if colours else "PASS", colours))

    js_state = [f"{p}: {t.strip()}" for p, t in qml_added if JS_STATE.search(t)]
    checks.append(("no arrays/objects held in QML property var", "WARN" if js_state else "PASS", js_state))

    stale = [f for f in touched if f.startswith("scene-templates/") and f.endswith("/scene.json")
             and f.replace("scene.json", "thumbnail.webp") not in touched]
    checks.append(("scene template thumbnails", "WARN" if stale else "PASS",
                   [f"{f}: thumbnail.webp did not change (run build/tools/scenethumbs --templates scene-templates)" for f in stale]))

    effects = sorted({f for f in added if f.startswith(EFFECT_DIRS)})
    checks.append(("effect files", "WARN" if effects else "PASS",
                   (["PR must say: engine change (which, why) or belongs in Drift-Addons"] + effects) if effects else []))

    checks.append(("lint (clang-tidy, clazy, qmllint)", *check_lint(base, args.build_dir)))

    dirty = git("status", "--porcelain").splitlines()
    checks.append(("working tree clean", "WARN" if dirty else "PASS",
                   ["uncommitted changes are not checked"] + dirty[:10] if dirty else []))

    if args.json:
        print(json.dumps({"base": base, "checks": [{"check": c, "status": s, "details": d} for c, s, d in checks]},
                         indent=1))
    else:
        print(f"base: {base}")
        for name, status, details in checks:
            print(f"{status:4} {name}")
            for d in details:
                print(f"     {d}")
    return 1 if any(s == "FAIL" for _, s, _ in checks) else 0


if __name__ == "__main__":
    sys.exit(main())
