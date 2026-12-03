#!/usr/bin/env python3
"""Filter Android logcat for drift's QML errors and native crashes.

On Android, QML runtime errors (TypeError, a signal called with too few arguments) only reach
logcat. Dumps the current log by default; --clear empties it first so only a fresh reproduction is
shown, and --follow streams. Exit 1 when anything matched (or adb failed), 0 when clean.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys

QML = re.compile(r"\.qml:\d+|TypeError|ReferenceError|Insufficient arguments|Binding loop|is not a type")
NATIVE = re.compile(r"Fatal signal|\sF DEBUG\s*:|AndroidRuntime: FATAL|Abort message")
SOURCE = re.compile(r"qrc:/qt/qml/Drift/(src/qml/\S+?\.qml):(\d+)")


def classify(line: str) -> dict | None:
    if QML.search(line):
        m = SOURCE.search(line)
        return {"kind": "qml", "source": f"{m.group(1)}:{m.group(2)}" if m else "", "line": line.rstrip()}
    if NATIVE.search(line):
        return {"kind": "native", "source": "", "line": line.rstrip()}
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-s", "--serial", help="device serial, when several are attached")
    ap.add_argument("--clear", action="store_true", help="clear logcat, then wait for Enter after you reproduce")
    ap.add_argument("--follow", action="store_true", help="stream matches until Ctrl+C")
    ap.add_argument("--input", help="filter a saved logcat file instead of a device")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    if args.input:
        with open(args.input, errors="replace") as f:
            lines = f.read().splitlines()
    else:
        if not shutil.which("adb"):
            print("error: adb not found on PATH", file=sys.stderr)
            return 2
        adb = ["adb", *(["-s", args.serial] if args.serial else [])]
        state = subprocess.run([*adb, "get-state"], capture_output=True, text=True)
        if state.returncode != 0 or state.stdout.strip() != "device":
            print(f"error: no usable device ({(state.stderr or state.stdout).strip()}); check `adb devices -l`",
                  file=sys.stderr)
            return 2
        if args.clear:
            subprocess.run([*adb, "logcat", "-c"], check=True)
            if not args.follow:
                input("logcat cleared; reproduce on the device, then press Enter: ")
        if args.follow:
            proc = subprocess.Popen([*adb, "logcat", "-v", "threadtime"], stdout=subprocess.PIPE,
                                    text=True, errors="replace")
            try:
                for line in proc.stdout:
                    hit = classify(line)
                    if hit:
                        print(json.dumps(hit) if args.json else f"{hit['kind']:6} {hit['line']}", flush=True)
            except KeyboardInterrupt:
                proc.terminate()
            return 0
        lines = subprocess.run([*adb, "logcat", "-d", "-v", "threadtime"], capture_output=True, text=True,
                               errors="replace", check=True).stdout.splitlines()

    hits = [h for h in map(classify, lines) if h]
    if args.json:
        print(json.dumps(hits, indent=1))
    else:
        for h in hits:
            print(f"{h['kind']:6} {h['source'] + ' ' if h['source'] else ''}{h['line']}")
        print(f"{sum(h['kind'] == 'qml' for h in hits)} qml, {sum(h['kind'] == 'native' for h in hits)} native")
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
