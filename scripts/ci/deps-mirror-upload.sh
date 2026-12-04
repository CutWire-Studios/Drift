#!/usr/bin/env bash
# Uploads every file in a directory to the dependency mirror (deps.cutwire.org), named by its
# SHA512: the name vcpkg's x-azurl asset source and the Flatpak manifests' mirror-urls ask for.
# Run by deps-mirror.yml on vcpkg's downloads directory after a build that fetched from the
# original URLs, and on the directory scripts/ci/mirror-sources.py fetch fills.
#
# An object that is already there is skipped, because its name is the hash of its contents. Files
# that are not vcpkg assets (git archives from vcpkg_from_git) are uploaded too; nothing asks for
# them, so they only cost storage.
#
# Needs R2_ENDPOINT, R2_BUCKET, R2_ACCESS_KEY_ID and R2_SECRET_ACCESS_KEY in the environment.
set -euo pipefail

dir=${1:?usage: deps-mirror-upload.sh <dir>}
: "${R2_ENDPOINT:?}" "${R2_BUCKET:?}" "${R2_ACCESS_KEY_ID:?}" "${R2_SECRET_ACCESS_KEY:?}"

# R2 speaks S3, which curl signs itself (--aws-sigv4). The key goes in through a config on stdin
# so it never appears in the process list.
r2() {
    printf 'user = "%s:%s"\n' "$R2_ACCESS_KEY_ID" "$R2_SECRET_ACCESS_KEY" |
        curl -K - --aws-sigv4 aws:amz:auto:s3 -fsS --retry 3 "$@"
}

# macOS has shasum but no sha512sum.
if command -v sha512sum > /dev/null; then sha512=sha512sum; else sha512="shasum -a 512"; fi

uploaded=0
present=0
for f in "$dir"/*; do
    [ -f "$f" ] || continue
    sha=$($sha512 "$f" | cut -d' ' -f1)
    object="$R2_ENDPOINT/$R2_BUCKET/$sha"
    if r2 -o /dev/null -I "$object" 2>/dev/null; then
        present=$((present + 1))
        continue
    fi
    r2 -o /dev/null -T "$f" "$object"
    echo "uploaded $(basename "$f") as $sha"
    uploaded=$((uploaded + 1))
done
echo "$uploaded uploaded, $present already in the mirror"
