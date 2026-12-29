@echo off
echo run %2>> %1\AB.TXT
D:\GPROBE.EXE D:\FMT\CTRL48.WAV full > %1\LAST.TXT
type %1\LAST.TXT | find "WaitForCompletion">> %1\AB.TXT
