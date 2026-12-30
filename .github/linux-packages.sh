#!/bin/bash
# What building Aerion needs on Ubuntu/Debian or Fedora. Used by the GitHub
# workflows; works on your own computer too:  bash .github/linux-packages.sh
set -euo pipefail
as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }

if command -v apt-get > /dev/null; then
  as_root apt-get update -q
  as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
    build-essential cmake ninja-build git pkg-config python3 rpm file curl ca-certificates xvfb xauth openbox procps \
    libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev libcurl4-openssl-dev \
    libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev \
    libgl1-mesa-dev libsecret-tools fonts-dejavu-core
elif command -v dnf > /dev/null; then
  as_root dnf install -y -q \
    gcc-c++ cmake ninja-build git pkgconf-pkg-config python3 rpm-build file curl xorg-x11-server-Xvfb xorg-x11-xauth openbox procps-ng \
    alsa-lib-devel jack-audio-connection-kit-devel freetype-devel fontconfig-devel libcurl-devel \
    libX11-devel libXcomposite-devel libXcursor-devel libXext-devel libXinerama-devel libXrandr-devel libXrender-devel \
    mesa-libGL-devel libsecret dejavu-sans-fonts dejavu-sans-mono-fonts
else
  echo "Only Ubuntu, Debian and Fedora are known here." >&2; exit 1
fi
