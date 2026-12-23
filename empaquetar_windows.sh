#!/usr/bin/env bash
# Paquete de O_RTMk para Windows (64 bits): interfaz + motor + modelos en un .zip.
# Necesita: g++-mingw-w64-x86-64-win32, cmake, dotnet 8, zip. Usa lo que hay en el último commit (git archive)
# para modelos/ y docs/, así que hay que hacer commit antes de empaquetar.
# El video de Montaje («Animation») necesita las DLL de FFmpeg 8.1 (compilación LGPL de BtbN; se descargan una vez a
# ~/.cache/ortmk) y los MP4 de ../O_RTMk_videos (docs/video/generar.py), que van a videos/ si existen.
# Uso: ./empaquetar_windows.sh [salida.zip]   (por defecto ../O_RTMk_windows.zip)
#      ORTMK_SIN_VIDEOS=1 ./empaquetar_windows.sh   → sin los MP4 (el paquete pasa de ~330 MB a ~90 MB)
set -euo pipefail
RAIZ="$(cd "$(dirname "$0")" && pwd)"
SALIDA="$(realpath -m "${1:-$RAIZ/../O_RTMk_windows.zip}")"
# Carpeta de trabajo en disco, no en /tmp: en este equipo /tmp está en la RAM (tmpfs) y el paquete, con los videos,
# ocupa cientos de MB. Compilación con pocos procesos (HILOS, 4 por defecto) para no agotar la memoria.
mkdir -p "$HOME/.cache/ortmk"
TMP="$(mktemp -d "$HOME/.cache/ortmk/empaquetar.XXXXXX")"
HILOS="${HILOS:-4}"
trap 'rm -rf "$TMP"' EXIT
P="$TMP/O_RTMk"

echo "== motor (MinGW) =="
cmake -S "$RAIZ/engine" -B "$RAIZ/engine/cmake-build-win" -DCMAKE_TOOLCHAIN_FILE="$RAIZ/engine/cmake/mingw-w64.cmake" \
      -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build "$RAIZ/engine/cmake-build-win" -j"$HILOS" --target ortmk

echo "== interfaz (win-x64, un solo archivo con .NET dentro) =="
dotnet publish "$RAIZ/interfaz/ORTMk.App/ORTMk.App.csproj" -c Release -r win-x64 --self-contained true \
       -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -m:1 -nodeReuse:false -o "$TMP/app" | tail -1
dotnet build-server shutdown > /dev/null 2>&1 || true

echo "== FFmpeg 8.1 (win64, LGPL) =="
CACHE="$HOME/.cache/ortmk"
FFZIP="$CACHE/ffmpeg-win64-8.1.zip"
if [ ! -f "$FFZIP" ]; then
    mkdir -p "$CACHE"
    curl -fL -o "$FFZIP" \
        https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip
fi
unzip -q -o "$FFZIP" -d "$TMP/ff"

echo "== paquete =="
mkdir -p "$P/engine/cmake-build-release"
git -C "$RAIZ" archive HEAD modelos docs README.md LICENSE AVISOS_TERCEROS.md | tar -x -C "$P"
cp "$TMP/app/ORTMk.exe" "$P/"
cp "$RAIZ/engine/cmake-build-win/ortmk.exe" "$P/engine/cmake-build-release/"  # la interfaz lo busca ahí
cp "$RAIZ/interfaz/windows/"* "$P/"
# Solo las bibliotecas que usa la interfaz (sin avdevice ni avfilter), con su licencia.
mkdir -p "$P/ffmpeg"
for d in avcodec-62 avformat-62 avutil-60 swscale-9 swresample-6; do cp "$TMP"/ff/*/bin/$d.dll "$P/ffmpeg/"; done
cp "$TMP"/ff/*/LICENSE.txt "$P/ffmpeg/LICENSE_FFmpeg.txt"
VIDEOS="$RAIZ/../O_RTMk_videos"
if [ -z "${ORTMK_SIN_VIDEOS:-}" ] && ls "$VIDEOS"/*.mp4 > /dev/null 2>&1; then
    mkdir -p "$P/videos"
    cp "$VIDEOS"/*.mp4 "$P/videos/"
else
    echo "(sin videos: el botón «Animation» de Montaje quedará desactivado)"
fi
mkdir -p "$(dirname "$SALIDA")"
rm -f "$SALIDA"
(cd "$TMP" && zip -qr9 "$SALIDA" O_RTMk)
ls -l "$SALIDA"
