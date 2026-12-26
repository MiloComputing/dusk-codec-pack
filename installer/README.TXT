Dusk Codec Pack for Windows 98 and Windows Me
=============================================

Dusk Codec Pack lets Windows Media Player and other DirectShow players on
Windows 98 and Windows Me play current audio and video formats:

  Video: AV1, HEVC (H.265), VP9, H.264, VP8, MPEG-4 (DivX, Xvid), MPEG-1/2,
         VC-1, WMV, Theora, ProRes, and many more
  Audio: Opus, AAC, FLAC, Vorbis, AC-3, E-AC-3, DTS, TrueHD, MP3, ALAC,
         WMA, and many more
  Files: Matroska (.mkv, .mka), WebM, MP4, MOV, AVI, MPEG-TS, Ogg, FLV,
         Blu-ray folders, and many more

It contains three DirectShow filters, built from LAV Filters 0.83 and
FFmpeg 9.1:

  Dusk Splitter   opens the files
  Dusk Video      decodes video in software
  Dusk Audio      decodes audio

Requirements
------------

- Windows 98, Windows 98 SE or Windows Me. KernelEx is not needed.
- DirectX 9.0c (for DirectShow).
- A Pentium III, Athlon or newer processor (SSE). Faster processors use
  their SSE2, SSSE3 and SSE4 code paths automatically.
- Windows Media Player 6.4 or later, or another DirectShow player.

What to expect
--------------

All decoding is done by the processor; Windows 9x has no hardware video
decoding API. Formats such as AV1 and HEVC are very demanding: on a
processor of the Windows Me era expect smooth playback only at low
resolutions. MPEG-4, H.264 at standard definition, and all audio formats
are far lighter.

Settings
--------

Start > Programs > Dusk Codec Pack > Dusk Tweak shows the filters'
status and versions, opens each filter's settings, and has:
- "Leave to Windows' own filters": WAV, MP3 and MPEG-1 files are played
  by Windows' own filters by default. Untick to let Dusk play them too.
- "Open with Dusk Player": makes .mkv, .webm, .mp4 and other types open in
  Dusk Player when double-clicked ("Undo" restores the previous ones).
- "Reset all Dusk settings" and "Find broken DirectShow filters".

Dusk Player (Start menu) plays files through Dusk's filters. Its menus,
keys and toolbar buttons come from Media Player Classic - Home Cinema:
Space play/pause, Ctrl+Up/Down speed, Left/Right seek 5 s,
Up/Down volume, Alt+Enter full screen, Page Up/Down previous/next file in
the folder, Ctrl+G go to a time, A next audio track, Shift+F10 Dusk Info.
Right-click the picture for the Play menu; Play > Filters opens the
settings of every filter in use. It draws the picture with GDI, not
DirectDraw.

Dusk Info (Start menu, or right-click any file > Dusk Info) shows what is
inside a media file: container, streams, codecs, bit rates, languages.
View > Full details shows everything; File > Save as text saves it.

Uninstalling
------------

Use Add/Remove Programs in the Control Panel.
