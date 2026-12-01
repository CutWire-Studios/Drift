#!/usr/bin/env python3
"""Run drift's QML component previews (--preview / --preview-shot) in batch and report QML errors.

Shots, logs and an index.html contact sheet go to --out. See docs/qml-previews.md.
"""

from __future__ import annotations

import argparse
import fnmatch
import html
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
QML_ROOT = ROOT / "src" / "qml"
HOST_FILES = {"PreviewHost", "PreviewMockData"}

QML_LINE = re.compile(r"\.qml:\d+")
LOAD_FAIL = re.compile(r"^preview (\w+): ")
ERROR_WORDS = re.compile(r"Error|is not a type|is not defined|Cannot |not found|failed to load|Insufficient arguments|Required property")


def find_build_dir(explicit: str | None) -> Path:
    candidates = [Path(explicit)] if explicit else [ROOT / "build-dev", ROOT / "build"]
    for d in candidates:
        if (d / "drift").is_file():
            return d
    sys.exit(f"error: no drift binary in {', '.join(str(c) for c in candidates)} (use --build-dir)")


def previews_enabled(build_dir: Path) -> bool:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return True
    m = re.search(r"^DRIFT_QML_PREVIEWS:BOOL=(\w+)", cache.read_text(errors="replace"), re.M)
    return not m or m.group(1).upper() in ("ON", "TRUE", "1")


def discover() -> tuple[list[str], list[str]]:
    fixtures, types = set(), set()
    for p in QML_ROOT.rglob("*.qml"):
        stem = p.stem
        if stem.endswith("_Preview"):
            fixtures.add(stem[: -len("_Preview")])
        elif stem not in HOST_FILES:
            types.add(stem)
    return sorted(fixtures), sorted(types)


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


def run_drift(binary: Path, names: list[str], extra: list[str], shot_dir: Path, theme: str,
              offscreen: bool, timeout: int) -> tuple[int | str, str]:
    with tempfile.TemporaryDirectory(prefix="drift-preview-") as tmp:
        env = dict(os.environ, XDG_DATA_HOME=f"{tmp}/data", XDG_CONFIG_HOME=f"{tmp}/config",
                   XDG_CACHE_HOME=f"{tmp}/cache", DRIFT_THEME=theme)
        if offscreen:
            env["QT_QPA_PLATFORM"] = "offscreen"
        else:
            env.pop("QT_QPA_PLATFORM", None)
        cmd = [str(binary), "--preview=" + ",".join(names), f"--preview-shot={shot_dir}", *extra]
        proc = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors="replace", start_new_session=True)
        try:
            out, _ = proc.communicate(timeout=timeout)
            return proc.returncode, out
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            out, _ = proc.communicate()
            return "timeout", out


def attribute(log: str, names: list[str]) -> dict[str, dict[str, list[str]]]:
    issues = {n: {"errors": [], "warnings": []} for n in names}
    for line in log.splitlines():
        m = LOAD_FAIL.match(line)
        if m and m.group(1) in issues:
            issues[m.group(1)]["errors"].append(line)
            continue
        if not QML_LINE.search(line):
            continue
        kind = "errors" if ERROR_WORDS.search(line) else "warnings"
        owners = [n for n in names if re.search(rf"/{n}(_Preview)?\.qml:", line)] or names
        for n in owners:
            issues[n][kind].append(line)
    return issues


def write_index(out: Path, results: list[dict]) -> None:
    cards = []
    for r in results:
        img = Path(r["shot"]).relative_to(out).as_posix() if r["shot"] else ""
        issues = "".join(f"<li>{html.escape(x)}</li>" for x in r["errors"] + r["warnings"])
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
        ".warn h3{color:#fc6}.pass h3{color:#8d8}li{font:11px monospace;word-break:break-all}</style>"
        f'<div class="grid">{"".join(cards)}</div>')


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("names", nargs="*", help="type names or globs (default: every *_Preview.qml fixture)")
    ap.add_argument("--changed", nargs="?", const="", metavar="BASE",
                    help="previews for QML touched vs BASE (default origin/main), working tree included")
    ap.add_argument("--list", action="store_true", help="list fixtures, previewable types and phone tools")
    ap.add_argument("--phone-tool", action="append", default=[], metavar="ID",
                    help="DemoPhone run with --phone-tool=ID[:mode]; 'all' runs every toolSpecs id")
    ap.add_argument("--theme", choices=["dark", "light", "both"], default="dark")
    ap.add_argument("--offscreen", action=argparse.BooleanOptionalAction, default=True,
                    help="QT_QPA_PLATFORM=offscreen (default); GPU and Skia content renders blank there")
    ap.add_argument("--batch", type=int, default=1, help="previews per drift process (default 1)")
    ap.add_argument("--timeout", type=int, default=60, help="seconds per drift process")
    ap.add_argument("--build-dir")
    ap.add_argument("--out", help="output dir (default <build-dir>/preview-shots)")
    ap.add_argument("--json", action="store_true", help="print results as JSON")
    args = ap.parse_args()

    fixtures, types = discover()
    all_names = sorted(set(fixtures) | set(types))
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
    elif args.phone_tool:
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

    if not names and not phone:
        print("nothing to preview")
        return 0

    build_dir = find_build_dir(args.build_dir)
    if not previews_enabled(build_dir):
        print(f"error: {build_dir} was configured with DRIFT_QML_PREVIEWS=OFF", file=sys.stderr)
        return 2
    binary = build_dir / "drift"
    out = Path(args.out) if args.out else build_dir / "preview-shots"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    if args.offscreen:
        print("note: offscreen; GPU-drawn content (preview viewport, Skia text, thumbnails) is blank",
              file=sys.stderr)

    no_fixture = set(types) - set(fixtures)
    themes = ["dark", "light"] if args.theme == "both" else [args.theme]
    jobs = [(names[i:i + max(1, args.batch)], [], None) for i in range(0, len(names), max(1, args.batch))]
    jobs += [(["DemoPhone"], [f"--phone-tool={t}"], t) for t in phone]

    results = []
    for theme in themes:
        for batch, extra, tool in jobs:
            shot_dir = out / theme / (f"phone-{tool.replace(':', '-')}" if tool else "")
            shot_dir.mkdir(parents=True, exist_ok=True)
            code, log = run_drift(binary, batch, extra, shot_dir, theme, args.offscreen, args.timeout)
            log_name = f"{tool or batch[0]}.log".replace(":", "-")
            (out / theme / log_name).write_text(log)
            for name, found in attribute(log, batch).items():
                label = f"DemoPhone:{tool}" if tool else name
                shot = shot_dir / f"{name}.png"
                failed = code == "timeout" or not shot.is_file() or found["errors"] or (code != 0 and len(batch) == 1)
                status = "fail" if failed else "warn" if found["warnings"] else "pass"
                note = "timeout" if code == "timeout" else ""
                if isinstance(code, int) and code < 0:
                    note = f"crashed ({signal.Signals(-code).name})"
                    if args.offscreen and code == -signal.SIGSEGV:
                        note += "; timeline painting crashes offscreen, retry with --no-offscreen"
                if name in no_fixture and any("required" in e.lower() for e in found["errors"] + found["warnings"]):
                    note = "needs a _Preview.qml fixture"
                results.append({"label": label, "name": name, "theme": theme, "status": status,
                                "exit": code, "note": note, "shot": str(shot) if shot.is_file() else "",
                                "log": str(out / theme / log_name), **found})

    write_index(out, results)
    failed = [r for r in results if r["status"] == "fail"]
    if args.json:
        print(json.dumps({"out": str(out), "results": results}, indent=1))
    else:
        for r in results:
            extra = f" ({r['note']})" if r["note"] else ""
            print(f"{r['status'].upper():4} {r['theme']:5} {r['label']}{extra}")
            for line in (r["errors"] + r["warnings"])[:5]:
                print(f"     {line}")
        counts = {s: sum(r["status"] == s for r in results) for s in ("pass", "warn", "fail")}
        print(f"{counts['pass']} pass, {counts['warn']} warn, {counts['fail']} fail; index: {out / 'index.html'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
