#!/usr/bin/env bash
# Fase 0: siapkan lingkungan build di WSL2 Ubuntu (atau Linux biasa).
#
#   tools/setup-wsl.sh [nx-root]          # default nx-root: ~/nx
#
# Yang dilakukan (semuanya idempoten, aman diulang):
#   1. paket apt: cmake ninja gcc python3 meson bison flex mako libicu
#      binutils-powerpc (untuk disassembly)  -> butuh root (sudo)
#   2. .NET 8 SDK ke ~/.dotnet (skrip resmi Microsoft, tanpa root)
#   3. clone toolkit nx-mod pada commit yang dipin, lalu terapkan patches/
#   4. build UAM untuk Switch (tools/build-uam.sh)
#   5. build tool host wiinx-disc
#
# devkitPro (devkitA64, libnx, deko3d, switch-mesa, switch-cmake, uam) harus
# sudah terpasang di /opt/devkitpro: https://devkitpro.org/wiki/devkitPro_pacman
#   sudo dkp-pacman -S switch-dev deko3d switch-mesa switch-libdrm_nouveau uam
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
NX_ROOT=${1:-$HOME/nx}
: "${DEVKITPRO:=/opt/devkitpro}"
export DEVKITPRO

# Commit yang dipakai dan sudah terbukti membangun basara2-nx (12 Des 2026).
LIBDOL_COMMIT=2f8b8cbd5cd0ec93225de8821594130125bf7f66
LIBWII_COMMIT=7b9e21769b4b4c85a9110fda9fc9d64fcde0071a
WIINX_COMMIT=3bf37cc66caa7e404cfda84b517988d04b48785c
AURORA_COMMIT=971ecad0f26a6e2c3d9a89e0838ac959757fd868   # aurora-wiicompiled, branch switch

say() { printf '\n== %s\n' "$*"; }

say "1/5 paket apt"
packages="git curl cmake ninja-build build-essential python3 meson bison flex python3-mako libicu-dev binutils-powerpc-linux-gnu"
missing=""
for p in $packages; do dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"; done
if [ -n "$missing" ]; then
    if [ "$(id -u)" = 0 ]; then apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq $missing
    else sudo apt-get update -qq && sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq $missing; fi
else
    echo "semua paket sudah ada"
fi

[ -f "$DEVKITPRO/cmake/Switch.cmake" ] || { echo "devkitPro tidak ditemukan di $DEVKITPRO (lihat komentar di atas)" >&2; exit 1; }
[ -f "$DEVKITPRO/libnx/lib/libdeko3d.a" ] || { echo "deko3d belum terpasang: sudo dkp-pacman -S deko3d" >&2; exit 1; }

say "2/5 .NET 8 SDK"
if ! "$HOME/.dotnet/dotnet" --list-sdks 2>/dev/null | grep -q '^8\.'; then
    curl -sSL -o /tmp/dotnet-install.sh https://dot.net/v1/dotnet-install.sh
    bash /tmp/dotnet-install.sh --channel 8.0 --install-dir "$HOME/.dotnet"
fi
"$HOME/.dotnet/dotnet" --list-sdks | grep '^8\.'

say "3/5 toolkit nx-mod di $NX_ROOT"
mkdir -p "$NX_ROOT"
checkout() {  # repo branch commit dir
    local url=https://github.com/nx-mod/$1.git dir=$NX_ROOT/$4
    [ -d "$dir/.git" ] || git clone -q -b "$2" "$url" "$dir"
    git -C "$dir" fetch -q origin "$3" 2>/dev/null || true
    if [ "$(git -C "$dir" rev-parse HEAD)" != "$3" ]; then
        if [ -n "$(git -C "$dir" status --porcelain)" ]; then
            echo "$dir punya perubahan lokal; tidak dipindah ke $3" >&2
        else
            git -C "$dir" checkout -q "$3"
        fi
    fi
    echo "$4 $(git -C "$dir" rev-parse --short HEAD)"
}
checkout libdol-nx main "$LIBDOL_COMMIT" libdol-nx
checkout libwii-nx main "$LIBWII_COMMIT" libwii-nx
checkout wii-nx main "$WIINX_COMMIT" wii-nx
checkout aurora-wiicompiled switch "$AURORA_COMMIT" aurora-wiicompiled

for patch in "$repo"/patches/libdol-nx/*.patch; do
    [ -f "$patch" ] || continue
    if git -C "$NX_ROOT/libdol-nx" apply --check "$patch" 2>/dev/null; then
        git -C "$NX_ROOT/libdol-nx" apply "$patch" && echo "patch: $(basename "$patch")"
    elif git -C "$NX_ROOT/libdol-nx" apply --reverse --check "$patch" 2>/dev/null; then
        echo "patch sudah terpasang: $(basename "$patch")"
    else
        echo "patch tidak bisa diterapkan: $(basename "$patch")" >&2; exit 1
    fi
done

say "4/5 UAM (shader compiler deko3d) untuk Switch"
if [ -f "$NX_ROOT/haloce-nx/build/switch/uam/libuam.a" ]; then
    echo "sudah ada: $NX_ROOT/haloce-nx/build/switch/uam/libuam.a"
else
    bash "$here/build-uam.sh" "$NX_ROOT"
fi

say "5/5 tool host wiinx-disc"
if [ ! -x "$NX_ROOT/libdol-nx/build-host/wiinx-disc" ]; then
    # WIINX_RUNTIME=OFF: build host hanya butuh library format + tool, bukan runtime (yang perlu Clang).
    cmake -S "$NX_ROOT/libdol-nx" -B "$NX_ROOT/libdol-nx/build-host" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DWIINX_RUNTIME=OFF >/dev/null
    cmake --build "$NX_ROOT/libdol-nx/build-host" --target wiinx-disc
fi
echo "ok: $NX_ROOT/libdol-nx/build-host/wiinx-disc"

say "selesai. Lanjut: tools/build-basara.sh <folder disc hasil ekstrak | image.iso>"
