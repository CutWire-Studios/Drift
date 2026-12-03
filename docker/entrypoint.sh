#!/bin/sh
# Container entrypoint: Drift as a headless MCP server.
#
#   docker run ... ghcr.io/cutwire-studios/drift [drift args]               MCP over HTTP on :8080
#   docker run -i ... ghcr.io/cutwire-studios/drift --mcp-stdio [drift args]  MCP on stdin/stdout
#
# Extra arguments (a project path, --gpu 1, ...) go straight to drift.
set -eu

# Qt wants a private runtime directory and warns (or refuses, for some plugins) when it is
# missing or not 0700. /tmp is per container, so this never collides with anything.
mkdir -p "$XDG_RUNTIME_DIR"
chmod 0700 "$XDG_RUNTIME_DIR"

for arg in "$@"; do
    if [ "$arg" = "--mcp-stdio" ]; then
        # The MCP stdio transport allows nothing but protocol messages on stdout, so this path
        # prints nothing and runs no WebDAV server: files move through the /work volume.
        exec drift --headless "$@"
    fi
done

if [ -n "${DRIFT_MCP_TOKEN:-}" ]; then
    token="$DRIFT_MCP_TOKEN"
else
    # od is coreutils, so this needs nothing beyond the base image.
    token="$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')"
    cat >&2 <<EOF
Drift MCP token (generated; set DRIFT_MCP_TOKEN to choose your own):

    $token

Connect an agent:
    claude mcp add --transport http drift http://localhost:8080/mcp --header "Authorization: Bearer $token"

Files in /work over WebDAV, user "drift" and the same token as the password:
    curl -u drift:$token -T clip.mp4 http://localhost:8081/
    curl -u drift:$token -O http://localhost:8081/out.mp4

EOF
fi

# Credentials go through the environment rather than argv so they do not show in ps.
# rclone maps every flag to RCLONE_<FLAG>, which covers --user and --pass.
RCLONE_USER=drift RCLONE_PASS="$token" rclone serve webdav /work --addr :8081 >&2 &

export DRIFT_MCP_TOKEN="$token"
exec drift --headless --mcp-host "${DRIFT_MCP_HOST:-0.0.0.0}" --mcp-port 8080 "$@"
