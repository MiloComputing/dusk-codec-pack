@echo off
rem Stress: 40 DSTEST runs in a row on one boot (each a new process),
rem alternating AV1 and VP9 (dav1d and FFmpeg threads, Opus audio).
rem Usage: STRESS <output dir>. Progress goes to <output dir>\STRESS.TXT.
if "%1"=="" goto usage
for %%n in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40) do call D:\STRESS1.BAT %1 %%n
echo done>> %1\STRESS.TXT
goto end
:usage
echo Usage: STRESS outputdir
:end
