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
!include "nsDialogs.nsh"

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
Page custom FileTypesPage FileTypesLeave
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

; ---- File types page: which player opens each type (Dusk Tweak /assoc
; does the work after the files are in, with common/assoc.c) ----
Var FTDialog
Var FTAll
Var HaveWMP
Var HaveMP64
Var AssocArgs
Var FT0
Var FT1
Var FT2
Var FT3
Var FT4
Var FT5
Var FT6
Var FT7
Var FT8
Var FT9
Var FT10
Var FT11
Var FT12
Var FT13
Var FT14
Var FT15

; a player is offered only if this computer has it
Function FindPlayers
  StrCpy $HaveWMP 0
  StrCpy $HaveMP64 0
  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\App Paths\wmplayer.exe" ""
  StrCmp $0 "" +2
    IfFileExists $0 0 +2
      StrCpy $HaveWMP 1
  IfFileExists "$PROGRAMFILES\Windows Media Player\wmplayer.exe" 0 +2
    StrCpy $HaveWMP 1
  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\App Paths\mplayer2.exe" ""
  StrCmp $0 "" +2
    IfFileExists $0 0 +2
      StrCpy $HaveMP64 1
  IfFileExists "$PROGRAMFILES\Windows Media Player\mplayer2.exe" 0 +2
    StrCpy $HaveMP64 1
FunctionEnd

!macro FT_FILL CTL
  ${NSD_CB_AddString} ${CTL} "Don't change"
  ${NSD_CB_AddString} ${CTL} "Dusk Player"
  ${If} $HaveWMP == 1
    ${NSD_CB_AddString} ${CTL} "Windows Media Player"
  ${EndIf}
  ${If} $HaveMP64 == 1
    ${NSD_CB_AddString} ${CTL} "Media Player 6.4"
  ${EndIf}
  ${NSD_CB_SelectString} ${CTL} "Don't change"
!macroend

!macro FT_ROW N EXT X Y
  ${NSD_CreateLabel} ${X}u ${Y}u 32u 10u "${EXT}"
  Pop $0
  IntOp $1 ${X} + 34
  IntOp $2 ${Y} - 2
  ${NSD_CreateDropList} $1u $2u 110u 80u ""
  Pop $FT${N}
  !insertmacro FT_FILL $FT${N}
!macroend

Function FileTypesPage
  !insertmacro MUI_HEADER_TEXT "File types" "Choose the player that opens each type when you double-click a file."
  Call FindPlayers
  nsDialogs::Create 1018
  Pop $FTDialog
  ${If} $FTDialog == error
    Abort
  ${EndIf}
  ${NSD_CreateLabel} 0u 0u 300u 18u "$\"Don't change$\" leaves Windows as it is. You can change these later in Dusk Tweak or in Dusk Player's Options, and uninstalling puts back what each type had before."
  Pop $0
  ${NSD_CreateLabel} 0u 23u 64u 10u "All the types:"
  Pop $0
  ${NSD_CreateDropList} 66u 21u 110u 80u ""
  Pop $FTAll
  !insertmacro FT_FILL $FTAll
  ${NSD_OnChange} $FTAll FileTypesAll
  !insertmacro FT_ROW 0 ".mkv" 0 38
  !insertmacro FT_ROW 1 ".mka" 0 51
  !insertmacro FT_ROW 2 ".webm" 0 64
  !insertmacro FT_ROW 3 ".mp4" 0 77
  !insertmacro FT_ROW 4 ".m4a" 0 90
  !insertmacro FT_ROW 5 ".m4v" 0 103
  !insertmacro FT_ROW 6 ".mov" 0 116
  !insertmacro FT_ROW 7 ".flv" 0 129
  !insertmacro FT_ROW 8 ".ogg" 152 38
  !insertmacro FT_ROW 9 ".ogv" 152 51
  !insertmacro FT_ROW 10 ".opus" 152 64
  !insertmacro FT_ROW 11 ".flac" 152 77
  !insertmacro FT_ROW 12 ".ts" 152 90
  !insertmacro FT_ROW 13 ".m2ts" 152 103
  !insertmacro FT_ROW 14 ".vob" 152 116
  !insertmacro FT_ROW 15 ".3gp" 152 129
  nsDialogs::Show
FunctionEnd

Function FileTypesAll
  ${NSD_GetText} $FTAll $0
  SendMessage $FT0 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT1 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT2 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT3 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT4 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT5 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT6 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT7 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT8 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT9 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT10 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT11 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT12 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT13 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT14 ${CB_SELECTSTRING} -1 "STR:$0"
  SendMessage $FT15 ${CB_SELECTSTRING} -1 "STR:$0"
FunctionEnd

!macro FT_ARG N EXT
  ${NSD_GetText} $FT${N} $0
  StrCpy $1 ""
  StrCmp $0 "Dusk Player" 0 +2
    StrCpy $1 "dusk"
  StrCmp $0 "Windows Media Player" 0 +2
    StrCpy $1 "wmp"
  StrCmp $0 "Media Player 6.4" 0 +2
    StrCpy $1 "mp64"
  StrCmp $1 "" +2
    StrCpy $AssocArgs "$AssocArgs ${EXT}=$1"
!macroend

Function FileTypesLeave
  StrCpy $AssocArgs ""
  !insertmacro FT_ARG 0 ".mkv"
  !insertmacro FT_ARG 1 ".mka"
  !insertmacro FT_ARG 2 ".webm"
  !insertmacro FT_ARG 3 ".mp4"
  !insertmacro FT_ARG 4 ".m4a"
  !insertmacro FT_ARG 5 ".m4v"
  !insertmacro FT_ARG 6 ".mov"
  !insertmacro FT_ARG 7 ".flv"
  !insertmacro FT_ARG 8 ".ogg"
  !insertmacro FT_ARG 9 ".ogv"
  !insertmacro FT_ARG 10 ".opus"
  !insertmacro FT_ARG 11 ".flac"
  !insertmacro FT_ARG 12 ".ts"
  !insertmacro FT_ARG 13 ".m2ts"
  !insertmacro FT_ARG 14 ".vob"
  !insertmacro FT_ARG 15 ".3gp"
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
  ; the File types page's choices (empty when silent, or all "Don't change")
  StrCmp $AssocArgs "" +2
    ExecWait '"$INSTDIR\DUSKTWK.EXE" /assoc$AssocArgs'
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
