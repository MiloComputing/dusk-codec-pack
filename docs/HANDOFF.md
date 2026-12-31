# Dusk Codec Pack: handoff to the VM session

From the Dusk development session, 29 December 2026. Until now Dusk was
built in one Claude session and tested by you on the Windows Me VM, with the
user carrying zips between us. The user asked for all of it to move to you
so build, test and fix run in one loop. This file is everything you need.
Read it whole once; the later sections are reference.

Start here:
1. Set up the repo and build as in section 4 (about 30 minutes).
2. Run the 0.1.25 kit (`dusk-testkit-0.1.25.zip`, built here, never run)
   on the VM as in section 7, and report the results to the user.
3. Fix what it finds, then work down the roadmap in section 9, one
   version and one VM run at a time.
4. Ask the user before anything that leaves this machine (section 2).

## 1. What Dusk is

Dusk Codec Pack is a K-Lite-style codec pack for Windows Me and 98 SE, by
Milo Software (the user's name for their projects, GitHub MiloComputing). It
brings current FFmpeg decoding to DirectShow, so Media Player 6.4, WMP7 and
anything else that uses DirectShow plays H.264, HEVC, VP9, AV1, Opus, AAC,
FLAC and the rest.

| Part | File | Based on |
|---|---|---|
| Dusk Splitter | LAVSplitter.ax | LAV Filters 0.83-21 + LAV's FFmpeg (9.1-git) |
| Dusk Video | LAVVideo.ax | LAV Filters, software decoding only |
| Dusk Audio | LAVAudio.ax | LAV Filters |
| Dusk Tweak | DUSKTWK.EXE | own code (tweak/dusktwk.c), like K-Lite's Codec Tweak Tool |
| Dusk Info | DUSKINFO.EXE | MediaInfoLib 26.12 + own Win32 window (info/duskinfo.cpp) |
| Dusk Player | DPLAYER.EXE | own Win32 code (player/), MPC-HC's menus, IDs, keys, toolbar art |
| Installer | SETUP.EXE | ANSI NSIS (installer/) |

The user's decisions, fixed:
- No KernelEx. Everything must run on stock Me / 98 SE plus DirectX 9.0c and
  unicows.dll (which the installer now provides).
- Baseline CPU: Pentium III (SSE, no SSE2). Build flags
  `-march=pentium3 -mfpmath=sse -mstackrealign`. SSE2 and later code only
  behind FFmpeg/LAV/dav1d run-time CPU checks.
- Brand: "Dusk". The user left rebranding to us. Filter names, icons,
  version info all say Dusk; credits to LAV Filters, FFmpeg, MPC-HC,
  MediaInfo stay in About boxes, LICENSE.TXT and README.TXT.
- WAV, MPEG-1 and MP3 are left to Windows' own filters by default
  (Dusk Tweak can change that).
- 1.0 needs the full K-Lite-style set (filters, Tweak, Info, Player) done.
  Target: late January 2027 (this date is on the website).
- MPC-HC and MediaInfo are open source: translate their code where it
  helps rather than inventing new behaviour. Dusk Player should look and
  act like MPC-HC.

## 2. Working rules (from the user)

- Do not push, release, publish, or create or change anything on any
  remote without the user's explicit go-ahead for that exact step. The
  Dusk repository MiloComputing/dusk-codec-pack exists (private) but is
  empty; nothing has ever been pushed. Ask before the first push.
- Write to the user in plain, terse prose. No em dashes, no filler.
- When a build is ready for a decision, or a run finds something, tell the
  user briefly what changed and what was found.
- Version: bump `VERSION` for every build that goes to the VM
  (0.1.25 now). Each test run gets a new section at the top of
  `test/kit/TESTING.TXT` (that file is the run history, newest first).

## 3. What is in the handoff zip

| Item | What to do with it |
|---|---|
| `HANDOFF.md` | this file (also `docs/HANDOFF.md` in the repo) |
| `dusk-codec-pack.bundle` | git bundle of the repo, branch main. `git clone dusk-codec-pack.bundle dusk` |
| `dusk-sources.tar.xz` | pinned, unpatched third-party sources (LAV + its FFmpeg + libbluray, dav1d, zlib, ZenLib, MediaInfoLib). For offline builds; see 4 |
| `unicows.dll` | Microsoft Layer for Unicode 1.1.3790.0 from Darkside 35.0.0's release zip, md5 aeb8e0c21079b0c05336bb05b5752926. Put in `dusk/thirdparty/redist/` |
| `kitmedia/` | test clips (MEDIA, BENCH, FMT, CTRL, SHOW). Put in `dusk/test/kitmedia/` |
| `dusk-testkit-0.1.25.zip` | the current kit, built and not yet run (see 7) |
| `milocomputing.github.io.bundle` | the website repo as pushed (main 3addf73). You already have it live; this is for local regeneration |

## 4. Build

On Ubuntu 24.04 (any recent Debian/Ubuntu should do):

    sudo apt install gcc-mingw-w64-i686-posix g++-mingw-w64-i686-posix mingw-w64-i686-dev \
        nasm meson ninja-build cmake pkg-config nsis python3-pefile zip perl
    git clone dusk-codec-pack.bundle dusk && cd dusk
    mkdir -p thirdparty/redist test/kitmedia
    cp ../unicows.dll thirdparty/redist/ && cp -r ../kitmedia/* test/kitmedia/
    DUSK_SOURCES=$PWD/../dusk-sources.tar.xz ./bootstrap.sh     # 20-40 min
    installer/make-installer.sh build/dist                       # SETUP.EXE + zip

Without `DUSK_SOURCES`, `bootstrap.sh` clones from GitHub and from
gitea.1f0.de (LAV's FFmpeg and libbluray). Use the tarball if that host is
not on your network allowlist. The tarball path was tested from a clean
clone in this session: the filters, Dusk Player, Tweak and Info came out
with the same code as 0.1.25. The FFmpeg DLLs differ slightly: 0.1.25's
were linked on 23 December against an older w9xcompat, and a rebuild
links today's (which adds lazy CompareStringOrdinal, FindFirstFileExW and
GetFinalPathNameByHandleW thunks, all with fallbacks or stubs). The import
check is clean. Your first kit from your own build tests that.

Tools used: GCC 13 posix i686 MinGW (the `-posix` variant is required; the
`toolchain/dusk-gcc` and `dusk-g++` wrappers call it), NASM 2.16, meson 1.3,
NSIS 3.09 (ANSI build of the script), Python 3 with pefile.

After the first bootstrap, rebuild parts with:

    . ./env.sh
    ./bootstrap.sh build            # everything, no fetch (slow: FFmpeg again)
    make -f filters.mk -j$(nproc)   # the three .ax filters only
    make -C player                  # build/DPLAYER.EXE
    make -C tweak                   # build/DUSKTWK.EXE
    make -C info                    # build/DUSKINFO.EXE
    make -C test                    # build/testtools/*.EXE (DSTEST, GPROBE, FPROBE, MEMPRESS, WMPRUN)
    installer/make-installer.sh build/dist
    tools/make_testkit.sh           # build/dist/dusk-testkit-<VERSION>.zip

Checks to run on every build (make-installer.sh runs the first and stops if
it finds anything):

    python3 compat/me_imports.py <dir or files>   # imports Windows Me lacks; must print nothing
    python3 tools/sse2audit.py build/filters/*.ax # newest instruction set per function, for review

Changing LAV Filters or FFmpeg: edit inside `lavfilters/` (a git checkout
with the patch applied), then regenerate the patch so the repo carries it:

    git -C lavfilters diff --ignore-submodules > patches/lavfilters-w9x.patch
    git -C lavfilters/ffmpeg diff > patches/ffmpeg-w9x.patch
    git -C thirdparty/src/dav1d diff > patches/dav1d-w9x.patch

Commit both the source change (if outside lavfilters) and the patch.
FFmpeg is rebuilt with `./build_ffmpeg_w9x.sh`.

## 5. Repository map

    bootstrap.sh          fetch pinned sources, apply patches, build all
    env.sh                PATH/flags for manual builds
    filters.mk            builds the three .ax from lavfilters/ (MinGW port of LAV's MSVC projects)
    build_ffmpeg_w9x.sh   FFmpeg configure + build for 9x
    VERSION               pack version (0.1.25)
    compat/               w9xcompat (from Darkside w9x/compat): import libs + fallbacks
      apis.txt            which API gets which mode (u/f/F/s, see 6)
      src/                fallback code (w9x_<API>)
      me_imports.py       import checker against me-exports.json
    include-w9x/          SDK pieces MinGW lacks, minimal ATL, prelude, case-fixed headers
    patches/              lavfilters-w9x, ffmpeg-w9x, dav1d-w9x
    player/               Dusk Player (dplayer.cpp, renderer.cpp/.h, dplayer.rc, assets)
    tweak/                Dusk Tweak
    info/                 Dusk Info
    installer/            NSIS script, make-installer.sh, README.TXT, license header
    res/                  icons (.ico) and previews; made by tools/make_icons.py
    test/                 dstest.cpp, gprobe.cpp, fprobe.c, mempress.c, wmprun.c, Makefile
      kit/                kit batch files and TESTING.TXT (run history)
      kitmedia/           clips (not in git; from the handoff zip)
    tools/                make_icons.py, mpc_toolbar.py, make_showcase.py, site_graphics.py,
                          rebase.py, sse2audit.py, fixcase.py, fixsuper.py, genuuids.py,
                          make_sources.sh, make_testkit.sh
    docs/HANDOFF.md       this file

Not in git (ignored): build/, lavfilters/, thirdparty/, compat/out/,
include-w9x/case/, test/media/, test/kitmedia/.

## 6. How it works on 9x (the parts that bite)

w9xcompat. The wrappers link `compat/out/lib` first, so every Windows API
that 9x lacks binds lazily at first call. Modes in `compat/apis.txt`:
- u: unicows.dll if present, else our fallback `w9x_<API>`, else a stub.
- f: our fallback only if the real export is missing.
- F: always our fallback on 9x.
- s: stub.
Important: a u-mode API with no fallback becomes a stub returning 0 when
unicows.dll is absent. Many advapi32 W calls (RegCreateKeyW and friends)
are like that, so without unicows the filters can't save settings. That is
why 0.1.25's installer ships unicows.dll.
Added for Dusk: SRW locks, condition variables, InitOnce, getaddrinfo,
GetThreadGroupAffinity, the secure-CRT functions LAV uses, _stat64, and
MultiByteToWideChar/WideCharToMultiByte wrappers (9x rejects every flag
with CP_UTF8; this broke every file open in run 2).

LAV changes worth knowing (all in patches/lavfilters-w9x.patch):
- MSVC to MinGW port; hardware decoders removed.
- Under DUSK_W9X: names "Dusk Splitter", "Dusk Video Decoder", "Dusk Audio
  Decoder"; property pages "Dusk Video"/"Dusk Audio"; icons mapped in
  filters.mk (ICONMAP) to res/dusk-*.ico; version info CompanyName
  "Milo Software (Dusk Codec Pack), based on LAV Filters by Hendrik Leppkes".
- 9x defaults: YV12/YUY2 offered first, one decode thread, 16-bit audio.
- 0.1.25: RGB565 and RGB555 output (last in the list, via swscale);
  RGB565 as BI_BITFIELDS with masks. For RGB into Windows' Video Renderer
  (CLSID 70E102B0-5556-11CE-97C0-00AA0055595A) Dusk Video's output pin
  uses its own CMemAllocator, so the renderer draws with GDI and nothing
  writes into a lost DirectDraw surface. YUV keeps the renderer's
  allocator (overlay).

Dusk Player design (player/dplayer.cpp, ~2300 lines):
- One graph worker thread owns the DirectShow graph and takes commands
  from a queue: G_RUN, G_PAUSE, G_SEEK, G_RATE, G_STEP, G_CLOSE, G_QUIT.
  The UI thread never calls the graph. The worker polls position and
  state every 250 ms and posts to the UI.
- Its own video renderer (renderer.cpp, CBaseVideoRenderer) records the
  media time of the picture on screen (PicturePos) and a flush counter.
- End of file is any of: EC_COMPLETE; video EOS and no frame drawn for 2 s
  while playing; clock at the end and no frame for 2 s. Never while paused.
- Resume after pause seeks to PicturePos (this VM's slow pause otherwise
  lets the stream run out). "Seeking..." shows the target until a frame
  after the flush is drawn. Rate 0.25 to 2 with sound (DirectSound tops
  out near 100 kHz), up to 4 without. Status shows "(set rate NNs)" style
  stage names if a step takes over 15 s.
- Exit always ends with TerminateProcess after settings are saved and the
  graph released. ExitProcess ran DLL detach code that hung for minutes
  (run 25). Close waits are capped at 15 s.
- Single instance: WM_COPYDATA with dwData 'DUSH'. A new instance only
  hands over to an existing one if that window is visible.
- Settings in HKCU\Software\Dusk\Player (volume, zoom, recent files,
  window position). UI: MPC-HC toolbar (tools/mpc_toolbar.py from
  buttons16.svg), custom seek bar (MPC-HC PlayerSeekBar), volume wedge,
  3-part status bar with owner-drawn time, MPC-HC popup menu order,
  idle logo.

Dusk Tweak (tweak/dusktwk.c) lists the filters, re-registers them, opens
their settings, and resets settings (deleting empty keys). It refreshes its
list when activated.
Dusk Info has Easy/Text/Tree views with Windows' own icons, Save As.

Icons: tools/make_icons.py draws 9x-style BMP icons. 8-bit palette index 0
must stay black: that was the transparency bug the user spotted.

Windows 9x lessons from the runs:
- CP_UTF8 rejects flags (see above).
- DDHELP cleanup makes the first close after install slow. Not Dusk.
- WMP7 is single-instance and drops a launch made shortly after it
  closed; use WMPRUN.EXE in loops.
- A monitor power-down looks like a black text-mode screen: keep "Turn
  off monitor" at Never.
- Status bar text in the last part goes under the size grip: keep an
  empty last part.
- command.com: redirection inside FOR isn't expanded and lines are short;
  loops CALL a one-step batch file (see test/kit/*.BAT).
- This QEMU VM is slow: 640x360 plays at 0.5x to 0.7x. Never quote speeds
  from it on the website or to the user as real-hardware numbers.
- "set rate" can take 50-75 s here. Normal for the VM.

## 7. Testing on the VM

Setup you already use: QEMU, `-cpu pentium3,+sse2` (also run plain
`pentium3` for SSE-only checks), DirectX 9.0c installed, Darkside's
w9x/vm scripts with the transfer disk as D:. Keep Automatic Updates off and
"Turn off monitor" at Never. Copy SHOW\ to C:\SHOW for screenshots so paths
look tidy.

Kit layout (tools/make_testkit.sh):
- SETUP.EXE (`/S` for silent), TESTING.TXT
- DSTEST.EXE `<filters dir> <clip> [rgb|dsound|loadonly]`: splitter to
  decoders to counting sinks; prints RESULT, formats, timing.
- GPROBE.EXE `<file> [play|full]`: RenderFile like a player; lists chosen
  filters and pin media types; plays 15 s or to the end.
- FPROBE.EXE: FFmpeg open probe. MEMPRESS.EXE: memory pressure.
  WMPRUN.EXE: start WMP7 on a file and wait for it reliably.
- Batch: STRESS/STRESSD (40 DSTEST runs), LOOP (40 runs one clip/mode),
  BENCH (five BENCH clips, YUV and RGB), CSTRESS (control without Dusk),
  ABLOOP (100 GPROBE graphs).
- MEDIA\ 2 s 320x240 clips (AV1, HEVC, HEVC 10-bit, VP9, Opus, AAC...),
  BENCH\ 10 s clips, FMT\ format checks, CTRL\ Windows-only controls,
  SHOW\ "Evening at the lake" 15 s 640x360 (DUSK_H264.MP4, DUSK_HEVC.MP4,
  DUSK_AV1.MKV; regenerate with tools/make_showcase.py; may go on the site).

Your own habits that worked well and should continue: the timed PSLIST
process logger, Dr. Watson running for stress, screenshots at each step,
zoomed crops of the status bar, a results text per step.

Screenshots for the website: 800x600, 24-bit, Dusk Player Zoom 100%,
window clear of the taskbar, no tray clutter, SHOW clips from C:\SHOW.
Names site_2_playing, site_3_paused, site_4_menu_rate, site_5_hevc,
site_6_av1, site_7_info (see run 23 in TESTING.TXT).

### Next run: 0.1.25 (built, untested)

Section "Twenty-eighth run" at the top of test/kit/TESTING.TXT. In short:
1. Fresh image without unicows.dll; SETUP.EXE /S; unicows.dll appears in
   SYSTEM; Dusk Tweak shows three filters with versions; Settings open;
   SHOW clip plays in Dusk Player.
2. 16-bit desktop, GPROBE FMT\VP9MP3.MKV, FMT\MPEG2.MPG, SHOW\DUSK_H264.MP4:
   Dusk Video connects to Video Renderer as RGB565 (E436EB7B-...), no
   Color Space Converter.
3. Same files in MP6.4 and WMP7 at 16-bit: right way up, right colours.
4. Run 12's busy boot at 16-bit (Dr. Watson; GPROBE x6, DSTEST x8, two
   MP6.4, then WMP7 + VP9MP3.MKV and WMP7 + MPEG2.MPG five times each via
   WMPRUN). Run 12 had 4 QUARTZ.DLL faults in 10. Goal 0.
5. 24-bit short check: RGB24/32 straight into the Video Renderer.
6. Regression: DSTEST on the eight MEDIA clips, Dusk Player on a SHOW clip.

If the picture is upside down at 16-bit: RGB16 output is flipped in
LAVVideo.cpp with `flip_plane(pDataOut, biWidth*2, height)`; for a
negative biHeight or BI_BITFIELDS the renderer's expectation may differ.
If colours are wrong: check the masks in LAVPixFmtConverter.cpp
GetMediaType (F800/07E0/001F) and RGB565LE vs BE in convert_generic.cpp.

## 8. Known open items

- DVD (0.1.35): after a jump into the middle of a title the picture froze
  on the VM while the navigator's time and sound ran on (TESTING.TXT,
  fortieth run). Test on real hardware first. Menu buttons by mouse are
  deliberately unsupported (IBasicVideo brings a Macrovision demand).

- Two unexplained VMM blue screens (runs 12 and 16). Not reproduced since.
  Watch for them in stress runs; capture the full text.
- Status time rounds down (shows 00:00:14 at the end of a 15 s clip).
- Auto Fit makes 640x360 smaller than 1:1 on 800x600.
- The Pause button stays pressed after Finished.
- Dusk Info's first start is slow (MediaInfoLib init; already built -Os
  with section GC).
- Untested formats: VC-1, Theora, Vorbis, AC-3, E-AC-3, DTS, ALAC. Make
  small clips with ffmpeg where it has an encoder (AC-3, E-AC-3, ALAC,
  DTS core, Vorbis, Theora with libtheora). FFmpeg has no VC-1 encoder;
  use a freely licensed sample or skip it.
- Windows 98 SE never run. Real hardware never run.

## 9. Roadmap to 1.0 (late January 2027)

Each step ends with a VM run that passes before moving on. Keep the
website's Progress page in step (milocomputing.github.io/dusk/progress.html,
generated by tools/build.py).

1. Now to early January
   - 0.1.25 passes (above). Then fix the small items in 8.
   - Dusk Player: playlist (MPC-HC's Playlist bar, Ctrl+7: add, remove,
     next/previous on end of file, save/load .m3u/.pls), Favorites menu
     (add current file with position), remember position per file
     (MPC-HC's "Remember file position", last 20 files, in the registry),
     Options dialog (MPC-HC's Options tree, only pages that apply: Player,
     Keys read-only list, Playback (volume, auto-zoom), Output, Formats
     (file associations)).
   - Dusk Info: open a folder (all media files, one after another in the
     Text and Tree views, as MediaInfo does).
   Acceptance: each feature exercised in a run with screenshots, settings
   survive a restart, no regression in the closing and seek tests.
2. January: subtitles in Dusk Player
   - SRT and ASS/SSA, external file next to the video (same name) and
     embedded tracks from Dusk Splitter (MKV/MP4 text subs). Draw in the
     player's renderer on the video frame with GDI (no libass; plain
     styling: font, size, bold/italic, outline, position). Subtitle menu
     and keys as MPC-HC defines them (its default key table).
   Acceptance: SRT and MKV-embedded ASS clips show correctly timed text,
   including after seek and pause, at 16 and 24-bit.
3. January beta
   - Windows 98 SE VM run of the whole kit (install without unicows,
     filters, Tweak, Info, Player, WMP and MP6.4).
   - Real Pentium III and Pentium 4 hardware if the user can run it
     (ask; give them a short kit and checklist).
   - README.TXT final, help (Dusk Player Help menu opens a short .TXT or
     .HLP-free HTML page), About boxes with credits.
   - VC-1/Theora/Vorbis/AC-3/E-AC-3/DTS/ALAC clips added to MEDIA and run.
4. 1.0 (released early, December 31, 2026, at the user's request; steps 1-2
   done, step 3's 98 SE run of 0.1.32 done, real hardware not yet)
   - Version 1.0.0 everywhere, final kit passes, installer and zip built.
   - Then ask the user before any of: first push to
     MiloComputing/dusk-codec-pack, a GitHub release, updating the website
     download page. Each needs the user's go-ahead.

## 10. Websites

Repo milocomputing.github.io (public, Pages from main; live, last commit
3addf73). `python3 tools/build.py` regenerates every page from data in the
script: Milo Software home at / (white, slate, teal "m" logo) and the Dusk
site at /dusk/ (plum, amber, cream; wordmark, hero, right rail; pages
index, features, screenshots, download, progress, support, buttons,
about, 404). The download page says "not released yet, late January 2027".
Graphics (banners, buttons, wordmark) come from Dusk's
`tools/site_graphics.py <dusk dir> <milo dir> <shot.png>`; screenshots go
in dusk/images/ in the site repo.

Darkside's site is served from MiloComputing/darkside by a workflow that
publishes UXP's `site` branch every 3 hours. It has the "Also from Milo
Software" box (commit f1764cf on `site`).

Each site keeps its own identity; don't copy Darkside's look onto Dusk or
Milo. Site pushes also need the user's go-ahead each time.

## 11. Licences and credits

- Filters: LAV Filters GPL v2+, FFmpeg built `--enable-gpl --enable-version3`
  so the result is GPL v3. dav1d BSD-2, libbluray LGPL 2.1+, zlib.
- w9xcompat includes code adapted from KernelEx (GPL v2+).
- Dusk Player uses MPC-HC's toolbar art, menus and IDs (GPL v3, credited).
- MediaInfoLib and ZenLib BSD-2 (credited in Dusk Info's About).
- unicows.dll is Microsoft's redistributable under its own terms, not GPL;
  installer/license-header.txt says so.
- Source must be available when 1.0 is released (the GitHub repo, once the
  user agrees to push it).
