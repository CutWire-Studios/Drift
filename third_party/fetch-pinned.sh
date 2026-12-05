#!/usr/bin/env bash
# Downloads a file pinned in third_party/sources.lock and refuses anything else.
#
#   third_party/fetch-pinned.sh <name[@version]> <file>
#   third_party/fetch-pinned.sh --extract <name[@version]> <dir>   (tarballs; the top folder is stripped)
#
# A bare <name> is allowed when the lock pins exactly one version of it.
#
# Tries https://deps.cutwire.org/<sha512> first, then the lock's URLs in order. Each download is
# capped at the pinned size, then checked against the exact size and the SHA-512; a candidate
# that fails either is discarded and the next URL tried, and the script fails if none passes.
# An existing <file> that already matches is kept.
set -euo pipefail

LOCK="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/sources.lock"
MIRROR="https://deps.cutwire.org/"

extract=0
if [ "${1:-}" = --extract ]; then extract=1; shift; fi
[ $# -eq 2 ] || { sed -n '4,7p' "${BASH_SOURCE[0]}" | cut -c3- >&2; exit 2; }
name=$1
dest=$2

line=$(awk -v n="$name" '$1 == n || index($1, n "@") == 1' "$LOCK")
[ -n "$line" ] || { echo "fetch-pinned: no pin for $name in $LOCK" >&2; exit 1; }
[ "$(printf '%s\n' "$line" | wc -l)" -eq 1 ] || { echo "fetch-pinned: several pins match $name; give name@version" >&2; exit 1; }
read -r _ size sha urls <<< "$line"

# macOS has shasum but no sha512sum.
sha512() {
    if command -v sha512sum > /dev/null; then sha512sum "$1"; else shasum -a 512 "$1"; fi | cut -d' ' -f1
}
matches() {
    [ -f "$1" ] || return 1
    local got
    got=$(wc -c < "$1" | tr -d ' ')
    if [ "$got" != "$size" ]; then
        echo "fetch-pinned: $name is $got bytes, pinned at $size" >&2
        return 1
    fi
    if [ "$(sha512 "$1")" != "$sha" ]; then
        echo "fetch-pinned: $name does not match its pinned SHA-512" >&2
        return 1
    fi
}

if [ $extract = 1 ]; then
    file=$(mktemp)
    trap 'rm -f "$file"' EXIT
else
    file=$dest
    if [ -f "$file" ] && matches "$file" 2> /dev/null; then exit 0; fi
fi

ok=0
for url in "$MIRROR$sha" $urls; do
    rm -f "$file"
    # --max-filesize stops a download whose announced or received size passes the pin, before
    # anything is hashed.
    if ! curl -fsSL --retry 3 --max-filesize "$size" -o "$file" "$url"; then
        echo "fetch-pinned: $url failed" >&2
        continue
    fi
    if matches "$file"; then ok=1; break; fi
    echo "fetch-pinned: discarded the download from $url" >&2
done
if [ $ok = 0 ]; then
    rm -f "$file"
    echo "fetch-pinned: no URL served the pinned $name" >&2
    exit 1
fi

if [ $extract = 1 ]; then
    mkdir -p "$dest"
    tar -xf "$file" -C "$dest" --strip-components=1
fi
