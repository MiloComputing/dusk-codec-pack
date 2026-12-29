@echo off
echo run %2 HEVCOPUS>> %1\STRESSD.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\HEVCOPUS.MKV dsound > %1\LAST.TXT
type %1\LAST.TXT | find "run 0x">> %1\STRESSD.TXT
echo run %2 HEVC10>> %1\STRESSD.TXT
D:\DSTEST.EXE "C:\Program Files\Dusk Codec Pack\Filters" D:\MEDIA\HEVC10.MKV dsound > %1\LAST.TXT
type %1\LAST.TXT | find "run 0x">> %1\STRESSD.TXT
