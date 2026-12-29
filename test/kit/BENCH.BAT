@echo off
rem BENCH.BAT fixed for command.com: redirection inside FOR is not expanded,
rem so each clip goes through a CALL.
if "%1"=="" goto usage
for %%c in (H264.MP4 XVID.AVI HEVC.MP4 VP9.WEBM AV1.MKV) do call D:\BENCH1.BAT %1 %%c
goto end
:usage
echo Usage: BENCH outputdir
:end
