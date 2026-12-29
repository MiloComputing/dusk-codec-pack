@echo off
echo %2> D:\STEP.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\BENCH\%2 > %1\Y_%2.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\BENCH\%2 rgb > %1\R_%2.TXT
