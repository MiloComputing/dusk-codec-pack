#!/bin/sh
# Subtitle test clips (roadmap step 2): a 20 s H.264 picture with the time
# burned in at the top left, so a shot shows whether each line is on time.
#   SUBS/SUBTEST.MKV  H.264 + ASS (default track, styles: italic, bold,
#                     \an8 top line, two lines) + SRT (second track)
#   SUBS/EXT.MP4      the same picture, with EXT.SRT next to it
#   SUBS/EXTASS.MP4   the same picture, with EXTASS.ASS next to it
#   SUBS/MOVTEXT.MP4  the same picture with an MP4 text track (tx3g)
#   tools/make_subs.sh [media dir]   (default test/kitmedia; writes SUBS/)
set -e
M=${1:-test/kitmedia}; O=$M/SUBS; mkdir -p $O
T=$(mktemp -d)
FONT=${FONT:-/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf}
F="ffmpeg -v error -y"
$F -f lavfi -i "smptebars=size=512x288:rate=25:duration=20" \
   -vf "drawtext=fontfile=$FONT:text='%{pts\:hms}':fontsize=26:fontcolor=white:box=1:boxcolor=black@0.8:x=8:y=8" \
   -c:v libx264 -profile:v main -preset veryfast -crf 26 -g 25 -pix_fmt yuv420p $T/v.mp4
cat > $T/t.ass <<'ASS'
[Script Info]
ScriptType: v4.00+
PlayResX: 512
PlayResY: 288

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,0,1,2,1,2,10,10,12,1
Style: Top,Arial,18,&H0000FFFF,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,0,1,2,0,8,10,10,44,1
Style: Big,Times New Roman,26,&H0080FF80,&H000000FF,&H00400000,&H80000000,1,0,0,0,100,100,0,0,1,3,1,2,10,10,12,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:01.00,0:00:04.00,Default,,0,0,0,,ASS 1: 1.0 to 4.0 s
Dialogue: 0,0:00:05.00,0:00:08.00,Default,,0,0,0,,{\i1}ASS 2: 5.0 to 8.0 s, italic{\i0}
Dialogue: 0,0:00:05.00,0:00:08.00,Top,,0,0,0,,ASS top: 5.0 to 8.0 s (yellow, top)
Dialogue: 0,0:00:09.00,0:00:12.00,Default,,0,0,0,,ASS 3: 9.0 to 12.0 s\Nsecond line
Dialogue: 0,0:00:13.00,0:00:16.00,Big,,0,0,0,,ASS 4: 13.0 to 16.0 s, bold green
Dialogue: 0,0:00:17.00,0:00:19.50,Default,,0,0,0,,{\an9}ASS 5: 17.0 to 19.5 s, top right
ASS
printf '1\r\n00:00:02,000 --> 00:00:05,000\r\nSRT 1: 2.0 to 5.0 s\r\n\r\n2\r\n00:00:06,000 --> 00:00:09,000\r\n<i>SRT 2: 6.0 to 9.0 s, italic</i>\r\n\r\n3\r\n00:00:10,000 --> 00:00:13,000\r\nSRT 3: 10.0 to 13.0 s\r\nline two\r\n\r\n4\r\n00:00:14,000 --> 00:00:18,000\r\n<b>SRT 4: 14.0 to 18.0 s, bold</b>\r\n\r\n' > $T/t.srt
printf '1\r\n00:00:03,000 --> 00:00:06,000\r\nMKV SRT 1: 3.0 to 6.0 s\r\n\r\n2\r\n00:00:11,000 --> 00:00:15,000\r\nMKV SRT 2: 11.0 to 15.0 s\r\n\r\n' > $T/m.srt
$F -i $T/v.mp4 -i $T/t.ass -i $T/m.srt -map 0:v -map 1 -map 2 -c:v copy -c:s:0 ass -c:s:1 srt \
   -metadata:s:s:0 language=eng -metadata:s:s:0 title="ASS styles" -metadata:s:s:1 language=eng -metadata:s:s:1 title="SRT" \
   -disposition:s:0 default -disposition:s:1 0 $O/SUBTEST.MKV
$F -i $T/v.mp4 -i $T/m.srt -map 0:v -map 1 -c:v copy -c:s mov_text -metadata:s:s:0 language=eng \
   -disposition:s:0 default $O/MOVTEXT.MP4
cp $T/v.mp4 $O/EXT.MP4; cp $T/t.srt $O/EXT.SRT
cp $T/v.mp4 $O/EXTASS.MP4; cp $T/t.ass $O/EXTASS.ASS
rm -rf $T
ls -la $O
