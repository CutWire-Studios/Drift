#!/bin/sh
# HEALTHCHECK for the image. /health answers 503 when Drift has no OpenGL 3.3 context, so an
# unhealthy container is one that cannot render or export, not only one that is down.
set -eu

# A --mcp-stdio container serves no HTTP at all, and marking it unhealthy forever would only
# make orchestrators restart a working server. PID 1 is the entrypoint (now exec'd into drift)
# or, with --init, docker-init; both carry the container's arguments.
case " $(tr '\0' ' ' </proc/1/cmdline) " in
    *" --mcp-stdio "*) exit 0 ;;
esac

exec curl -fsS -o /dev/null --max-time 5 http://127.0.0.1:8080/health
