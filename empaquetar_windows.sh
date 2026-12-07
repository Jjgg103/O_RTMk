#!/usr/bin/env bash
# Paquete de O_RTMk para Windows (64 bits): interfaz + motor + modelos en un .zip.
# Necesita: g++-mingw-w64-x86-64-win32, cmake, dotnet 8, zip. Usa lo que hay en el último commit (git archive)
# para modelos/ y docs/, así que hay que hacer commit antes de empaquetar.
# Uso: ./empaquetar_windows.sh [salida.zip]   (por defecto ../O_RTMk_windows.zip)
set -euo pipefail
RAIZ="$(cd "$(dirname "$0")" && pwd)"
SALIDA="$(realpath -m "${1:-$RAIZ/../O_RTMk_windows.zip}")"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
P="$TMP/O_RTMk"

echo "== motor (MinGW) =="
cmake -S "$RAIZ/engine" -B "$RAIZ/engine/cmake-build-win" -DCMAKE_TOOLCHAIN_FILE="$RAIZ/engine/cmake/mingw-w64.cmake" \
      -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build "$RAIZ/engine/cmake-build-win" -j"$(nproc)" --target ortmk

echo "== interfaz (win-x64, un solo archivo con .NET dentro) =="
dotnet publish "$RAIZ/interfaz/ORTMk.App/ORTMk.App.csproj" -c Release -r win-x64 --self-contained true \
       -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o "$TMP/app" | tail -1

echo "== paquete =="
mkdir -p "$P/engine/cmake-build-release"
git -C "$RAIZ" archive HEAD modelos docs README.md | tar -x -C "$P"
cp "$TMP/app/ORTMk.exe" "$P/"
cp "$RAIZ/engine/cmake-build-win/ortmk.exe" "$P/engine/cmake-build-release/"  # la interfaz lo busca ahí
cp "$RAIZ/interfaz/windows/"* "$P/"
rm -f "$SALIDA"
(cd "$TMP" && zip -qr9 "$SALIDA" O_RTMk)
ls -l "$SALIDA"
