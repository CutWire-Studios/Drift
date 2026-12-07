#!/usr/bin/env python3
"""Keep the pinned downloads on the dependency mirror (deps.cutwire.org).

    scripts/ci/mirror-sources.py check
    scripts/ci/mirror-sources.py fetch <dir>
    scripts/ci/mirror-sources.py pin <name@version> <url>...

Covers third_party/sources.lock (size and SHA-512 per file, read by third_party/fetch-pinned.sh
and cmake/DriftPinned.cmake) and the Flatpak manifests' archive sources, whose url is
https://deps.cutwire.org/<sha512> with the upstream URLs in mirror-urls. Both use the name-by-hash scheme vcpkg's
x-azurl source uses, so one bucket serves all three.

check  fails if a Flatpak source's url is not the mirror, or if the mirror does not hold a file yet
       (run it in CI so a bump cannot land before the mirror has the new file).
fetch  downloads each file from its own URLs into <dir>, verifies it (size and SHA-512 for the
       lock; sha256 and the SHA-512 in the mirror URL for Flatpak) and names it by the SHA-512.
       Upload the directory with scripts/ci/deps-mirror-upload.sh.
pin    downloads <url> and prints the sources.lock line for it.

Line-based rather than a YAML parser: PyYAML is not guaranteed on a runner, and the manifests are
ours, so their layout is known (see make-nightly-flatpak-manifest.py, which does the same).
"""

import hashlib
import os
import re
import sys
import urllib.error
import urllib.request

LOCK = "third_party/sources.lock"
MANIFESTS = ["flatpak/org.cutwire.Drift.yml", "flatpak/org.cutwire.Drift.flathub.yml"]
MIRROR = "https://deps.cutwire.org/"
USER_AGENT = "drift-ci"

SOURCE_RE = re.compile(r"^(\s*)- type: (\S+)")
KEY_RE = re.compile(r"^\s*(url|sha256): (\S+)")
LIST_URL_RE = re.compile(r"^\s*- (https?://\S+)")
SHA512_RE = re.compile(r"[0-9a-f]{128}")


class Pin:
    def __init__(self, where, urls, sha512, size=None, sha256=None):
        self.where, self.urls, self.sha512, self.size, self.sha256 = where, urls, sha512, size, sha256

    def verify(self, data):
        if self.size is not None and len(data) != self.size:
            return f"is {len(data)} bytes, pinned at {self.size}"
        if self.sha256 and hashlib.sha256(data).hexdigest() != self.sha256:
            return "does not match its sha256"
        if hashlib.sha512(data).hexdigest() != self.sha512:
            return "does not match its SHA-512"
        return None


def lock_pins():
    with open(LOCK, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            fields = line.split()
            if not fields or fields[0].startswith("#"):
                continue
            where = f"{LOCK}:{n} ({fields[0]})"
            if len(fields) < 4 or not fields[1].isdigit() or not SHA512_RE.fullmatch(fields[2]):
                raise SystemExit(f"{where}: expected <name@version> <size> <sha512> <url>...")
            yield Pin(where, fields[3:], fields[2], size=int(fields[1]))


def flatpak_sources(path):
    """Yields a Pin for each archive or file source of a manifest."""
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    i = 0
    while i < len(lines):
        m = SOURCE_RE.match(lines[i])
        if not m:
            i += 1
            continue
        indent, kind, start = len(m.group(1)), m.group(2), i
        fields, mirrors = {}, []
        i += 1
        while i < len(lines):
            line = lines[i]
            stripped = line.lstrip()
            if stripped and not stripped.startswith("#") and len(line) - len(stripped) <= indent:
                break
            k = KEY_RE.match(line)
            if k:
                fields[k.group(1)] = k.group(2)
            else:
                u = LIST_URL_RE.match(line)
                if u:
                    mirrors.append(u.group(1))
            i += 1
        if kind not in ("archive", "file"):
            continue
        where = f"{path}:{start + 1}"
        if "url" not in fields or "sha256" not in fields:
            raise SystemExit(f"{where}: archive source without url or sha256")
        urls = [fields["url"]] + mirrors
        ours = [u for u in urls if u.startswith(MIRROR)]
        if urls[0] not in ours or len(ours) != 1 or not SHA512_RE.fullmatch(ours[0][len(MIRROR):]):
            raise SystemExit(f"{where}: url must be {MIRROR}<sha512>, with the upstream URLs in mirror-urls")
        yield Pin(where, urls[1:], ours[0][len(MIRROR):], sha256=fields["sha256"])


def all_pins():
    pins = {}
    for pin in list(lock_pins()) + [p for m in MANIFESTS for p in flatpak_sources(m)]:
        pins.setdefault(pin.sha512, pin)
    return pins


def request(url, method="GET"):
    return urllib.request.urlopen(
        urllib.request.Request(url, method=method, headers={"User-Agent": USER_AGENT}), timeout=120)


def download(url):
    with request(url) as r:
        return r.read()


def check():
    missing = 0
    for sha512, pin in all_pins().items():
        try:
            request(MIRROR + sha512, "HEAD").close()
            print(f"ok       {pin.where}")
        except urllib.error.HTTPError as e:
            print(f"MISSING  {pin.where}: mirror answered {e.code}")
            missing += 1
    if missing:
        print(f"{missing} file(s) not on the mirror: run the deps mirror workflow.", file=sys.stderr)
        return 1
    return 0


def fetch(out):
    os.makedirs(out, exist_ok=True)
    for sha512, pin in all_pins().items():
        dest = os.path.join(out, sha512)
        if os.path.exists(dest):
            continue
        # The file's own URLs only: the point is to fill the mirror, not to read from it.
        for url in pin.urls:
            try:
                data = download(url)
            except (urllib.error.URLError, TimeoutError) as e:
                print(f"{url}: {e}", file=sys.stderr)
                continue
            problem = pin.verify(data)
            if problem is None:
                break
            print(f"{url} {problem}", file=sys.stderr)
        else:
            raise SystemExit(f"{pin.where}: no URL served the pinned file")
        with open(dest, "wb") as f:
            f.write(data)
        print(f"fetched  {pin.where}")
    return 0


def pin(name, urls):
    data = download(urls[0])
    print(name, len(data), hashlib.sha512(data).hexdigest(), *urls)
    return 0


def main():
    args = sys.argv[1:]
    if args == ["check"]:
        return check()
    if len(args) == 2 and args[0] == "fetch":
        return fetch(args[1])
    if len(args) >= 3 and args[0] == "pin":
        return pin(args[1], args[2:])
    print(__doc__.split("\n\n")[1], file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
