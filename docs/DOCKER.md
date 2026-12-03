# Docker image (headless MCP server)

`ghcr.io/cutwire-studios/drift` runs Drift with no window as an [MCP](MCP.md) server over HTTP,
so an agent can edit, render and export video on a server. It is built from the Arch package
(`docker/`, the `docker` job in `.github/workflows/package.yml`).

| Tag | What |
| --- | --- |
| `latest`, `<version>` | Stable releases |
| `nightly`, `nightly-YYYYMMDD` | Nightly builds off `main` |

The image is **linux/amd64 only**.

## What's in it

- Drift, rendering on Mesa llvmpipe through its headless EGL platform (no X server), or on a GPU
  you pass in.
- Add-ons, installed read-only in `/usr/share/drift/addons`: `fonts.essentials`,
  `stickers.harmonyos`, `onnxruntime.cpu.linux-x64`, `whisper.small`, `silero.vad`,
  `deepfilternet.v3`, `sam2.tiny`, `pdfium.linux-x64` and `llama.cpp.cpu.linux-x64`.
- Tools an agent can use next to Drift: `ffmpeg`, `imagemagick`, `sox`, `mediainfo`, `exiftool`,
  `yt-dlp`, `curl`, `aria2`, `rclone`, `jq`, `git`, `python`, `uv`, `node`/`npm`, and Noto and
  DejaVu fonts (CJK and emoji included).

## Run

```bash
docker run -d --init --name drift \
  -p 8080:8080 -p 8081:8081 \
  -v "$PWD:/work" -v drift-data:/data \
  -e DRIFT_MCP_TOKEN="$(openssl rand -hex 32)" \
  ghcr.io/cutwire-studios/drift
```

Without `DRIFT_MCP_TOKEN` a token is generated and printed once to the log (`docker logs drift`),
with a `claude mcp add` line ready to paste. `--init` gives the container a real PID 1 to reap
child processes. Arguments after the image name go to `drift`, for example a project to open
(`/work/edit.drift`) or `--gpu 1`.

| GPU | Add |
| --- | --- |
| None (default) | Nothing: llvmpipe, OpenGL 4.5 on the CPU |
| Intel / AMD | `--device /dev/dri --group-add "$(stat -c %g /dev/dri/renderD128)"` |
| NVIDIA | `--gpus all` (needs the [NVIDIA Container Toolkit](https://docs.nvidia.com/datacenter/cloud-native/container-toolkit/)) |

`docker exec drift drift --headless --list-gpus` lists the devices Drift can see. The container
reports healthy once `GET /health` returns `ok:true`, which needs OpenGL 3.3; without it, MCP
still works but render, capture and export fail.

| | |
| --- | --- |
| Port 8080 | MCP: `POST /mcp` with `Authorization: Bearer <token>`, `GET /health` |
| Port 8081 | WebDAV over `/work`, user `drift`, the token as password |
| Volume `/work` | Media, projects and exports; the working directory |
| Volume `/data` | Settings, add-ons installed at runtime, caches (`XDG_*_HOME` point here) |

The container runs as `drift` (uid 1000). If a bind-mounted `/work` belongs to another user, run
with `--user "$(id -u):$(id -g)"` and bind-mount `/data` from a directory that user owns too.

| Variable | Default | |
| --- | --- | --- |
| `DRIFT_MCP_TOKEN` | generated | Bearer token for MCP and the WebDAV password |
| `DRIFT_MCP_HOST` | `0.0.0.0` | Address MCP listens on inside the container |
| `DRIFT_FILES_URL` | `http://localhost:8081` | Base URL Drift gives agents for download links. Set it to the address agents reach port 8081 at |
| `DRIFT_WORKSPACE` | `/work` | Root for the `list_files` and `import_url` ops |

## Connect an agent

HTTP, to a running container:

```bash
claude mcp add --transport http drift http://localhost:8080/mcp \
  --header "Authorization: Bearer $TOKEN"
```

stdio, one container per session (no ports, no token; nothing but MCP on stdout):

```json
{
  "mcpServers": {
    "drift": {
      "command": "docker",
      "args": ["run", "-i", "--rm", "--init", "-v", "/path/to/media:/work",
               "ghcr.io/cutwire-studios/drift", "--mcp-stdio"]
    }
  }
}
```

## Moving files

- **The `/work` volume.** Paths an agent passes to `import_media` and `export_video` are
  container paths, so `/work/clip.mp4`.
- **WebDAV** on port 8081, for when the agent is not on the Docker host:
  `curl -u drift:$TOKEN -T clip.mp4 http://host:8081/`,
  `curl -u drift:$TOKEN -O http://host:8081/out.mp4`, or an rclone `webdav` remote.
- **`import_url`** has Drift download a URL into `/work` itself.
- **`DRIFT_FILES_URL`** is the base Drift builds download links for files in `/work` from. The
  default only works on the Docker host, so set it to the address agents reach port 8081 at
  (`-e DRIFT_FILES_URL=https://drift.example.com/files`).

## More add-ons

`list_addons` and `install_addons({ids})` work as on the desktop. Add-ons installed at runtime go
to `/data`, so keep that on a volume. To bake other add-ons into an image, build it with
`--build-arg DRIFT_ADDONS=id,id,...`.

## Security

- The token is always on. Anyone with it can read and write `/work` and run exports.
- There is no TLS. Put a reverse proxy (Caddy, nginx, Traefik) in front for anything beyond
  localhost or a trusted network, and do not publish ports 8080/8081 to the internet without it.
- `-p 127.0.0.1:8080:8080` keeps a port on the host's loopback only.

## Building locally

The image installs the Arch package, so build that first, the way the CI `arch` job does. The
PKGBUILD checks Drift out from GitHub at `_commit`, so it builds a pushed commit, not your working
tree:

```bash
mkdir -p docker/pkg
docker run --rm -v "$PWD/packaging/arch:/pkgbuild:ro" -v "$PWD/docker/pkg:/out" \
  -e _commit="$(git rev-parse HEAD)" archlinux:base-devel bash -ec '
    sed -i "/^\[options\]/a DisableSandbox" /etc/pacman.conf
    pacman -Syu --noconfirm
    useradd -m builder && echo "builder ALL=(ALL) NOPASSWD: ALL" >> /etc/sudoers
    cp /pkgbuild/PKGBUILD /home/builder/ && chown builder /home/builder/PKGBUILD
    su builder -c "cd ~ && _commit=$_commit makepkg -s --noconfirm --nocheck"
    cp /home/builder/drift-*.pkg.tar.zst /out/'
docker build -t drift docker
scripts/ci/docker-smoke.sh drift
```

`--build-arg ARCH_TAG=base-YYYYMMDD.0.NNNNNN` picks another `archlinux` base image.
