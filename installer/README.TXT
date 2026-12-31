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
- File types: "Choose players" picks, type by type, which player opens
  .mkv, .webm, .mp4 and the other types on a double-click: Dusk Player,
  Windows Media Player or Media Player 6.4 (those the computer has), or
  the program the type had before. "Restore all" puts every type back.
  Setup asks the same on its File types page, and Dusk Player's
  Options > Formats has the same list.
- "Reset all Dusk settings" and "Find broken DirectShow filters".

Dusk Player
-----------

Dusk Player (Start menu) plays files through Dusk's filters. Its menus,
keys and toolbar buttons come from Media Player Classic - Home Cinema:
Space play/pause, Left/Right seek 5 s, Ctrl+Up/Down speed, Up/Down
volume, Alt+Enter full screen, Page Up/Down previous/next chapter or file, Ctrl+G go
to a time, A next audio track, S next subtitle track, Ctrl+7 playlist,
O options, Shift+F10 Dusk Info. Right-click the picture for the main
commands. Help > Dusk Player Help (DPLAYER.TXT) lists everything.

- Playlist bar (Ctrl+7) for .m3u and .pls playlists and whole folders;
  the next file plays at the end of one.
- Favorites, with the position; and the place you stopped in the last 20
  files.
- Subtitles: SRT and ASS/SSA files next to the video, and subtitle tracks
  inside Matroska and MP4 files, with their fonts, colours and placement.
- Chapters of Matroska and MP4 files: marks on the seek bar, Navigate >
  Chapters, Page Up/Down.
- A-B repeat ([ and ]), audio delay (Num + / Num -), colour controls
  (View > Color Controls), Save Image (Alt+I, or F5 straight to My
  Pictures) as JPEG, PNG or BMP.
- DVDs (File > Open DVD, Ctrl+D): menus by keyboard, chapters, audio and
  subtitle languages.
- Options (O): one player for every file, file types, keys, volume,
  zoom, sound device.
- It draws the picture with GDI, never DirectDraw.

Dusk Info
---------

Dusk Info (Start menu, or right-click any file or folder > Dusk Info)
shows what is inside media files: container, streams, codecs, bit rates,
languages. File > Open Folder reads every media file in a folder and the
folders under it. View > Full details shows everything; File > Save as
text saves it.

Known limits
------------

- Subtitle lines inside a Matroska or MP4 file that began before the place
  you seek to appear from the next line on, the first time through.
- MP4 text subtitles are not chosen by themselves: pick them in Play >
  Subtitle Track (or press S).
- ASS subtitles: animations, karaoke, rotation and drawings are not shown;
  bold and italic apply to a whole line.
- DVDs: menu buttons are chosen with the keyboard, not the mouse.
  Copy-protected (CSS) discs do not play. Jumping into the middle of a
  title (a menu's chapter button, a chapter, seeking) has frozen the
  picture in testing on a slow emulator; please report how it behaves on
  a real computer.
- Windows Media Player 7 opens one copy at a time; a file opened a few
  seconds after closing the last one can be lost. This happens without
  Dusk too.

Credits
-------

Dusk Codec Pack is (C) 2026 Milo Software, under the GNU General Public
License version 3 or later (LICENSE.TXT). It is built from:

- LAV Filters 0.83 by Hendrik Leppkes (GPL v2 or later): Dusk Splitter,
  Dusk Video and Dusk Audio.
- FFmpeg 9.1 (built as GPL v3), with dav1d from VideoLAN (BSD 2-clause),
  libbluray (LGPL 2.1 or later) and zlib.
- MediaInfoLib by MediaArea.net SARL (BSD 2-clause) and ZenLib (zlib
  licence), in Dusk Info.
- Media Player Classic - Home Cinema (GPL v3): Dusk Player's menus,
  command IDs, default keys and toolbar buttons.
- w9xcompat, the Windows 9x compatibility layer from Milo Software's
  Darkside browser.
- Microsoft Layer for Unicode (unicows.dll), redistributed as Microsoft
  allows.

Uninstalling
------------

Use Add/Remove Programs in the Control Panel.
