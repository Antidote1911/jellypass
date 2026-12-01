#!/usr/bin/env bash
# Compilation de JellyPass.
#
#   ./build.sh            compile en Release dans build/
#   ./build.sh debug      compile en Debug
#   ./build.sh clean      supprime build/ puis recompile (Release)
#   ./build.sh run        compile puis lance l'application
#   ./build.sh install    compile puis installe dans ~/.local/bin
set -euo pipefail

cd "$(dirname "$(readlink -f "$0")")"

BUILD_DIR=build
BUILD_TYPE=Release
RUN=0
INSTALL=0

for arg in "$@"; do
    case "$arg" in
        debug)   BUILD_TYPE=Debug ;;
        release) BUILD_TYPE=Release ;;
        clean)   rm -rf "$BUILD_DIR" ;;
        run)     RUN=1 ;;
        install) INSTALL=1 ;;
        -h|--help)
            sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *)
            echo "Option inconnue : $arg (voir ./build.sh --help)" >&2
            exit 1 ;;
    esac
done

# Vérification des dépendances
missing=()
command -v cmake >/dev/null || missing+=(cmake)
command -v pkg-config >/dev/null || missing+=(pkgconf)
pkg-config --exists Qt6Widgets Qt6Network Qt6DBus 2>/dev/null || missing+=(qt6-base)
pkg-config --exists Qt6Svg 2>/dev/null || missing+=(qt6-svg)
pkg-config --exists botan-3 2>/dev/null || missing+=(botan)
if ((${#missing[@]})); then
    echo "Dépendances manquantes : ${missing[*]}" >&2
    echo "  sudo pacman -S --needed ${missing[*]}" >&2
    exit 1
fi

# Générateur Ninja si le binaire existe (pas seulement un alias du shell)
GENERATOR=()
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]] && [[ -x "$(type -P ninja 2>/dev/null)" ]]; then
    GENERATOR=(-G Ninja)
fi

echo "==> Configuration ($BUILD_TYPE)"
cmake -S . -B "$BUILD_DIR" "${GENERATOR[@]}" \
      -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
      -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
      -DCMAKE_INSTALL_PREFIX="$HOME/.local"

echo "==> Compilation"
cmake --build "$BUILD_DIR" -j"$(nproc)"

ln -sf "$BUILD_DIR/compile_commands.json" compile_commands.json

if ((INSTALL)); then
    echo "==> Installation dans ~/.local/bin"
    cmake --install "$BUILD_DIR"
fi

echo "==> OK : $BUILD_DIR/jellypass"

if ((RUN)); then
    exec "./$BUILD_DIR/jellypass"
fi
