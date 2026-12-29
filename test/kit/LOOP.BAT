@echo off
rem LOOP <outdir> <clip> <mode>: 40 DSTEST runs on one clip in one mode
rem (mode: loadonly, dsound, or none for the counting sinks).
if "%3"=="" goto usage
for %%n in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40) do call D:\LOOP1.BAT %1 %2 %3 %%n
echo done>> %1\LOOP.TXT
goto end
:usage
echo Usage: LOOP outputdir clip mode
:end
