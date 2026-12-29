; Installer for Dusk Codec Pack (DirectShow filters for Windows 98 and Me).
; ANSI NSIS: Unicode installers don't run on Windows 9x.
;   makensis -DSRCDIR=<staged dir> -DVERSION=<x.y.z> -DOUTFILE=<exe> dusk-codec-pack.nsi
; SRCDIR holds filters\*.ax, system\*.dll (FFmpeg) and the text files.
; -DUNICOWS=<path to unicows.dll> bundles the Microsoft Layer for Unicode.

Unicode false
SetCompressor /SOLID lzma
SetCompressorDictSize 8
RequestExecutionLevel admin

!ifndef SRCDIR
  !error "define SRCDIR"
!endif
!ifndef VERSION
  !define VERSION "0"
!endif
!ifndef OUTFILE
  !define OUTFILE "dusk-codec-pack-setup.exe"
!endif

!define APPNAME "Dusk Codec Pack"
!define REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Dusk Codec Pack"

!include "MUI2.nsh"
!include "LogicLib.nsh"

Name "${APPNAME}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES\${APPNAME}"
InstallDirRegKey HKLM "${REGKEY}" "InstallLocation"
BrandingText "${APPNAME} ${VERSION}"

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "FileDescription" "${APPNAME} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "GNU General Public License"

!define MUI_ABORTWARNING
; Dusk's own icon (tools/make_icons.py)
!define MUI_ICON "${__FILEDIR__}/../res/dusk.ico"
!define MUI_UNICON "${__FILEDIR__}/../res/dusk.ico"
!define MUI_WELCOMEPAGE_TEXT "This will install ${APPNAME} ${VERSION}: current audio and video formats (AV1, HEVC, VP9, H.264, Opus, AAC, FLAC, Matroska, MP4, WebM and many more) for Windows Media Player and other DirectShow players on Windows 98 and Windows Me.$\r$\n$\r$\nDusk Codec Pack is built from LAV Filters and FFmpeg.$\r$\n$\r$\nClick Next to continue."
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\README.TXT"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SRCDIR}\LICENSE.TXT"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; FFmpeg DLLs: FFDLLS <macro> runs <macro> on each name.
!macro FFDLLS M
  !insertmacro ${M} "avutil-lav-61.dll"
  !insertmacro ${M} "swresample-lav-7.dll"
  !insertmacro ${M} "swscale-lav-10.dll"
  !insertmacro ${M} "avcodec-lav-63.dll"
  !insertmacro ${M} "avformat-lav-63.dll"
  !insertmacro ${M} "avfilter-lav-12.dll"
!macroend
!macro INSTALL_SYS NAME
  File "${SRCDIR}\system\${NAME}"
!macroend
!macro REMOVE_SYS NAME
  Delete "$SYSDIR\${NAME}"
!macroend

Function .onInit
  ; DirectShow from DirectX 9.0c (4.09.00.0904) is what the filters are written for.
  ReadRegStr $0 HKLM "Software\Microsoft\DirectX" "Version"
  ${If} $0 == ""
  ${OrIf} $0 S< "4.09.00.0904"
    MessageBox MB_OK|MB_ICONEXCLAMATION "DirectX 9.0c was not found (found: $0).$\r$\n$\r$\nThe filters need the DirectShow runtime from DirectX 9.0c. Install it, then run this setup again." /SD IDOK
  ${EndIf}
FunctionEnd

Section "Filters" SecFilters
  SectionIn RO
  ; The filters load the FFmpeg DLLs by name. Windows 9x only looks in the
  ; program's folder and the system folders for those, so they go to SYSTEM.
  SetOutPath "$SYSDIR"
  !insertmacro FFDLLS INSTALL_SYS
  ; Microsoft Layer for Unicode: keep an existing (possibly newer) copy.
!ifdef UNICOWS
  IfFileExists "$SYSDIR\unicows.dll" +2 0
    File "${UNICOWS}"
!else
  !warning "UNICOWS not defined: setup will not install unicows.dll"
!endif

  SetOutPath "$INSTDIR\Filters"
  File "${SRCDIR}\filters\LAVSplitter.ax"
  File "${SRCDIR}\filters\LAVAudio.ax"
  File "${SRCDIR}\filters\LAVVideo.ax"
  RegDLL "$INSTDIR\Filters\LAVSplitter.ax"
  RegDLL "$INSTDIR\Filters\LAVAudio.ax"
  RegDLL "$INSTDIR\Filters\LAVVideo.ax"

  SetOutPath "$INSTDIR"
  File "${SRCDIR}\DUSKTWK.EXE"
  File "${SRCDIR}\DUSKINFO.EXE"
  File "${SRCDIR}\DPLAYER.EXE"
  ; "Dusk Info" on every file's right-click menu
  WriteRegStr HKCR "*\shell\DuskInfo" "" "Dusk &Info"
  WriteRegStr HKCR "*\shell\DuskInfo\command" "" '"$INSTDIR\DUSKINFO.EXE" "%1"' 
  ; and on folders: every media file in it (Dusk Info's Open Folder)
  WriteRegStr HKCR "Directory\shell\DuskInfo" "" "Dusk &Info"
  WriteRegStr HKCR "Directory\shell\DuskInfo\command" "" '"$INSTDIR\DUSKINFO.EXE" "%1"' 
  File "${SRCDIR}\README.TXT"
  File "${SRCDIR}\DPLAYER.TXT"
  File "${SRCDIR}\LICENSE.TXT"

  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Player.lnk" "$INSTDIR\DPLAYER.EXE"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Tweak.lnk" "$INSTDIR\DUSKTWK.EXE"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Info.lnk" "$INSTDIR\DUSKINFO.EXE"
  ; 9x's rundll32 takes no quoted or long path (run 37: the shortcuts did
  ; nothing on 98 SE), so they get the short one
  GetFullPathName /SHORT $1 "$INSTDIR\Filters\LAVSplitter.ax"
  GetFullPathName /SHORT $2 "$INSTDIR\Filters\LAVVideo.ax"
  GetFullPathName /SHORT $3 "$INSTDIR\Filters\LAVAudio.ax"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Splitter Settings.lnk" "$WINDIR\rundll32.exe" "$1,OpenConfiguration" "$INSTDIR\Filters\LAVSplitter.ax" 0
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Video Settings.lnk" "$WINDIR\rundll32.exe" "$2,OpenConfiguration" "$INSTDIR\Filters\LAVVideo.ax" 0
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Dusk Audio Settings.lnk" "$WINDIR\rundll32.exe" "$3,OpenConfiguration" "$INSTDIR\Filters\LAVAudio.ax" 0
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Read Me.lnk" "$INSTDIR\README.TXT"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Uninstall.lnk" "$INSTDIR\uninstall.exe"

  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr HKLM "${REGKEY}" "DisplayName" "${APPNAME} ${VERSION}"
  WriteRegStr HKLM "${REGKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${REGKEY}" "Publisher" "Milo Software"
  WriteRegStr HKLM "${REGKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${REGKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKLM "${REGKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${REGKEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  ; undo Dusk Tweak's file associations (restores what they pointed to before)
  IfFileExists "$INSTDIR\DUSKTWK.EXE" 0 +2
    ExecWait '"$INSTDIR\DUSKTWK.EXE" /unassociate'
  UnRegDLL "$INSTDIR\Filters\LAVSplitter.ax"
  UnRegDLL "$INSTDIR\Filters\LAVAudio.ax"
  UnRegDLL "$INSTDIR\Filters\LAVVideo.ax"
  Delete "$INSTDIR\Filters\LAVSplitter.ax"
  Delete "$INSTDIR\Filters\LAVAudio.ax"
  Delete "$INSTDIR\Filters\LAVVideo.ax"
  RMDir "$INSTDIR\Filters"
  !insertmacro FFDLLS REMOVE_SYS
  ; unicows.dll stays: other programs (Darkside, for one) use it too.
  Delete "$SMPROGRAMS\${APPNAME}\*.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  Delete "$INSTDIR\DUSKTWK.EXE"
  Delete "$INSTDIR\DUSKINFO.EXE"
  Delete "$INSTDIR\DPLAYER.EXE"
  DeleteRegKey HKCR "*\shell\DuskInfo"
  DeleteRegKey HKCR "Directory\shell\DuskInfo"
  Delete "$INSTDIR\README.TXT"
  Delete "$INSTDIR\DPLAYER.TXT"
  Delete "$INSTDIR\LICENSE.TXT"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "${REGKEY}"
SectionEnd
