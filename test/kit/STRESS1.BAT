@echo off
echo run %2 AV1>> %1\STRESS.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\AV1.MKV > %1\LAST.TXT
type %1\LAST.TXT | find "RESULT">> %1\STRESS.TXT
echo run %2 VP9>> %1\STRESS.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\VP9.WEBM > %1\LAST.TXT
type %1\LAST.TXT | find "RESULT">> %1\STRESS.TXT
