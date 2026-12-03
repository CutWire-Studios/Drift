#!/usr/bin/env python3
"""Summarise source strings added to or removed from i18n/*.ts compared with a git ref.

Use after `cmake --build build --target update_translations` to review the catalogue change before
committing it. A large removal of strings from QML contexts usually means lupdate ran without QML
support; that exits 1. Translations of removed strings are lost unless carried to the new context.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def messages(xml_text: str) -> dict[tuple[str, str], bool]:
    """(context, source) -> whether it has a finished translation."""
    out = {}
    for ctx in ET.fromstring(xml_text).iter("context"):
        name = ctx.findtext("name") or ""
        for msg in ctx.iter("message"):
            trans = msg.find("translation")
            if trans is not None and trans.get("type") in ("vanished", "obsolete"):
                continue
            done = trans is not None and trans.get("type") != "unfinished" and bool("".join(trans.itertext()).strip())
            out[(name, msg.findtext("source") or "")] = done
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ref", default="HEAD", help="compare the working tree with this ref (default HEAD)")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    changed = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", args.ref, "--", "i18n/*.ts"],
                             capture_output=True, text=True, check=True).stdout.split()
    qml_contexts = {p.stem for p in (ROOT / "src" / "qml").rglob("*.qml")}
    report, suspicious = [], False
    for path in changed:
        old_text = subprocess.run(["git", "-C", str(ROOT), "show", f"{args.ref}:{path}"],
                                  capture_output=True, text=True).stdout
        new_file = ROOT / path
        old = messages(old_text) if old_text else {}
        new = messages(new_file.read_text(encoding="utf-8")) if new_file.exists() else {}
        added = sorted(set(new) - set(old))
        removed = sorted(set(old) - set(new))
        lost = [k for k in removed if old[k]]
        removed_qml = sum(ctx in qml_contexts for ctx, _ in removed)
        strip = removed_qml > 50 and removed_qml > len(added)
        suspicious |= strip
        report.append({"file": path, "added": len(added), "removed": len(removed),
                       "removedTranslated": len(lost), "removedFromQml": removed_qml, "qmlStripped": strip,
                       "addedSample": [f"{c}: {s}" for c, s in added[:10]],
                       "removedSample": [f"{c}: {s}" for c, s in removed[:10]]})

    if args.json:
        print(json.dumps(report, indent=1))
    elif not report:
        print(f"no i18n/*.ts changes vs {args.ref}")
    else:
        for r in report:
            flag = "  QML STRINGS STRIPPED (lupdate without QML support?)" if r["qmlStripped"] else ""
            print(f"{r['file']}: +{r['added']} -{r['removed']} ({r['removedTranslated']} translated lost){flag}")
        first = report[0]
        for line in first["addedSample"]:
            print(f"  + {line}")
        for line in first["removedSample"]:
            print(f"  - {line}")
    return 1 if suspicious else 0


if __name__ == "__main__":
    sys.exit(main())
