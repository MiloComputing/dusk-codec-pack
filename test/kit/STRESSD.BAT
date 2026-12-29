@echo off
rem Audio stress: 20 x (DSTEST dsound on HEVCOPUS.MKV, HEVC10.MKV) on one boot.
rem Real DirectSound Renderer, real-time clock, graph torn down each run.
rem Usage: STRESSD <output dir>. Progress in <output dir>\STRESSD.TXT.
if "%1"=="" goto usage
rem Warm-up to NUL: the first DirectSound user of a boot starts DDHELP.EXE,
rem which inherits (and keeps) that process's redirected stdout.
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\HEVC10.MKV dsound > NUL
for %%n in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20) do call D:\STRESSD1.BAT %1 %%n
echo done>> %1\STRESSD.TXT
goto end
:usage
echo Usage: STRESSD outputdir
:end
