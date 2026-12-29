#!/bin/bash
# Pack the pinned, unpatched source trees into one tarball for offline builds:
#   tools/make_sources.sh out.tar.xz   (run after bootstrap.sh fetched them)
# Use with: DUSK_SOURCES=out.tar.xz ./bootstrap.sh
set -e
DUSK=$(cd "$(dirname "$0")/.." && pwd); cd "$DUSK"
. <(grep -E '^(LAV_COMMIT|FFMPEG_COMMIT|LIBBLURAY_COMMIT)=' bootstrap.sh)
OUT=$(realpath -m "$1"); W=$(mktemp -d)
git -C lavfilters archive --prefix=lavfilters/ $LAV_COMMIT | tar -x -C $W
git -C lavfilters/ffmpeg archive --prefix=lavfilters/ffmpeg/ $FFMPEG_COMMIT | tar -x -C $W
git -C lavfilters/libbluray archive --prefix=lavfilters/libbluray/ $LIBBLURAY_COMMIT | tar -x -C $W
git -C lavfilters/libbluray/contrib/libudfread archive --prefix=lavfilters/libbluray/contrib/libudfread/ HEAD | tar -x -C $W
for r in zlib ZenLib MediaInfoLib dav1d; do git -C thirdparty/src/$r archive --prefix=thirdparty/src/$r/ HEAD | tar -x -C $W; done
sed -n 's/#define FFMPEG_VERSION "\(.*\)"/\1/p' lavfilters/ffmpeg/libavutil/ffversion.h > $W/lavfilters/ffmpeg/.dusk_revision
sed -n 's/#define LAV_VERSION_BUILD //p' lavfilters/common/includes/version_rev.h > $W/lavfilters/.dusk_version_build
(cd $W && tar -cf - lavfilters thirdparty | xz -T0 -6 > "$OUT")
rm -rf $W; ls -la "$OUT"
