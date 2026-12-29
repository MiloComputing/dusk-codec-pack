#!/bin/bash
# Assemble the Windows Me VM test kit for the current VERSION:
#   tools/make_testkit.sh [media dir]   (default: test/kitmedia, not in git)
# Needs: build/dist/dusk-codec-pack-<ver>-setup.exe, make -C test.
# Writes build/testkit-<ver>/ and build/dist/dusk-testkit-<ver>.zip.
# Edit test/kit/TESTING.TXT first: a new run section on top, steps for this kit.
set -e
DUSK=$(cd "$(dirname "$0")/.." && pwd); cd "$DUSK"
VER=$(cat VERSION); MEDIA=${1:-test/kitmedia}; K=build/testkit-$VER
make -C test >/dev/null
rm -rf $K; mkdir -p $K
cp build/dist/dusk-codec-pack-$VER-setup.exe $K/SETUP.EXE
cp build/testtools/*.EXE $K/
cp test/fprobe.c test/gprobe.cpp test/wmprun.c $K/
for f in test/kit/*.BAT test/kit/TESTING.TXT test/kit/HARDWARE.TXT; do sed 's/\r*$/\r/' $f > $K/$(basename $f); done
for d in MEDIA BENCH FMT FMT2 CTRL SHOW SUBS; do [ -d $MEDIA/$d ] && cp -r $MEDIA/$d $K/; done
# the newer formats run with the rest of MEDIA (roadmap step 3)
if [ -d $MEDIA/FMT2 ]; then cp $MEDIA/FMT2/* $K/MEDIA/; fi
for f in $MEDIA/*.M3U $MEDIA/*.PLS; do if [ -f "$f" ]; then cp "$f" $K/; fi; done
python3 compat/me_imports.py $K
(cd build && rm -f dist/dusk-testkit-$VER.zip && cd testkit-$VER && zip -qr -9 ../dist/dusk-testkit-$VER.zip .)
ls -la build/dist/dusk-testkit-$VER.zip
