@echo off
echo %1\%2
DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" %1\%2 > HWRES\%1_%2.TXT
DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" %1\%2 dsound > HWRES\%1_%2_DS.TXT
