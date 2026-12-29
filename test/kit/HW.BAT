@echo off
rem HW.BAT: speed of each format on this computer, for the real-hardware
rem check (HARDWARE.TXT). Run it from the kit's folder: results in HWRES\.
if not exist DSTEST.EXE goto wrongdir
if not exist HWRES\NUL mkdir HWRES
echo Dusk Codec Pack real-hardware run> HWRES\RUN.TXT
ver >> HWRES\RUN.TXT
for %%c in (H264.MP4 XVID.AVI HEVC.MP4 VP9.WEBM AV1.MKV) do call HW1.BAT BENCH %%c
for %%c in (AV1.MKV HEVC.MP4 HEVC10.MKV VP9.WEBM OPUS.OGG AAC.M4A AC3_51.MKV DTS.MKV) do call HW1.BAT MEDIA %%c
echo Finished. Please send the HWRES folder.
goto end
:wrongdir
echo Run HW from the folder the kit was unzipped to (where DSTEST.EXE is).
:end
