#!/usr/bin/env bash
# Installs aqtinstall into a venv at <dir> from the wheels pinned in third_party/sources.lock
# (the aqtinstall-wheel:* lines: aqtinstall and every dependency), with pip kept off PyPI. Puts
# aqt at <dir>/bin/aqt.
#
#   scripts/ci/install-aqtinstall.sh <dir>
#
# A plain venv rather than pipx: pipx fetches pip and setuptools from PyPI for its shared venv.
# The wheels are for CPython 3.12 on x86_64 Linux, the ubuntu-24.04 runners' python3. To bump,
# run `pip download aqtinstall --only-binary=:all:` under a real 3.12 on x86_64 Linux (pip's
# --python-version flag judges dependency markers by the running interpreter and misses
# backports.zstd), then pin each wheel with
# scripts/ci/mirror-sources.py pin aqtinstall-wheel:<name>@<version> <files.pythonhosted.org URL>.
set -euo pipefail

dir=${1:?usage: install-aqtinstall.sh <dir>}
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
wheels=$(mktemp -d)
trap 'rm -rf "$wheels"' EXIT

# pip needs each wheel under its real file name, the last part of its URL.
awk 'index($1, "aqtinstall-wheel:") == 1 { print $1, $4 }' "$root/third_party/sources.lock" |
    while read -r name url; do
        "$root/third_party/fetch-pinned.sh" "$name" "$wheels/${url##*/}"
    done

python3 -m venv "$dir"
"$dir/bin/pip" install --quiet --no-index --find-links "$wheels" aqtinstall
"$dir/bin/aqt" version
