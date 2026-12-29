#!/bin/sh
# Small clips for formats the VM runs had never covered (handoff section 8):
# Theora+Vorbis, Vorbis, AC-3 (stereo and 5.1), E-AC-3, DTS core, ALAC.
# The Theora picture is FMT/VP9MP3.MKV's test pattern, so waitframe.py's red
# bar check works on it. FFmpeg has no VC-1 encoder; VC-1 stays untested.
#   tools/make_fmt2.sh [media dir]   (default test/kitmedia; writes FMT2/)
set -e
M=${1:-test/kitmedia}; O=$M/FMT2; mkdir -p $O
F="ffmpeg -v error -y"
SINE="-f lavfi -i sine=frequency=440:sample_rate=48000:duration=8"
$F -i $M/FMT/VP9MP3.MKV $SINE -map 0:v -map 1:a -c:v libtheora -q:v 6 -c:a libvorbis -q:a 3 -ac 2 -shortest $O/THEORA.OGV
$F $SINE -c:a libvorbis -q:a 3 -ac 2 $O/VORBIS.OGG
$F $SINE -c:a ac3 -b:a 192k -ac 2 $O/AC3.MKV
$F -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=8" -af "pan=5.1|FL=c0|FR=c0|FC=c0|LFE=0*c0|BL=c0|BR=c0" -c:a ac3 -b:a 384k $O/AC3_51.MKV
$F $SINE -c:a eac3 -b:a 192k -ac 2 $O/EAC3.MKV
$F $SINE -c:a dca -strict -2 -b:a 768k -ac 2 $O/DTS.MKV
$F $SINE -c:a alac -ac 2 $O/ALAC.M4A
ls -la $O

# the kit's test playlist (run 35): absolute, relative and same-drive entries
printf '#EXTM3U\r\nC:\\SHOW\\DUSK_H264.MP4\r\nFMT\\VP9MP3.MKV\r\nD:\\FMT2\\AC3.MKV\r\n' > $M/TEST.M3U
