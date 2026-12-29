@echo off
set M=%3
if "%3"=="none" set M=
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\%2 %M% > %1\LAST.TXT
echo run %4 %2 %3>> %1\LOOP.TXT
if exist D:\MEMPROBE.EXE D:\MEMPROBE.EXE >> %1\LOOP.TXT
