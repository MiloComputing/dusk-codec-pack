@echo off
rem Control DirectSound stress without Dusk: 20 x (GPROBE full CTRL48.WAV,
rem GPROBE full CTRL.MPG), each played to the end and torn down.
rem Run on an image WITHOUT Dusk installed. Usage: CSTRESS <output dir>.
if "%1"=="" goto usage
D:\GPROBE.EXE D:\CTRL\CTRL48.WAV full > NUL
for %%n in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20) do call D:\CSTRESS1.BAT %1 %%n
echo done>> %1\CSTRESS.TXT
goto end
:usage
echo Usage: CSTRESS outputdir
:end
