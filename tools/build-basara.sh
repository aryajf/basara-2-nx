#!/usr/bin/env bash
# Build Sengoku Basara 2 Heroes (RBSJ08) untuk Switch, dari disc milik sendiri.
#
#   tools/build-basara.sh <disc> [opsi]
#
# <disc> adalah folder disc hasil ekstrak (berisi sys/main.dol dan files/),
# misalnya dari tools/extract-disc.ps1 atau `DolphinTool extract -g`.
# (Pembaca disc libdol-nx belum bisa mendekripsi partisi Wii terenkripsi,
# jadi image .iso diekstrak dulu dengan Dolphin.)
#
#   --nx DIR        checkout toolkit (default ~/nx, lihat tools/setup-wsl.sh)
#   --jobs N        kompilasi paralel (default 3; tiap shard butuh ~1-2 GB RAM)
#   --stage DIR     susun folder kartu SD di DIR/switch/basara2-nx/ (default: tidak)
#   --rescan        pindai ulang native (bindings.json) dengan scanner terbaru
#   --skip-translate  hanya build ulang, tanpa menerjemahkan lagi
#
# Hasil: <nx>/basara2-nx/build/basara2-nx.nro. Proyek (recomp.yml, bindings,
# native/) disalin dari switch/basara2-nx/ di repo ini; kode hasil terjemahan
# hanya ada di mesin ini dan tidak pernah di-commit.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
template="$repo/switch/basara2-nx"
DOL_SHA256=df624991eccb323613f05604032246d71b065e3d5459a20010e1920cd7f3b316

usage() { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
[ $# -ge 1 ] || usage
disc=$1; shift
NX_ROOT=$HOME/nx
jobs=3
stage=
rescan=0
translate=1
while [ $# -gt 0 ]; do
    case $1 in
        --nx) NX_ROOT=$2; shift 2 ;;
        --jobs) jobs=$2; shift 2 ;;
        --stage) stage=$2; shift 2 ;;
        --rescan) rescan=1; shift ;;
        --skip-translate) translate=0; shift ;;
        *) usage ;;
    esac
done

export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITA64=$DEVKITPRO/devkitA64
export PATH=$HOME/.dotnet:$PATH DOTNET_ROOT=$HOME/.dotnet
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
tools=$NX_ROOT/libdol-nx/tools
game=$NX_ROOT/basara2-nx

[ -x "$tools/wiinx-build" ] || { echo "toolkit tidak ada di $NX_ROOT: jalankan tools/setup-wsl.sh" >&2; exit 1; }
[ -f "$disc/sys/main.dol" ] || { echo "$disc bukan folder disc hasil ekstrak (tidak ada sys/main.dol)" >&2; exit 1; }
disc=$(cd "$disc" && pwd)

echo "== verifikasi disc"
read -r game_id revision region title < <(python3 "$tools/wiinx-read-boot" "$disc/sys/boot.bin")
[ "$game_id" = RBSJ08 ] || { echo "ini bukan Sengoku Basara 2 Heroes (RBSJ08), tapi $game_id" >&2; exit 1; }
sha=$(sha256sum "$disc/sys/main.dol" | cut -d' ' -f1)
[ "$sha" = "$DOL_SHA256" ] || { echo "main.dol berbeda dari yang diuji ($sha)" >&2; exit 1; }
echo "   $game_id rev $revision ($region), main.dol cocok"

echo "== proyek di $game"
mkdir -p "$game/native"
# Hanya file yang isinya berubah: menyalin ulang file yang sama memperbarui
# mtime dan memicu kompilasi/link ulang yang tidak perlu.
sync_file() {
    if ! cmp -s "$1" "$2"; then cp "$1" "$2"; echo "   diperbarui: ${2#$game/}"; fi
}
for f in recomp.yml game.toml bindings.json globals.json README.md .gitignore; do
    sync_file "$template/$f" "$game/$f"
done
# Nama pembuat/versi dan ikon NRO (patch 0003 libdol-nx membaca keduanya);
# icon.jpg dibuat tools/make-icon.ps1 dari cover-art.jpg dan tidak di-commit.
for f in nro.ini icon.jpg link_libraries.txt; do
    if [ -f "$template/$f" ]; then
        sync_file "$template/$f" "$game/$f"
    else
        rm -f "$game/$f"
    fi
done
# The menu font (glyphs of a Windows font for the menu's four languages) is
# made on the Windows side, through WSL interop, when its text is newer:
# tools/make-menu-font.ps1. Without it the menu shows ASCII only.
menu_text=$template/native/basara2_menu_text.inc
menu_font=$template/native/basara2_menu_font.inc
if [ -f "$menu_text" ] && { [ ! -f "$menu_font" ] || [ "$menu_text" -nt "$menu_font" ]; }; then
    if command -v powershell.exe >/dev/null 2>&1; then
        echo "== font menu (tools/make-menu-font.ps1)"
        powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(wslpath -w "$repo/tools/make-menu-font.ps1")" ||
            echo "   font menu gagal dibuat: menu hanya ASCII" >&2
    else
        echo "   tanpa powershell.exe: jalankan tools\\make-menu-font.ps1 di Windows (menu hanya ASCII)" >&2
    fi
fi
for f in "$template"/native/*.cpp "$template"/native/*.inc; do
    [ -f "$f" ] || continue
    sync_file "$f" "$game/native/$(basename "$f")"
done
# The start menu's art (v0.2.0): made by tools/make-menu-art.ps1 from the
# design images main-menu-v2.png and menu-popup.png (not committed), put into
# the NRO by native/basara2_menuart.cpp. Without them the menu is plain.
art=$template/native/basara2_menu_art.bin
if [ -f "$repo/main-menu-v2.png" ] && [ -f "$repo/menu-popup.png" ] && command -v powershell.exe >/dev/null 2>&1; then
    if [ ! -f "$art" ] || [ "$repo/main-menu-v2.png" -nt "$art" ] || [ "$repo/menu-popup.png" -nt "$art" ] ||
        [ "$repo/tools/make-menu-art.ps1" -nt "$art" ] || [ "$menu_text" -nt "$art" ]; then
        echo "== aset menu (tools/make-menu-art.ps1)"
        powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(wslpath -w "$repo/tools/make-menu-art.ps1")"
    fi
fi
if [ -f "$art" ]; then
    if ! cmp -s "$art" "$game/native/basara2_menu_art.bin"; then
        cp "$art" "$game/native/basara2_menu_art.bin"
        # (.incbin is no dependency the build sees)
        touch "$game/native/basara2_menuart.cpp"
        echo "   diperbarui: native/basara2_menu_art.bin"
    fi
    printf '#define BASARA2_MENU_ART_FILE "%s"\n' "$game/native/basara2_menu_art.bin" >"$game/native/art_path.tmp"
    sync_file "$game/native/art_path.tmp" "$game/native/basara2_menu_art_path.inc"
    rm -f "$game/native/art_path.tmp"
else
    echo "   tanpa gambar desain: menu awal polos" >&2
    rm -f "$game/native/basara2_menu_art.bin" "$game/native/basara2_menu_art_path.inc"
fi
[ "$(readlink "$game/disc" 2>/dev/null)" = "$disc" ] || ln -sfn "$disc" "$game/disc"

if [ ! -f "$game/functions.map" ]; then
    echo "== peta fungsi (wiinx-refresh-map)"
    python3 "$tools/wiinx-refresh-map" "$game"
fi

if [ "$rescan" = 1 ]; then
    echo "== pindai native"
    "$tools/wiinx-scan" scan "$game/disc/sys/main.dol" --out "$game/bindings.json"
    python3 "$tools/wiinx-find-globals" "$game" --bind --out "$game/globals.json" || true
fi
# Binding yang terbukti salah untuk game ini: signature memset di database
# libdol-nx cocok dengan string "Metrowerks Target Resident Kernel" di .init.
# Lalu binding yang dicari dan diverifikasi manual (bindings.manual.json): SDK
# 2006 game ini lebih tua dari semua signature libdol-nx, jadi fungsi init OS
# seperti __OSInterruptInit tidak ditemukan scanner (docs/STATUS.md).
python3 - "$game/bindings.json" "$template/bindings.manual.json" <<'EOF'
import json, os, sys
path, manual_path = sys.argv[1], sys.argv[2]
bindings = json.load(open(path))
changed = False
for name, address in [("memset", "0x800044C0")]:
    if bindings.get(name, "").upper() == address.upper():
        del bindings[name]
        changed = True
        print(f"   buang binding salah: {name} @ {address}")
if os.path.exists(manual_path):
    for name, address in json.load(open(manual_path)).items():
        if address is None:
            # null: a scanner binding this game must not use (its address is
            # taken by one of the game's own natives in native/).
            if bindings.pop(name, None) is not None:
                changed = True
                print(f"   binding dicabut: {name}")
            continue
        taken = [k for k, v in bindings.items() if v.upper() == address.upper() and k != name]
        for k in taken:
            del bindings[k]
            print(f"   {address}: {k} diganti {name}")
        if bindings.get(name) != address:
            bindings[name] = address
            changed = True
            print(f"   binding manual: {name} -> {address}")
if changed:
    with open(path, "w") as out:
        json.dump(bindings, out, indent=1, sort_keys=True)
        out.write("\n")
EOF
# The merged table is the project's effective one: keep the tracked copy equal
# to it, so the next sync does not put the old table back.
cmp -s "$game/bindings.json" "$template/bindings.json" || cp "$game/bindings.json" "$template/bindings.json"

if [ "$translate" = 1 ]; then
    echo "== terjemahkan PowerPC -> C++"
    "$tools/wiinx-translate" "$game" --threads 2
else
    # Tabel global (globals.json -> native/guest_globals.cpp) biasanya dibuat
    # oleh wiinx-translate; tanpa terjemahan dibuat di sini, dan hanya ditulis
    # kalau isinya berubah (supaya tidak memicu kompilasi ulang).
    tmp=$(mktemp)
    "$tools/wiinx-make-globals" "$game/globals.json" "$tmp"
    if ! cmp -s "$tmp" "$game/native/guest_globals.cpp"; then
        cp "$tmp" "$game/native/guest_globals.cpp"
        echo "   diperbarui: native/guest_globals.cpp"
    fi
    rm -f "$tmp"
fi

echo "== build NRO"
"$tools/wiinx-build" "$game" --skip-translate --jobs "$jobs"
nro=$game/build/basara2-nx.nro
[ -f "$nro" ] || { echo "tidak ada NRO" >&2; exit 1; }

if [ -n "$stage" ]; then
    # Satu folder untuk semuanya (switch_layout.h, patch 0005):
    #   sdmc:/switch/basara2-nx/{basara2-nx.nro, disc/, system/, splash.rgba, ...}
    out=$stage/switch/basara2-nx
    mkdir -p "$out/system/bootstrap"
    cp "$nro" "$out/"
    cp "$NX_ROOT/libdol-nx/data/dsp/dsp_coef.bin" "$out/system/dsp_coef.bin"
    # First-run files for a new NAND (Dolphin's shared2/wc24 set). Without them
    # the runtime stops at "Unable to initialize managed NAND: no bootstrap
    # payload found" - the Switch looks for sdmc:/switch/basara2-nx/system/bootstrap.
    cp -r "$NX_ROOT/libdol-nx/data/wii/shared2" "$out/system/bootstrap/"
    [ -f "$template/config.toml" ] && cp "$template/config.toml" "$out/"
    # The splash picture (tools/make-splash.ps1 from splashscreen.jpg): read
    # by native/basara2_splash.cpp; without it the boot text shows instead.
    [ -f "$template/splash.rgba" ] && cp "$template/splash.rgba" "$out/"
    # The stable settings profile, beside (not over) the player's own port_settings.ini
    [ -f "$template/port_settings.stable.ini" ] && cp "$template/port_settings.stable.ini" "$out/"
    # The start menu's music (main-menu.mp3 in the repo's root, not
    # committed); its pictures are inside the NRO.
    [ -f "$repo/main-menu.mp3" ] && cp "$repo/main-menu.mp3" "$out/"
    # Certificates for the start menu's update check (libcurl with mbedTLS
    # verifies GitHub against them): Mozilla's bundle as curl publishes it,
    # fetched once into the project (not committed).
    if [ ! -f "$template/cacert.pem" ]; then
        curl -fsSL -o "$template/cacert.pem" https://curl.se/ca/cacert.pem ||
            echo "   cacert.pem tidak terunduh: Update game di menu utama tidak akan jalan"
    fi
    [ -f "$template/cacert.pem" ] && cp "$template/cacert.pem" "$out/system/cacert.pem"
    echo "== kartu SD disusun di $stage (salin folder switch ke root kartu SD)"
    echo "   versi Indonesia (opsional): folder disc hasil ekstrak ISO terjemahan -> sdmc:/switch/basara2-nx/disc2/"
    if [ -f "$out/disc/sys/main.dol" ]; then
        echo "   disc/ sudah ada di sana (atau junction ke $disc)"
    else
        echo "   salin juga folder disc: $disc -> sdmc:/switch/basara2-nx/disc/"
    fi
fi
echo
echo "$nro"
