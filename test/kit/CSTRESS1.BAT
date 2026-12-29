@echo off
echo run %2 WAV48>> %1\CSTRESS.TXT
D:\GPROBE.EXE D:\CTRL\CTRL48.WAV full > %1\LAST.TXT
type %1\LAST.TXT | find "WaitForCompletion">> %1\CSTRESS.TXT
echo run %2 MPG>> %1\CSTRESS.TXT
D:\GPROBE.EXE D:\CTRL\CTRL.MPG full > %1\LAST.TXT
type %1\LAST.TXT | find "WaitForCompletion">> %1\CSTRESS.TXT
