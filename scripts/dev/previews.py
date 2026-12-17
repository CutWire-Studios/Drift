#!/usr/bin/env python3
"""Run drift's QML component previews (--preview / --preview-shot) in batch and report QML errors.

Shots, logs and an index.html contact sheet go to --out. See docs/qml-previews.md.

Each drift process runs its previews under the QML check (src/app/QmlRunCheck.cpp): a preview fails
on any QML diagnostic its fixture does not declare in expectedDiagnostics, or when it does not reach
a presented frame after it is ready. A batch whose process times out, dies on a signal, exits
nonzero or writes no completion record fails, whatever images it wrote. --load-only checks the
same way without saving images, except <Name>.failure.png for a failing preview.

--inventory classifies every QML type: a direct fixture (<Name>_Preview.qml), a parent scenario or
a reviewed nonvisual reason (both in the "qml" section of tests/verification.json), or unclassified.
"""

from __future__ import annotations

import argparse
import fnmatch
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import qmlrun

ROOT = qmlrun.ROOT
QML_ROOT = ROOT / "src" / "qml"
POLICY = ROOT / "tests" / "verification.json"
HOST_FILES = {"PreviewHost", "PreviewMockData"}
# Load-only previews per drift process. Fixtures that change the shared project run alone.
LOAD_ONLY_BATCH = 20
# Seconds a process gets past its in-app watchdog before it is killed.
KILL_MARGIN = 30


def previews_enabled(build_dir: Path) -> bool:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return True
    m = re.search(r"^DRIFT_QML_PREVIEWS:BOOL=(\w+)", cache.read_text(errors="replace"), re.M)
    return not m or m.group(1).upper() in ("ON", "TRUE", "1")


def discover() -> tuple[dict[str, Path], list[str]]:
    fixtures, types = {}, set()
    for p in QML_ROOT.rglob("*.qml"):
        stem = p.stem
        if stem.endswith("_Preview"):
            fixtures[stem[: -len("_Preview")]] = p
        elif stem not in HOST_FILES:
            types.add(stem)
    return dict(sorted(fixtures.items())), sorted(types)


def isolated(fixture: Path | None) -> bool:
    # Mock-data and Demo* fixtures put clips on the one project of the process; DemoPhone drives the phone shell.
    if fixture is None:
        return False
    text = fixture.read_text()
    return fixture.stem == "DemoPhone_Preview" or "PreviewMockData" in text or "importUrlsAsync" in text


def batches(items: list[str], fixtures: dict[str, Path], size: int) -> list[list[str]]:
    alone = [[n] for n in items if isolated(fixtures.get(n))]
    rest = [n for n in items if not isolated(fixtures.get(n))]
    return [rest[i:i + size] for i in range(0, len(rest), size)] + alone


def inventory(fixtures: list[str], types: list[str], policy: dict) -> tuple[dict[str, dict], list[str], list[str]]:
    """component -> classification, policy errors, fixtures that wrap no component (demos)."""
    qml = policy.get("qml", {})
    parents, nonvisual = qml.get("parentScenarios", {}), qml.get("nonvisual", {})
    errors = [f"parentScenarios.{k}: no QML type {k}" for k in parents if k not in types]
    errors += [f"parentScenarios.{k}: {v} has no _Preview.qml fixture" for k, v in parents.items() if v not in fixtures]
    errors += [f"nonvisual.{k}: no QML type {k}" for k in nonvisual if k not in types]
    errors += [f"nonvisual.{k}: empty reason" for k, v in nonvisual.items() if not str(v).strip()]
    rows = {}
    for t in types:
        if t in fixtures:
            rows[t] = {"class": "fixture", "detail": f"{t}_Preview.qml"}
        elif t in parents:
            rows[t] = {"class": "parent-scenario", "detail": parents[t]}
        elif t in nonvisual:
            rows[t] = {"class": "nonvisual", "detail": nonvisual[t]}
        else:
            rows[t] = {"class": "unclassified", "detail": ""}
    return rows, errors, sorted(set(fixtures) - set(types))


def git_lines(*args: str) -> list[str]:
    out = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit(f"error: git {' '.join(args)}: {out.stderr.strip()}")
    return [line for line in out.stdout.splitlines() if line]


def default_base() -> str:
    ok = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--verify", "-q", "origin/main"],
                        capture_output=True).returncode == 0
    return "origin/main" if ok else "main"


def changed_names(base: str, types: set[str]) -> list[str]:
    files = set(git_lines("diff", "--name-only", f"{base}...HEAD"))
    files |= set(git_lines("diff", "--name-only", "HEAD"))
    files |= set(git_lines("ls-files", "--others", "--exclude-standard"))
    names = set()
    for f in files:
        p = Path(f)
        if p.suffix != ".qml" or not f.startswith("src/qml/") or not (ROOT / p).exists():
            continue
        stem = p.stem.removesuffix("_Preview")
        if stem in types:
            names.add(stem)
    return sorted(names)


def phone_tool_ids() -> list[str]:
    text = (QML_ROOT / "AndroidEditor.qml").read_text()
    block = text[text.index("readonly property var toolSpecs"):]
    block = block[: block.index("\n    })")]
    return [m.group(1) for m in re.finditer(r'^\s+"(\w+)":\s*\{\s*url:', block, re.M)]


def target_name(item: str) -> str:
    """A type name, or a fixture file (--file) by its stem without _Preview, as drift names it."""
    if not item.endswith(".qml"):
        return item
    return Path(item).stem.removesuffix("_Preview")


def run_drift(binary: Path, items: list[str], extra: list[str], shot_dir: Path, theme: str,
              offscreen: bool, watchdog: int, load_only: bool) -> tuple[qmlrun.Run, list[dict]]:
    with tempfile.TemporaryDirectory(prefix="drift-preview-") as tmp:
        env = dict(os.environ, XDG_DATA_HOME=f"{tmp}/data", XDG_CONFIG_HOME=f"{tmp}/config",
                   XDG_CACHE_HOME=f"{tmp}/cache", DRIFT_THEME=theme)
        if offscreen:
            env["QT_QPA_PLATFORM"] = "offscreen"
        else:
            env.pop("QT_QPA_PLATFORM", None)
        names = [i for i in items if not i.endswith(".qml")]
        files = [i for i in items if i.endswith(".qml")]
        diagnostics = Path(tmp) / "diagnostics.jsonl"
        cmd = [str(binary), *(["--preview=" + ",".join(names)] if names else []),
               *[f"--preview-file={f}" for f in files], f"--preview-shot={shot_dir}",
               *(["--preview-load-only"] if load_only else []),
               f"--diagnostics-out={diagnostics}", f"--watchdog={watchdog}", *extra]
        result = qmlrun.run(cmd, env, watchdog + KILL_MARGIN)
        return result, qmlrun.read_records(diagnostics)


def evaluate_batch(names: list[str], result: qmlrun.Run, records: list[dict], shot_dir: Path,
                   load_only: bool) -> tuple[dict[str, list[str]], list[str]]:
    """Errors per preview, and the batch's own problems, which fail every preview in it."""
    found = qmlrun.targets(records)
    diagnostics = qmlrun.unexpected(records)
    errors = {}
    for n in names:
        own = [qmlrun.describe(d) for d in diagnostics if d.get("target") == n]
        target = found.get(n)
        if target and target["status"] != "passed" and not own:
            own.append(f"{target['status']} in phase {target['phase']}")
        if target and not load_only and not own and not (shot_dir / f"{n}.png").is_file():
            own.append("no image written")
        errors[n] = own
    batch = qmlrun.process_problems(result, records)
    batch += [qmlrun.describe(d) for d in diagnostics if d.get("target") not in names]
    if records and not batch:
        batch += [f"no result for {n}" for n in names if n not in found]
    # A nonzero exit that no preview accounts for still fails the batch, images or not.
    if result.returncode != 0 and not batch and not any(errors.values()):
        batch.append(f"exit code {result.returncode}")
    return errors, batch


def write_index(out: Path, results: list[dict]) -> None:
    cards = []
    for r in results:
        img = Path(r["shot"]).relative_to(out).as_posix() if r["shot"] else ""
        issues = "".join(f"<li>{html.escape(x)}</li>" for x in r["errors"])
        cards.append(
            f'<div class="card {r["status"]}"><h3>{html.escape(r["label"])} '
            f'<small>{r["theme"]} · {r["status"]}</small></h3>'
            + (f'<a href="{img}"><img src="{img}"></a>' if img else "<p>no image</p>")
            + (f"<ul>{issues}</ul>" if issues else "") + "</div>")
    (out / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>drift previews</title><style>"
        "body{font:13px sans-serif;background:#222;color:#ddd}"
        ".grid{display:flex;flex-wrap:wrap;gap:12px}.card{background:#333;padding:8px;max-width:420px}"
        ".card img{max-width:400px;max-height:500px;background:#888}.fail h3{color:#f77}"
        ".pass h3{color:#8d8}li{font:11px monospace;word-break:break-all}</style>"
        f'<div class="grid">{"".join(cards)}</div>')


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("names", nargs="*", help="type names or globs (default: every *_Preview.qml fixture)")
    ap.add_argument("--changed", nargs="?", const="", metavar="BASE",
                    help="previews for QML touched vs BASE (default origin/main), working tree included")
    ap.add_argument("--file", action="append", default=[], metavar="PATH",
                    help="a fixture file from outside src/qml (tests/qml-harness), repeatable")
    ap.add_argument("--list", action="store_true", help="list fixtures, previewable types and phone tools")
    ap.add_argument("--inventory", action="store_true",
                    help="classify every QML type: fixture, parent scenario, nonvisual or unclassified")
    ap.add_argument("--strict", action="store_true", help="with --inventory: exit 2 when any type is unclassified")
    ap.add_argument("--load-only", action="store_true",
                    help="check each preview reaches a presented frame without saving images (failures excepted)")
    ap.add_argument("--phone-tool", action="append", default=[], metavar="ID",
                    help="DemoPhone run with --phone-tool=ID[:mode]; 'all' runs every toolSpecs id")
    ap.add_argument("--theme", choices=["dark", "light", "both"], default="dark")
    ap.add_argument("--offscreen", action=argparse.BooleanOptionalAction, default=True,
                    help="QT_QPA_PLATFORM=offscreen (default); GPU and Skia content renders blank there")
    ap.add_argument("--batch", type=int,
                    help=f"previews per drift process (default {LOAD_ONLY_BATCH} with --load-only, else 1)")
    ap.add_argument("-j", "--jobs", type=int, default=min(4, os.cpu_count() or 1),
                    help="parallel drift preview processes (default min(4, cpu_count))")
    ap.add_argument("--timeout", type=int, default=60,
                    help="watchdog seconds per drift process; it is killed 30 s later")
    ap.add_argument("--build-dir")
    ap.add_argument("--out", help="output dir (default <build-dir>/preview-shots)")
    ap.add_argument("--json", action="store_true", help="print results as JSON")
    args = ap.parse_args()

    fixture_paths, types = discover()
    fixtures = list(fixture_paths)
    all_names = sorted(set(fixtures) | set(types))
    if args.inventory:
        rows, errors, demos = inventory(fixtures, types, json.loads(POLICY.read_text()))
        counts = {c: sum(r["class"] == c for r in rows.values())
                  for c in ("fixture", "parent-scenario", "nonvisual", "unclassified")}
        if args.json:
            print(json.dumps({"counts": counts, "components": rows, "fixturesWithoutComponent": demos,
                              "errors": errors}, indent=1))
        else:
            print(", ".join(f"{n} {c}" for c, n in counts.items()) + f" of {len(rows)} QML types")
            print(f"fixtures without a component of the same name: {' '.join(demos) or 'none'}")
            for e in errors:
                print(f"error: {e}", file=sys.stderr)
        return 2 if errors or (args.strict and counts["unclassified"]) else 0
    if args.list:
        data = {"fixtures": fixtures, "types": types, "phoneTools": phone_tool_ids()}
        if args.json:
            print(json.dumps(data, indent=1))
        else:
            for key, values in data.items():
                print(f"{key} ({len(values)}): {' '.join(values)}")
        return 0

    if args.names:
        names = sorted({n for pat in args.names for n in all_names if fnmatch.fnmatchcase(n, pat)})
        missing = [p for p in args.names if not any(fnmatch.fnmatchcase(n, p) for n in all_names)]
        if missing:
            print(f"error: no QML type matches {', '.join(missing)}", file=sys.stderr)
            return 2
    elif args.changed is not None:
        names = changed_names(args.changed or default_base(), set(all_names))
    elif args.phone_tool or args.file:
        names = []
    else:
        names = fixtures

    tools = phone_tool_ids()
    phone = []
    for t in args.phone_tool:
        if t == "all":
            phone += tools
        elif t.split(":")[0] in tools:
            phone.append(t)
        else:
            print(f"error: unknown phone tool {t} (known: {' '.join(tools)})", file=sys.stderr)
            return 2

    missing_files = [f for f in args.file if not Path(f).is_file() or not f.endswith(".qml")]
    if missing_files:
        print(f"error: not a .qml file: {', '.join(missing_files)}", file=sys.stderr)
        return 2
    names += [str(Path(f).resolve()) for f in args.file]

    if not names and not phone:
        print("nothing to preview")
        return 0

    build_dir, binary = qmlrun.find_binary(args.build_dir)
    if not previews_enabled(build_dir):
        print(f"error: {build_dir} was configured with DRIFT_QML_PREVIEWS=OFF", file=sys.stderr)
        return 2
    out = Path(args.out) if args.out else build_dir / "preview-shots"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    if args.offscreen:
        print("note: offscreen; GPU-drawn content (preview viewport, Skia text, thumbnails) is blank",
              file=sys.stderr)

    no_fixture = set(types) - set(fixtures)
    themes = ["dark", "light"] if args.theme == "both" else [args.theme]
    size = max(1, args.batch or (LOAD_ONLY_BATCH if args.load_only else 1))
    jobs = [(batch, [], None) for batch in batches(names, fixture_paths, size)]
    jobs += [(["DemoPhone"], [f"--phone-tool={t}"], t) for t in phone]

    work = [(theme, batch, extra, tool) for theme in themes for batch, extra, tool in jobs]

    def run_job(task: tuple[str, list[str], list[str], str | None]) -> list[dict]:
        theme, batch, extra, tool = task
        shot_dir = out / theme / (f"phone-{tool.replace(':', '-')}" if tool else "")
        shot_dir.mkdir(parents=True, exist_ok=True)
        run, records = run_drift(binary, batch, extra, shot_dir, theme, args.offscreen, args.timeout,
                                 args.load_only)
        log_name = f"{tool or target_name(batch[0])}.log".replace(":", "-")
        (out / theme / log_name).write_text(run.output)
        targets = [target_name(i) for i in batch]
        errors, batch_problems = evaluate_batch(targets, run, records, shot_dir, args.load_only)
        batch_results = []
        for item, name in zip(batch, targets):
            label = f"DemoPhone:{tool}" if tool else name
            found = errors[name] + batch_problems
            shot = next((p for p in (shot_dir / f"{name}.png", shot_dir / f"{name}.failure.png")
                         if p.is_file()), None)
            note = ""
            if name in no_fixture and any("required" in e.lower() for e in found):
                note = "needs a _Preview.qml fixture"
            batch_results.append({"label": label, "name": name, "item": item, "theme": theme,
                                  "status": "fail" if found else "pass", "exit": run.returncode,
                                  "timedOut": run.timed_out, "note": note, "shot": str(shot) if shot else "",
                                  "log": str(out / theme / log_name), "errors": found})
        return batch_results

    results = []
    workers = max(1, min(args.jobs, len(work)))
    if workers == 1:
        for task in work:
            results.extend(run_job(task))
    else:
        with ThreadPoolExecutor(max_workers=workers) as pool:
            for batch_results in pool.map(run_job, work):
                results.extend(batch_results)

    write_index(out, results)
    failed = [r for r in results if r["status"] == "fail"]
    if args.json:
        print(json.dumps({"out": str(out), "results": results}, indent=1))
    else:
        for r in results:
            extra = f" ({r['note']})" if r["note"] else ""
            print(f"{r['status'].upper():4} {r['theme']:5} {r['label']}{extra}")
            for line in r["errors"][:5]:
                print(f"     {line}")
        counts = {s: sum(r["status"] == s for r in results) for s in ("pass", "fail")}
        print(f"{counts['pass']} pass, {counts['fail']} fail; index: {out / 'index.html'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
