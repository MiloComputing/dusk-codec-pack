@echo off
rem ABLOOP with the 100-graph FOR split in two (command.com line limit).
rem Same warm-up and same ABLOOP1.BAT; runs are labelled 00..99 (graph = label + 1).
if "%1"=="" goto end
D:\GPROBE.EXE D:\FMT\CTRL48.WAV full > NUL
for %%t in (0 1 2 3 4 5 6 7 8 9) do call D:\ABLOOPT.BAT %1 %%t
echo done>> %1\AB.TXT
:end
