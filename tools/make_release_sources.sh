#!/bin/bash
# The third-party sources exactly as the release binaries were built from
# them (LAV Filters, FFmpeg, libbluray, dav1d, zlib, ZenLib, MediaInfoLib,
# with Dusk's patches applied), for the GPL's corresponding source:
#   tools/make_release_sources.sh out.tar.xz
# Tracked files as they are in the working tree, plus untracked files git
# doesn't ignore (Dusk's own additions); ignored build output is left out.
# Dusk's own code is this repository.
set -e
DUSK=$(cd "$(dirname "$0")/.." && pwd); cd "$DUSK"
OUT=$(realpath -m "$1"); LIST=$(mktemp)
for r in lavfilters lavfilters/ffmpeg lavfilters/libbluray lavfilters/libbluray/contrib/libudfread thirdparty/src/dav1d; do
    [ -e "$r/.git" ] || continue
    git -C "$r" ls-files -z --cached --others --exclude-standard | while IFS= read -r -d '' f; do
        [ -f "$r/$f" ] && printf '%s\0' "$r/$f"
    done
done > "$LIST"
# zlib, ZenLib and MediaInfoLib are plain copies: everything but build output
find thirdparty/src/zlib thirdparty/src/ZenLib thirdparty/src/MediaInfoLib -type f \
    ! -name '*.o' ! -name '*.a' ! -name '*.lo' ! -name '*.obj' ! -name '*.lib' -print0 >> "$LIST"
tar --null -T "$LIST" -cf - | xz -T0 -6 > "$OUT"
rm -f "$LIST"; ls -la "$OUT"
