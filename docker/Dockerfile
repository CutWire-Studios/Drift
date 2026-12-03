# syntax=docker/dockerfile:1
#
# Headless Drift as an MCP server. The build context is this directory with the Arch package
# built by makepkg in pkg/ (see docs/DOCKER.md):
#
#   docker build -t drift docker
#
# amd64 only: the Arch package is built for x86_64 alone (packaging/arch/PKGBUILD's aarch64
# lane is disabled in CI), and archlinux:base publishes no arm64 image.

# A dated tag so a rebuild of the same commit starts from the same base. pacman -Syu below still
# brings it up to date: Arch has no frozen repos, and the package must install against the Qt
# and FFmpeg it was built with, which are the current ones.
ARG ARCH_TAG=base-20261129.0.632636
FROM archlinux:${ARCH_TAG}

ARG VERSION=dev
# Add-on ids from the store index, installed read-only into the system root. Pass an empty
# value for an image without them.
ARG DRIFT_ADDONS=fonts.essentials,stickers.harmonyos,onnxruntime.cpu.linux-x64,whisper.small,silero.vad,deepfilternet.v3,sam2.tiny,pdfium.linux-x64,llama.cpp.cpu.linux-x64

LABEL org.opencontainers.image.title="Drift" \
      org.opencontainers.image.description="Drift video editor running headless as an MCP server over HTTP, with media tools and add-ons preinstalled" \
      org.opencontainers.image.source="https://github.com/CutWire-Studios/Drift" \
      org.opencontainers.image.documentation="https://github.com/CutWire-Studios/Drift/blob/main/docs/DOCKER.md" \
      org.opencontainers.image.licenses="GPL-3.0-or-later" \
      org.opencontainers.image.version="${VERSION}" \
      io.modelcontextprotocol.server.name="io.github.cutwire-studios/drift"

# pacman 7 downloads as the alpm user inside a Landlock and seccomp sandbox. Many container
# hosts (older kernels, rootless and user-namespaced builders) cannot set that up, and then every
# download fails. The base image only turns off the Landlock half.
RUN sed -i '/^\[options\]/a DisableSandbox' /etc/pacman.conf

# One layer, so the package cache never lands in the image. The package is bind-mounted rather
# than COPYed for the same reason. pacman -Scc --noconfirm answers its "remove ALL files from
# cache?" prompt with the default, which is no, hence the yes.
# mesa is llvmpipe for the headless EGL platform (and the Intel/AMD drivers behind
# --device /dev/dri); libglvnd is the libEGL/libGL dispatch NVIDIA's container toolkit plugs
# into. The rest are tools an agent driving Drift reaches for, and fonts for captions.
RUN --mount=type=bind,source=pkg,target=/tmp/pkg \
    pacman -Syu --noconfirm --needed \
        mesa libglvnd \
        imagemagick sox mediainfo perl-image-exiftool ffmpeg yt-dlp \
        curl aria2 rclone jq git python uv nodejs npm \
        noto-fonts noto-fonts-cjk noto-fonts-emoji ttf-dejavu \
    && pacman -U --noconfirm --needed /tmp/pkg/drift-*.pkg.tar.zst \
    && yes | pacman -Scc

# Its own layer: the add-ons change far less often than Drift itself does, but this still reruns
# whenever the package layer above does. Needs network at build time. Installing writes Drift's
# settings and caches for root, which nothing at runtime reads.
RUN if [ -n "$DRIFT_ADDONS" ]; then \
        drift --headless --install-addons "$DRIFT_ADDONS" --addons-root /usr/share/drift/addons \
        && rm -rf /root/.config /root/.local /root/.cache; \
    fi

RUN groupadd -g 1000 drift \
    && useradd -u 1000 -g 1000 -m -s /bin/bash drift \
    && install -d -o drift -g drift /work /data /data/config /data/share /data/cache

COPY --chmod=0755 entrypoint.sh /usr/local/bin/drift-entrypoint
COPY --chmod=0755 healthcheck.sh /usr/local/bin/drift-healthcheck

# archlinux:base generates no locales; C.UTF-8 is built into glibc, and without it Qt falls back
# to ASCII file names.
# NVIDIA_DRIVER_CAPABILITIES: the toolkit's default (compute,utility) does not mount the EGL and
# GL libraries, so --gpus all alone would leave Drift on llvmpipe.
ENV LANG=C.UTF-8 \
    DRIFT_WORKSPACE=/work \
    DRIFT_FILES_URL=http://localhost:8081 \
    XDG_CONFIG_HOME=/data/config \
    XDG_DATA_HOME=/data/share \
    XDG_CACHE_HOME=/data/cache \
    XDG_RUNTIME_DIR=/tmp/drift-run \
    NVIDIA_DRIVER_CAPABILITIES=graphics,video,compute,utility

USER drift
WORKDIR /work
VOLUME ["/work", "/data"]
# 8080: MCP over HTTP. 8081: WebDAV over /work.
EXPOSE 8080 8081

HEALTHCHECK --interval=30s --timeout=10s --start-period=30s --retries=3 \
    CMD ["/usr/local/bin/drift-healthcheck"]

ENTRYPOINT ["/usr/local/bin/drift-entrypoint"]
