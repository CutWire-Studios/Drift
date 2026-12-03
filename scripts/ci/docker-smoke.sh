#!/usr/bin/env bash
# Smoke-test the Docker image before it is pushed: the MCP server comes up with a usable OpenGL
# context, an agent can import, capture and export, and the export can be fetched over WebDAV.
#
#   scripts/ci/docker-smoke.sh <image>
#
# Needs docker, curl and jq on the host. ffmpeg and ffprobe run inside the image, so the host
# does not need them.
set -euo pipefail

IMAGE="${1:?usage: docker-smoke.sh <image>}"
TOKEN="smoke-$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')"
NAME="drift-smoke-$$"
MCP="http://127.0.0.1:8080/mcp"
DAV="http://127.0.0.1:8081"

WORK="$(mktemp -d)"
# The container runs as uid 1000, which is not the runner's user.
chmod 0777 "$WORK"

cleanup() {
    status=$?
    if [ "$status" -ne 0 ]; then
        echo "--- container log" >&2
        docker logs "$NAME" >&2 2>&1 || true
    fi
    docker rm -f "$NAME" >/dev/null 2>&1 || true
    # Files the container wrote are uid 1000's; let the image remove them.
    docker run --rm --entrypoint sh -u 0 -v "$WORK:/work" "$IMAGE" -c 'rm -rf /work/* /work/.[!.]*' >/dev/null 2>&1 || true
    rm -rf "$WORK"
    exit "$status"
}
trap cleanup EXIT

fail() {
    echo "::error::$*" >&2
    exit 1
}

echo "Generating a test clip"
docker run --rm --entrypoint ffmpeg -v "$WORK:/work" "$IMAGE" -hide_banner -loglevel error \
    -f lavfi -i testsrc2=size=320x180:rate=30:duration=2 \
    -f lavfi -i sine=frequency=440:sample_rate=48000:duration=2 \
    -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest /work/clip.mp4

echo "Starting $IMAGE"
docker run -d --init --name "$NAME" -e DRIFT_MCP_TOKEN="$TOKEN" -v "$WORK:/work" \
    -p 127.0.0.1:8080:8080 -p 127.0.0.1:8081:8081 "$IMAGE" >/dev/null

# /health is 503 until (and unless) there is a 3.3 context, so -f keeps the loop going.
health=""
for _ in $(seq 60); do
    if health="$(curl -fsS --max-time 5 http://127.0.0.1:8080/health 2>/dev/null)"; then
        break
    fi
    health=""
    sleep 1
done
[ -n "$health" ] || fail "/health did not answer ok within 60 s: $(curl -sS http://127.0.0.1:8080/health || true)"
echo "health: $health"
jq -e '.ok == true and .headless == true' <<<"$health" >/dev/null || fail "unexpected /health: $health"
jq -e '.opengl | capture("^(?<major>[0-9]+)\\.(?<minor>[0-9]+)")
       | (.major | tonumber) * 100 + (.minor | tonumber) >= 303' <<<"$health" >/dev/null \
    || fail "OpenGL below 3.3: $health"

id=0
rpc() {
    local method="$1" params="$2"
    id=$((id + 1))
    curl -fsS --max-time 620 "$MCP" \
        -H "Authorization: Bearer $TOKEN" -H "Content-Type: application/json" \
        -d "$(jq -cn --arg m "$method" --argjson p "$params" --argjson id "$id" \
                '{jsonrpc:"2.0", id:$id, method:$m, params:$p}')"
}

# Calls a tool and prints its JSON text block; fails on a JSON-RPC error, isError or ok:false.
call() {
    local name="$1" args="$2" reply text
    reply="$(rpc tools/call "$(jq -cn --arg n "$name" --argjson a "$args" '{name:$n, arguments:$a}')")"
    if ! jq -e '.error == null and (.result.isError | not)' <<<"$reply" >/dev/null; then
        fail "$name failed: $(head -c 2000 <<<"$reply")"
    fi
    text="$(jq -r '.result.content[0].text' <<<"$reply")"
    jq -e '.ok != false' <<<"$text" >/dev/null || fail "$name failed: $text"
    printf '%s\n' "$text"
}

echo "Checking the token is enforced"
code="$(curl -s -o /dev/null -w '%{http_code}' -H "Content-Type: application/json" -d '{}' "$MCP")"
[ "$code" = 401 ] || fail "POST /mcp without a token answered $code, not 401"
code="$(curl -s -o /dev/null -w '%{http_code}' "$DAV/clip.mp4")"
[ "$code" = 401 ] || fail "WebDAV without credentials answered $code, not 401"

echo "initialize"
rpc initialize '{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"docker-smoke","version":"1"}}' \
    | jq -e '.result.serverInfo' || fail "initialize returned no serverInfo"

echo "tools/list"
tools="$(rpc tools/list '{}')"
for tool in catalog apply inspect capture; do
    jq -e --arg t "$tool" '[.result.tools[].name] | index($t)' <<<"$tools" >/dev/null \
        || fail "tools/list has no $tool"
done

echo "import_media"
imported="$(call import_media '{"paths":["/work/clip.mp4"]}')"
jq -e '(.missing // []) == [] and (.assets | length) == 1' <<<"$imported" >/dev/null \
    || fail "import_media: $imported"
asset="$(jq -r '.assets[0].id' <<<"$imported")"

echo "place_clip"
call place_clip "$(jq -cn --arg a "$asset" '{asset:$a, at:0}')" >/dev/null

echo "capture"
reply="$(rpc tools/call '{"name":"capture","arguments":{"at":1}}')"
jq -e '.result.isError != true and any(.result.content[]; .type == "image" and (.data | length) > 1000)' \
    <<<"$reply" >/dev/null || fail "capture returned no image: $(head -c 2000 <<<"$reply")"

echo "export_video"
exported="$(call export_video '{"path":"/work/smoke-out.mp4"}')"
out="$(jq -r '.path' <<<"$exported")"
case "$out" in
    /work/*) ;;
    *) fail "export went outside /work: $exported" ;;
esac

echo "wait_idle"
idle="$(call wait_idle '{"timeout":600,"kinds":["export"]}')"
jq -e '.idle == true' <<<"$idle" >/dev/null || fail "export did not finish: $idle"
status="$(call export_status '{}')"
jq -e '.busy == false' <<<"$status" >/dev/null || fail "export still busy: $status"

echo "Fetching ${out#/work/} over WebDAV"
mkdir -p "$WORK/fetched"
curl -fsS --max-time 60 -u "drift:$TOKEN" -o "$WORK/fetched/out.mp4" "$DAV/${out#/work/}" \
    || fail "WebDAV fetch of ${out#/work/} failed (export_status: $status)"
probe="$(docker run --rm --entrypoint ffprobe -v "$WORK/fetched:/in:ro" "$IMAGE" \
    -v error -show_entries stream=codec_type:format=duration -of json /in/out.mp4)"
echo "$probe" | jq -c .
jq -e 'any(.streams[]; .codec_type == "video") and (.format.duration | tonumber) > 1' <<<"$probe" >/dev/null \
    || fail "exported file is not a ~2 s video: $probe"

echo "Docker smoke test passed"
