#!/bin/bash
# Stage the built filters and FFmpeg DLLs, then build the setup program and a zip.
#   make-installer.sh <outdir> [unicows.dll]   (default: thirdparty/redist/unicows.dll)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
DUSK=$(cd "$HERE/.." && pwd)
OUT=$1; UNICOWS=$2
[ -n "$OUT" ] || { echo "usage: $0 <outdir> [unicows.dll]"; exit 1; }
# Microsoft Layer for Unicode (redistributable, as in Darkside's release):
# the filters need it on 9x. Default: thirdparty/redist/unicows.dll.
[ -z "$UNICOWS" ] && [ -f "$DUSK/thirdparty/redist/unicows.dll" ] && UNICOWS="$DUSK/thirdparty/redist/unicows.dll"
[ -n "$UNICOWS" ] || echo "warning: no unicows.dll; setup will not install it"
VER=$(cat "$DUSK/VERSION")
W=$(mktemp -d); S="$W/dusk-codec-pack"
mkdir -p "$S/filters" "$S/system"
cp "$DUSK"/build/filters/LAV{Splitter,Audio,Video}.ax "$S/filters/"
cp "$DUSK"/lavfilters/ffmpeg/lib*/*-lav-*.dll "$S/system/"
i686-w64-mingw32-strip --strip-debug "$S"/filters/*.ax "$S"/system/*.dll
# fixed, non-overlapping bases: no load-time relocation on 9x
python3 "$DUSK/tools/rebase.py" "$S" > /dev/null
python3 "$DUSK/compat/me_imports.py" "$S" | tee "$W/imports.txt"
[ -s "$W/imports.txt" ] && { echo "imports Windows Me lacks: see above"; exit 1; }
cp "$DUSK/build/DUSKTWK.EXE" "$S/DUSKTWK.EXE"
cp "$DUSK/build/DUSKINFO.EXE" "$S/DUSKINFO.EXE"
cp "$DUSK/build/DPLAYER.EXE" "$S/DPLAYER.EXE"
sed 's/$/\r/' "$HERE/README.TXT" > "$S/README.TXT"
sed 's/$/\r/' "$HERE/DPLAYER.TXT" > "$S/DPLAYER.TXT"
{ cat "$HERE/license-header.txt"; echo; cat "$DUSK/lavfilters/ffmpeg/COPYING.GPLv3"; } | sed 's/$/\r/' > "$S/LICENSE.TXT"
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
ARGS=(-V2 -DSRCDIR="$S" -DVERSION="$VER" -DOUTFILE="$OUT/dusk-codec-pack-$VER-setup.exe")
[ -n "$UNICOWS" ] && ARGS+=(-DUNICOWS="$(cd "$(dirname "$UNICOWS")" && pwd)/$(basename "$UNICOWS")")
makensis "${ARGS[@]}" "$HERE/dusk-codec-pack.nsi"
[ -n "$UNICOWS" ] && cp "$UNICOWS" "$S/unicows.dll"
(cd "$W" && rm -f "$OUT/dusk-codec-pack-$VER.zip" && zip -qr -9 "$OUT/dusk-codec-pack-$VER.zip" dusk-codec-pack)
rm -rf "$W"
ls -la "$OUT"
