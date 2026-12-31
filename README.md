# Dusk Codec Pack

Current audio and video formats for Windows 98 and Windows Me, without
KernelEx. Dusk Codec Pack is a Milo Software project in the spirit of the
K-Lite Codec Pack, built from open source parts:

| Component | Based on | Status |
|---|---|---|
| Dusk Splitter (`LAVSplitter.ax`) | LAV Filters 0.83 + FFmpeg 9.1 (LAV's tree) | builds, imports check clean |
| Dusk Video (`LAVVideo.ax`) | LAV Filters, software decoding only | builds, imports check clean |
| Dusk Audio (`LAVAudio.ax`) | LAV Filters | builds, imports check clean |
| Installer | ANSI NSIS | builds |
| Dusk Tweak (codec settings tool) | new, own code | first version |
| Dusk Player | own Win32 code; MPC-HC's menus, command IDs, keys and toolbar buttons (`tools/mpc_toolbar.py` converts `buttons16.svg`); chapters, A-B repeat, Save Image, audio delay, colour controls, DVD (0.1.35) | 0.3 |
| Dusk Info | MediaInfoLib 26.12 (BSD) with a Win32 window | first version |

Version 1.0.0 (December 31, 2026). Tested in Windows Me and Windows 98 SE
virtual machines (QEMU, Pentium III, DirectX 9.0c); not yet on real
hardware. Release files: the installer, a zip, and
`tools/make_release_sources.sh`'s archive of the third-party sources as built.

## How it works on Windows 9x

- **Toolchain**: MinGW-w64 GCC 13 (POSIX threads), i686, `-march=pentium3`.
  FFmpeg's and dav1d's SSE2/SSSE3/AVX assembly is chosen at run time by CPU
  detection; Windows 9x never enables AVX, and FFmpeg checks for that.
- **w9xcompat** (`compat/`, from Darkside): replacement import libraries that
  bind every Windows API 9x lacks lazily, to the real function on NT, to
  `unicows.dll`, or to our own fallback. Added for Dusk: SRW locks,
  condition variables and `InitOnce*` (FFmpeg's and dav1d's threading),
  `getaddrinfo`/`freeaddrinfo` (FFmpeg networking), `GetThreadGroupAffinity`
  (dav1d), `WriteConsoleW`, the secure-CRT functions LAV uses, `_stat64`
  (98 SE), and `MultiByteToWideChar`/`WideCharToMultiByte` wrappers (9x
  accepts no flags with `CP_UTF8`). SRW locks and condition variables have
  no destroy call, so `w9xcompat_srw_free`/`w9xcompat_cv_free` release the
  objects behind them; Dusk's FFmpeg and dav1d call these from
  `pthread_mutex_destroy`/`pthread_cond_destroy`.
- **FFmpeg** (`patches/ffmpeg-w9x.patch`): no `bcrypt.dll` on 9x, so random
  bytes come from `RtlGenRandom` (advapi32, with a CryptoAPI fallback in
  w9xcompat). D3D11VA and DXVA2 are off.
- **dav1d** (`patches/dav1d-w9x.patch`): dav1d builds its C code
  with `-msse2` on 32-bit x86, which would crash a Pentium III. Removed.
  Its lock destroy calls free w9xcompat's objects.
- **LAV Filters** (`patches/lavfilters-w9x.patch`): ported from MSVC to MinGW
  (no `__super`, SEH, MSVC inline asm, `goto` past initializations, `i64`
  literals, MSVC-only headers), hardware decoders (DXVA2, D3D11, CUVID,
  Quick Sync, WMV9 MFT, MSDK MVC) left out, filter names changed to Dusk.
  The pixel converters are built for SSE2, with their SSSE3/SSE4.1 functions
  marked per function, and only run after LAV's CPU check;
  `tools/sse2audit.py` reports the newest instruction set in each function.
  Windows 9x defaults: YV12/YUY2 output offered first, one decoding thread,
  16-bit audio.
- **Headers** (`include-w9x/`): Windows SDK pieces MinGW lacks (VIDEOINFO
  helpers, DVD copy-protection and subpicture property sets, rate-change
  structs, `IAMExtendedSeeking`, media subtype GUIDs), a minimal ATL
  (`CComPtr`, `CA2W`), and a serial `Concurrency::parallel_for`.

## Building

On Ubuntu 24.04:

    sudo apt install gcc-mingw-w64-i686-posix g++-mingw-w64-i686-posix mingw-w64-i686-dev \
        nasm meson ninja-build pkg-config nsis python3-pefile zip
    ./bootstrap.sh
    installer/make-installer.sh build/dist path/to/unicows.dll

`unicows.dll` is the Microsoft Layer for Unicode redistributable (1.1.3790.0,
the copy Darkside's release ships); put it in `thirdparty/redist/` and
`make-installer.sh` bundles it. It is not
in this repository.

## Checks

    python3 compat/me_imports.py build/filters lavfilters/ffmpeg/lib*   # APIs Windows Me lacks
    python3 tools/sse2audit.py build/filters/*.ax                       # SSE2 code, for review

## Requirements on the target machine

Windows 98, 98 SE or Me; DirectX 9.0c; a CPU with SSE (Pentium III,
Athlon XP or newer); `unicows.dll`.

## Licenses

LAV Filters: GPL v2 or later. FFmpeg (built with `--enable-gpl
--enable-version3`): GPL v3 or later, which makes the combined filters GPL
v3. dav1d: BSD 2-clause. libbluray: LGPL 2.1+. zlib: zlib license.
w9xcompat includes code adapted from KernelEx (GPL v2 or later).
