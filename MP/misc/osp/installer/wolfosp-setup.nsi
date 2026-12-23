; WolfOSP's Windows installer (NSIS 3, Unicode). make-installer.sh builds
; it, from the folder make-release.sh stages the win32 zip from:
;
;   makensis -DVERSION= -DVIVERSION= -DDATE= -DSTAGE= -DWORK= -DOUTFILE=
;            -DPACK_URL= -DICON= wolfosp-setup.nsi
;
; It installs the zip's files (STAGE) for the current user, without
; administrator rights, and as the player chooses:
;   - copies RtCW 1.41's pak files from their own RtCW (CD, Steam, GOG)
;     into WolfOSP's main folder; it holds none itself;
;   - puts a config of theirs (an older wolfconfig_mp.cfg), checked and
;     fixed for WolfOSP, where WolfOSP reads it first:
;     Documents\WolfOSP\osp\wolfconfig_mp.cfg (WolfOSP's home folder,
;     sys_win32.c Sys_DefaultHomePath; a config there goes before one in
;     the install folder, README-WolfOSP.txt 2.);
;   - downloads the HD packs over HTTPS into Documents\WolfOSP\main, each
;     kept only when it is the pack the release's key file allows, and
;     turns texture compression on for the texture packs (README 3.);
;   - makes WolfOSP open the links to demos on wolfosp.com.
; The helper (wolfosp-setup-helper.c) does the checks, the copies and the
; downloads, from the installer's temporary folder.

Unicode true
ManifestDPIAware true
RequestExecutionLevel user
SetCompressor /SOLID lzma
CRCCheck on

!ifndef VERSION | VIVERSION | DATE | STAGE | WORK | OUTFILE | PACK_URL | ICON
  !error "build it with make-installer.sh"
!endif

!include MUI2.nsh
!include nsDialogs.nsh
!include LogicLib.nsh
!include FileFunc.nsh
!include WordFunc.nsh
!include TextFunc.nsh
!include Sections.nsh
!include WinMessages.nsh

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\WolfOSP"
!define RTCW_FILES "pak0.pk3, mp_pak0.pk3 to mp_pak5.pk3, mp_bin.pk3 and mp_pakmaps0.pk3 to mp_pakmaps6.pk3"
; in the install folder: the RtCW files this setup copied into its main
; folder, which its uninstaller offers to remove (each folder has its own).
; A line for each, as PakLine makes it; the setups of 1.0.3 and 1.0.4 wrote
; only the name
!define COPIED_LIST "uninstall-rtcw-files.txt"
!define DEFAULT_DIR "$LOCALAPPDATA\Programs\WolfOSP"
; the links to demos on wolfosp.com, wolfosp:demo/N, for this user: what a
; browser starts for one. The command names the folder, and so tells whose
; they are (the win32 zip's wolfosp-demo-links.cmd writes the same)
!define LINK_KEY "Software\Classes\wolfosp"
!define LINK_COMMAND '"$INSTDIR\WolfOSP.x86.exe" --demo-link "%1"'

Name "WolfOSP ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "${DEFAULT_DIR}"
InstallDirRegKey HKCU "${UNINST_KEY}" "InstallLocation"
ShowInstDetails show
ShowUninstDetails show
BrandingText "WolfOSP ${VERSION} (${DATE})"

VIProductVersion "${VIVERSION}"
VIAddVersionKey /LANG=1033 "ProductName" "WolfOSP"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileDescription" "WolfOSP ${VERSION} setup"
VIAddVersionKey /LANG=1033 "LegalCopyright" "GNU General Public License version 3"
VIAddVersionKey /LANG=1033 "Comments" "https://www.wolfosp.com"

Var Helper		; the helper, in $PLUGINSDIR
Var HomeDir		; Documents\WolfOSP: WolfOSP's home folder
Var HomeCfg		; the config WolfOSP reads first
Var Dialog
Var RetailList
Var RetailText
Var RetailSkipBox
Var RetailFolderButton
Var RetailDir		; the RtCW folder chosen
Var RetailArg		; it on the helper's command line ("X:\" as "X:\\": a \ before " escapes it)
Var RetailState		; the helper's answer for it: 0-3, "" none checked, "fail" it didn't run
Var RetailSkip		; 1: copy nothing
Var CfgKeepRadio
Var CfgFileRadio
Var CfgNoneRadio
Var CfgList
Var CfgMode		; keep, file or none
Var CfgFile		; the config chosen (file)
Var CfgIn		; the config checked
Var CfgUse		; what is installed: CfgMode, or what stands in for a config not used (keep, none)
Var CfgResult		; the helper's answer for it: 0 unchanged, 1 changed, 2 not used, "" none checked
Var CfgReportText
Var CfgReportLabel	; what happens with it, below
Var RmodeText		; the r_mode the player is asked about, as "6 (1024x768)", "" when there is no question
Var RmodeWindow		; window when the config plays in one (r_fullscreen 0)
Var RmodeFor		; the config and the r_mode RmodeAnswer is for
Var RmodeAnswer		; native (r_mode -2), keep, or "" not answered
Var RmodeArg		; --native when the check was run with it
Var RmodeNativeRadio
Var RmodeKeepRadio
Var Compress		; --compress when a texture pack is chosen
Var SoundPack		; --hdsound when the sound pack is chosen
Var PacksProbed
Var PacksFailed
Var PacksSkipped	; the packs left out with "Skip the downloads"
Var PacksUnchecked	; and those it left as they were, there already
Var PacksSkip		; 1: it was pressed: no more downloads
Var SkipButton		; that button, "" or 0 without one (a silent setup has no pages)

;--------------------------------
; Pages

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_SMALLDESC

!define MUI_WELCOMEPAGE_TITLE "WolfOSP ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "WolfOSP is a Return to Castle Wolfenstein engine made to run OSP, with servers above 20 ticks a second and movement the same at any frame rate.$\r$\n$\r$\nIt needs RtCW 1.41's game files: this setup copies them from your own RtCW (the CD version patched to 1.41, or the Steam or GOG version). It can also bring your settings from an older RtCW or OSP config, and download the HD texture and sound packs.$\r$\n$\r$\nNo administrator rights are needed."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${WORK}\licence.txt"
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirLeave
!insertmacro MUI_PAGE_DIRECTORY
!define MUI_PAGE_CUSTOMFUNCTION_PRE ComponentsPre
; (three lines fit)
!define MUI_COMPONENTSPAGE_TEXT_TOP "The HD packs are downloaded from ${PACK_URL} into Documents\WolfOSP\main and checked. On a slow connection the big packs can take a long time. You can also leave them out and run this setup again later."
!insertmacro MUI_PAGE_COMPONENTS
Page custom RetailPage RetailLeave
Page custom CfgPage CfgLeave
Page custom ReportPage ReportLeave
!define MUI_PAGE_CUSTOMFUNCTION_SHOW InstShow
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\WolfOSP.x86.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start WolfOSP"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\README-WolfOSP.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Show the README"
!define MUI_FINISHPAGE_TEXT_LARGE
!define MUI_PAGE_CUSTOMFUNCTION_SHOW FinishShow
!insertmacro MUI_PAGE_FINISH

!define MUI_UNCONFIRMPAGE_TEXT_TOP "WolfOSP's files are removed from the folder below. Then the uninstaller asks whether to remove the RtCW pak files its setup copied there too, and Documents\WolfOSP with your settings, downloads and HD packs (not when another WolfOSP is in it)."
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

;--------------------------------
; Helpers

; LoadReport CONTROL FILE: a report of the helper's (UTF-16LE) into an
; edit control; AppendReport adds it to what is there, AppendText a text
!macro LoadReport CONTROL FILE
  SendMessage ${CONTROL} ${WM_SETTEXT} 0 "STR:"
  !insertmacro AppendReport ${CONTROL} "${FILE}"
!macroend
!macro AppendReport CONTROL FILE
  Push "${CONTROL}"
  Push "${FILE}"
  Call AppendReport
!macroend
!macro AppendText CONTROL TEXT
  Push $0
  SendMessage ${CONTROL} ${WM_GETTEXTLENGTH} 0 0 $0
  SendMessage ${CONTROL} ${EM_SETSEL} $0 $0
  SendMessage ${CONTROL} ${EM_REPLACESEL} 0 "STR:${TEXT}"
  Pop $0
!macroend
Function AppendReport
  Exch $0	; the file
  Exch
  Exch $1	; the control
  Push $2
  Push $3
  Push $4
  ClearErrors
  FileOpen $2 $0 r
  ${IfNot} ${Errors}
    FileReadWord $2 $3
    ${If} $3 <> 0xFEFF
      FileSeek $2 0 SET
    ${EndIf}
    ${Do}
      ClearErrors
      FileReadUTF16LE $2 $3
      ${If} ${Errors}
        ${ExitDo}
      ${EndIf}
      SendMessage $1 ${WM_GETTEXTLENGTH} 0 0 $4
      SendMessage $1 ${EM_SETSEL} $4 $4
      SendMessage $1 ${EM_REPLACESEL} 0 "STR:$3"
    ${Loop}
    FileClose $2
  ${EndIf}
  SendMessage $1 ${EM_SETSEL} 0 0
  SendMessage $1 ${EM_SCROLLCARET} 0 0
  Pop $4
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

; SelectExact LIST TEXT: selects the item that is TEXT (NSD_CB_SelectString
; takes the first that starts with it, case ignored: "x.cfg.old" for "x.cfg")
!macro SelectExact LIST TEXT
  SendMessage ${LIST} ${CB_FINDSTRINGEXACT} -1 "STR:${TEXT}" $0
  ${If} $0 <> ${CB_ERR}
    SendMessage ${LIST} ${CB_SETCURSEL} $0 0
  ${EndIf}
!macroend

; a read-only text box for a report
!macro ReportBox VAR X Y W H
  nsDialogs::CreateControl EDIT ${DEFAULT_STYLES}|${WS_TABSTOP}|${ES_AUTOVSCROLL}|${ES_MULTILINE}|${ES_READONLY}|${WS_VSCROLL} ${WS_EX_CLIENTEDGE} ${X} ${Y} ${W} ${H} ""
  Pop ${VAR}
  ; no limit: what EM_REPLACESEL adds stops at 30000 characters by default
  SendMessage ${VAR} ${EM_SETLIMITTEXT} 0 0
!macroend

; $R9, a folder chosen or found: without a \ at its end (but a drive's
; "X:\"), and RtCW's folder for its Main folder (where its configs are
; looked for too)
Function RetailNormalize
  ${WordReplace} "$R9" "/" "\" "+" $R9
  ${Do}
    StrLen $0 $R9
    StrCpy $1 $R9 1 -1
    ${If} $1 != "\"
    ${OrIf} $0 <= 3
      ${ExitDo}
    ${EndIf}
    StrCpy $R9 $R9 -1
  ${Loop}
  ${GetFileName} "$R9" $0
  ${If} $0 == "main"
    ${GetParent} "$R9" $R9
  ${EndIf}
  ; a drive's root is X:\ (X: alone is the current folder on X; GetParent
  ; of a Main folder at a drive's root gives it)
  StrCpy $1 $R9 1 -1
  ${If} $1 == ":"
    StrCpy $R9 "$R9\"
  ${EndIf}
FunctionEnd

; a folder RtCW may be in, from $R9, onto the list when RtCW's files are there
Function AddRetailCandidate
  ${If} $R9 == ""
    Return
  ${EndIf}
  Call RetailNormalize
  ${If} ${FileExists} "$R9\Main\pak0.pk3"
  ${OrIf} ${FileExists} "$R9\Main\mp_pak0.pk3"
  ${OrIf} ${FileExists} "$R9\pak0.pk3"
  ${OrIf} ${FileExists} "$R9\mp_pak0.pk3"
    SendMessage $RetailList ${CB_FINDSTRINGEXACT} -1 "STR:$R9" $0
    ${If} $0 = ${CB_ERR}
      ${NSD_CB_AddString} $RetailList "$R9"
    ${EndIf}
  ${EndIf}
FunctionEnd

; a config onto the list when it is there, from $R9
Function AddCfgCandidate
  ${If} $R9 == ""
    Return
  ${EndIf}
  ${If} ${FileExists} "$R9"
  ${AndIf} $R9 != $HomeCfg
    SendMessage $CfgList ${CB_FINDSTRINGEXACT} -1 "STR:$R9" $0
    ${If} $0 = ${CB_ERR}
      ${NSD_CB_AddString} $CfgList "$R9"
    ${EndIf}
  ${EndIf}
FunctionEnd

;--------------------------------
; Start

; a WolfOSP that runs (an older one too) writes its config when it quits,
; over the one this setup puts in place, and its files are in use: it asks
; to quit it until it isn't running (its window: SDL's class, the game's
; title). $0: 0, or 1 when the player cancelled
!macro WAIT_NOT_RUNNING UN TEXT
Function ${UN}WaitNotRunning
  ${Do}
    FindWindow $0 "SDL_app" "WolfOSP"
    ${If} $0 = 0
      Return
    ${EndIf}
    ; (a silent run, /S, stops: it can't wait for a click)
    MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "${TEXT}" /SD IDCANCEL IDRETRY wait_retry
    StrCpy $0 1
    Return
  wait_retry:
  ${Loop}
FunctionEnd
!macroend
!insertmacro WAIT_NOT_RUNNING "" "WolfOSP is running. Quit it first: when it quits it writes its settings over the config this setup puts in place, and its files are in use. Then click Retry."
!insertmacro WAIT_NOT_RUNNING "un." "WolfOSP is running. Quit it first: its files are in use, and the uninstaller would leave them behind. Then click Retry."
!insertmacro WAIT_NOT_RUNNING "un.Home" "WolfOSP is running. Quit it first: it uses Documents\WolfOSP and writes its settings there when it quits. Then click Retry, or Cancel to keep Documents\WolfOSP."

; $2: an .exe in the install folder that isn't WolfOSP's, "" when there is
; none. With one the folder is another program's too (RtCW's, another
; client's), or the player keeps a tool there. WolfOSP's are its game, its
; server, a setup downloaded into it ("WolfOSP...") and its uninstaller
!macro OTHER_EXE UN
Function ${UN}OtherExe
  FindFirst $1 $2 "$INSTDIR\*.exe"
  ${DoWhile} $2 != ""
    StrCpy $3 $2 7
    StrCpy $4 $2 "" -4	; (*.exe may find x.exe_old too, by its short name)
    ${If} $4 == ".exe"
    ${AndIf} $3 != "WolfOSP"
    ${AndIf} $2 != "Uninstall WolfOSP.exe"
      ${ExitDo}
    ${EndIf}
    FindNext $1 $2
  ${Loop}
  ${If} $1 != ""
    FindClose $1
  ${EndIf}
FunctionEnd
!macroend
!insertmacro OTHER_EXE ""
!insertmacro OTHER_EXE "un."

; $R0, the name of a pak file in the install folder's main: $R8 its line in
; COPIED_LIST, the name, size ($R9, in bytes) and time of the last write. A
; copy's time is when it was made, so RtCW's own file has another line. ""
; when it isn't there or can't be read
!macro PAK_LINE UN
Function ${UN}PakLine
  StrCpy $R8 ""
  ClearErrors
  FileOpen $9 "$INSTDIR\main\$R0" r
  ${If} ${Errors}
    Return
  ${EndIf}
  FileSeek $9 0 END $R9
  FileClose $9
  GetFileTime "$INSTDIR\main\$R0" $8 $9
  ${IfNot} ${Errors}
    StrCpy $R8 "$R0 $R9 $8 $9"
  ${EndIf}
FunctionEnd
!macroend
!insertmacro PAK_LINE ""
!insertmacro PAK_LINE "un."

; the demo links no longer open this folder's WolfOSP. Another's (another
; folder's, a zip's) are left as they are
!macro REMOVE_LINKS UN
Function ${UN}RemoveLinks
  ReadRegStr $0 HKCU "${LINK_KEY}\shell\open\command" ""
  ${If} $0 == '${LINK_COMMAND}'
    DeleteRegKey HKCU "${LINK_KEY}"
  ${EndIf}
FunctionEnd
!macroend
!insertmacro REMOVE_LINKS ""
!insertmacro REMOVE_LINKS "un."

Function un.onInit
  ; (the uninstaller copied into another program's folder, or what is left
  ; of an uninstall that stopped)
  ${IfNot} ${FileExists} "$INSTDIR\WolfOSP.x86.exe"
  ${AndIfNot} ${FileExists} "$INSTDIR\WolfOSPded.x86.exe"
    Call un.OtherExe
    ${If} $2 != ""
      MessageBox MB_ICONEXCLAMATION|MB_OK "There is no WolfOSP in $INSTDIR, but another program, $2: its files with the names of WolfOSP's would be removed (SDL2.dll, osp\...). Nothing was removed. If this is WolfOSP's own folder, move $2 out of it and start the uninstaller again." /SD IDOK
      SetErrorLevel 2
      Quit
    ${EndIf}
  ${EndIf}
  Call un.WaitNotRunning
  ${If} $0 = 1
    Quit
  ${EndIf}
FunctionEnd

Function .onInit
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "${WORK}\wolfosp-setup-helper.exe"
  File "${WORK}\newplayer.cfg"
  ; out of the temporary folder again, which is removed at the end only
  ; when it isn't the working folder
  SetOutPath "$TEMP"
  StrCpy $Helper "$PLUGINSDIR\wolfosp-setup-helper.exe"
  StrCpy $HomeDir "$DOCUMENTS\WolfOSP"
  StrCpy $HomeCfg "$HomeDir\osp\wolfconfig_mp.cfg"
  StrCpy $RetailState ""
  StrCpy $CfgResult ""
  StrCpy $PacksProbed 0
  ; a silent run, /S, shows no page that checks the folder, or whether
  ; WolfOSP is running, and leaves files in use as they are without a word
  ${If} ${Silent}
    Call WaitNotRunning
    ${If} $0 = 1
      StrCpy $R0 "WolfOSP is running"
    ${Else}
      Call DirCheck	; ($0 another value after it)
    ${EndIf}
    ; (nor a server from this folder: it has no window to find, but its file
    ; can't be written while it runs)
    ${If} $R0 == ""
    ${AndIf} ${FileExists} "$INSTDIR\WolfOSPded.x86.exe"
      ClearErrors
      FileOpen $1 "$INSTDIR\WolfOSPded.x86.exe" a
      ${If} ${Errors}
        StrCpy $R0 "WolfOSP's server is running"
      ${Else}
        FileClose $1
      ${EndIf}
    ${EndIf}
    ${If} $R0 != ""
      SetErrorLevel 2
      Quit
    ${EndIf}
  ${EndIf}
FunctionEnd

; a folder WolfOSP's uninstaller left: only main, with only pak files in it
; (RtCW's, which it keeps unless the player says otherwise, and .bak files
; of those this setup replaced). $3: 1 so, else 0
Function IsLeftFolder
  StrCpy $3 0
  FindFirst $1 $2 "$INSTDIR\*"
  ${DoWhile} $2 != ""
    ${If} $2 != "."
    ${AndIf} $2 != ".."
    ${AndIf} $2 != "main"
      FindClose $1
      Return
    ${EndIf}
    FindNext $1 $2
  ${Loop}
  ${If} $1 != ""
    FindClose $1
  ${EndIf}
  ${IfNot} ${FileExists} "$INSTDIR\main\*.*"	; (a folder, not a file)
    Return
  ${EndIf}
  FindFirst $1 $2 "$INSTDIR\main\*"
  ${DoWhile} $2 != ""
    StrCpy $4 $2 "" -4
    ${If} $2 != "."
    ${AndIf} $2 != ".."
    ${If} $4 != ".pk3"
    ${AndIf} $4 != ".bak"
    ${OrIf} ${FileExists} "$INSTDIR\main\$2\*.*"
      FindClose $1
      Return
    ${EndIf}
    ${EndIf}
    FindNext $1 $2
  ${Loop}
  ${If} $1 != ""
    FindClose $1
  ${EndIf}
  StrCpy $3 1
FunctionEnd

; whether WolfOSP can go into $INSTDIR: $R0 "", or what the player is told
Function DirCheck
  ; a folder of its own, or an earlier WolfOSP's: in one with other files
  ; (RtCW's, iortcw's, a mod's) the setup would replace theirs of the same
  ; name (SDL2.dll, osp\...), and the uninstaller remove them
  ${DirState} "$INSTDIR" $0	; 0 empty, 1 not empty, -1 no folder
  ; nor RtCW's or iortcw's own folder, which may hold a WolfOSP unzipped
  ; into it (the README of 1.0.4 and before named it for that): iortcw's
  ; renderers have WolfOSP's names, and the osp folder may be a server's or
  ; stock OSP's
  StrCpy $2 ""
  ${If} $0 = 1
    FindFirst $1 $2 "$INSTDIR\iowolf*.exe"	; ioWolfMP, ioWolfSP, ioWolfDED ("" none)
    ${If} $1 != ""
      FindClose $1
    ${EndIf}
    ${If} ${FileExists} "$INSTDIR\WolfMP.exe"
    ${OrIf} ${FileExists} "$INSTDIR\WolfSP.exe"
      StrCpy $2 RtCW
    ${EndIf}
  ${EndIf}
  ${If} $2 != ""
    StrCpy $R0 "$INSTDIR is RtCW's or iortcw's own folder. WolfOSP needs a folder of its own: choose a new or empty one, and don't move WolfOSP's files into RtCW's folder afterwards. This setup copies RtCW's pak files from there on a later page, and its uninstaller would remove files of the same name that RtCW or iortcw use (SDL2.dll, the renderers, osp\...)."
    Return
  ${EndIf}
  ; nor another program's, a WolfOSP unzipped into it or not. The folder
  ; this setup suggests is nobody else's: a tool there is the player's own
  ${If} $0 = 1
  ${AndIf} $INSTDIR != "${DEFAULT_DIR}"
    Call OtherExe
    ${If} $2 != ""
      StrCpy $R0 "$INSTDIR has another program in it: $2. Choose a new or empty folder: this setup would replace that program's files of the same name (SDL2.dll, osp\...), and its uninstaller would remove them. If this is WolfOSP's own folder, move $2 out of it first."
      Return
    ${EndIf}
  ${EndIf}
  ; (an earlier WolfOSP: its game, or the uninstaller this setup writes
  ; before the files, there when an install stopped before the game came,
  ; or what its uninstaller left)
  ${If} $0 = 1
  ${AndIfNot} ${FileExists} "$INSTDIR\WolfOSP.x86.exe"
  ${AndIfNot} ${FileExists} "$INSTDIR\Uninstall WolfOSP.exe"
    Call IsLeftFolder
    ${If} $3 = 0
      StrCpy $R0 "$INSTDIR has other files in it (RtCW's, for example). Choose a new or empty folder, or the folder of an earlier WolfOSP: this setup would replace files of the same name there, and its uninstaller would remove them."
      Return
    ${EndIf}
  ${EndIf}
  ; a folder this user can write to: Program Files needs an administrator.
  ; One made for the test is removed again (the install makes it)
  ClearErrors
  CreateDirectory "$INSTDIR"
  FileOpen $1 "$INSTDIR\wolfosp-setup.tmp" w
  ${If} ${Errors}
    ${If} $0 = -1
      RMDir "$INSTDIR"
    ${EndIf}
    StrCpy $R0 "This setup can't write to $INSTDIR (it runs without administrator rights). Choose another folder, such as the one it suggests."
    Return
  ${EndIf}
  FileClose $1
  Delete "$INSTDIR\wolfosp-setup.tmp"
  ${If} $0 = -1
    RMDir "$INSTDIR"
  ${EndIf}
  StrCpy $R0 ""
FunctionEnd

Function DirLeave
  Call DirCheck
  ${If} $R0 != ""
    MessageBox MB_ICONEXCLAMATION|MB_OK "$R0"
    Abort
  ${EndIf}
FunctionEnd

; the packs' sizes from the site, once, onto the list
!macro SetPackSize SEC TITLE
  ${If} $R1 > 0
    IntOp $R3 $R1 / 1024
    SectionSetSize ${SEC} $R3
    IntOp $R3 $R1 / 1048576
    ${If} $R3 = 0
      SectionSetText ${SEC} "${TITLE} (under 1 MB)"
    ${Else}
      SectionSetText ${SEC} "${TITLE} ($R3 MB)"
    ${EndIf}
  ${Else}
    SectionSetText ${SEC} "${TITLE} (size not known)"
  ${EndIf}
!macroend

;--------------------------------
; RtCW's files

Function RetailCheck
  ${NSD_GetText} $RetailList $RetailDir
  ${If} $RetailDir == ""
    StrCpy $RetailState ""
    SendMessage $RetailText ${WM_SETTEXT} 0 "STR:No RtCW was found on this PC. Choose its folder with Folder... (the one RtCW is installed in, or its Main folder)."
    Return
  ${EndIf}
  StrCpy $RetailArg $RetailDir
  StrCpy $0 $RetailArg 1 -1
  ${If} $0 == "\"
    StrCpy $RetailArg "$RetailArg\"
  ${EndIf}
  Delete "$PLUGINSDIR\retail.txt"	; (no earlier folder's report)
  nsExec::Exec '"$Helper" retail "$PLUGINSDIR\retail.txt" "$RetailArg"'
  Pop $RetailState
  ; nsExec gives "error" when the program can't start (an antivirus, a
  ; policy against programs in the temporary folder), else its exit code
  ${If} $RetailState != 0
  ${AndIf} $RetailState != 1
  ${AndIf} $RetailState != 2
  ${AndIf} $RetailState != 3
    SendMessage $RetailText ${WM_SETTEXT} 0 "STR:This setup's helper could not check the folder (it answered $RetailState): an antivirus may have stopped it."
    StrCpy $RetailState fail
    Return
  ${EndIf}
  !insertmacro LoadReport $RetailText "$PLUGINSDIR\retail.txt"
FunctionEnd

Function RetailChanged
  Pop $0
  Call RetailCheck
FunctionEnd

Function RetailUse	; $R9: a folder chosen
  Call RetailNormalize
  SendMessage $RetailList ${CB_FINDSTRINGEXACT} -1 "STR:$R9" $0
  ${If} $0 = ${CB_ERR}
    ${NSD_CB_AddString} $RetailList "$R9"
  ${EndIf}
  !insertmacro SelectExact $RetailList "$R9"
  Call RetailCheck
FunctionEnd

Function RetailBrowseFolder
  Pop $0
  ${NSD_GetText} $RetailList $1
  nsDialogs::SelectFolderDialog "Choose the folder RtCW is installed in (or its Main folder)" "$1"
  Pop $R9
  ${If} $R9 != "error"
  ${AndIf} $R9 != ""
    Call RetailUse
  ${EndIf}
FunctionEnd

Function RetailSkipClicked
  Pop $0
  ${NSD_GetState} $RetailSkipBox $RetailSkip
  ${If} $RetailSkip = ${BST_CHECKED}
    EnableWindow $RetailList 0
    EnableWindow $RetailFolderButton 0
  ${Else}
    EnableWindow $RetailList 1
    EnableWindow $RetailFolderButton 1
  ${EndIf}
FunctionEnd

Function RetailPage
  !insertmacro MUI_HEADER_TEXT "RtCW's game files" "WolfOSP needs RtCW 1.41's pak files. This setup has none: it copies them from your RtCW."
  nsDialogs::Create 1018
  Pop $Dialog
  ${If} $Dialog == error
    Abort
  ${EndIf}
  ; (three lines: the label has room for four, the list and button below it)
  ${NSD_CreateLabel} 0 0 100% 32u "Your RtCW (the CD version patched to 1.41, or the Steam or GOG version). WolfOSP needs ${RTCW_FILES} from its Main folder."
  Pop $0
  ${NSD_CreateDropList} 0 34u 81% 12u ""
  Pop $RetailList
  ${NSD_OnChange} $RetailList RetailChanged
  ${NSD_CreateButton} 82% 33u 18% 14u "Folder..."
  Pop $RetailFolderButton
  ${NSD_OnClick} $RetailFolderButton RetailBrowseFolder
  !insertmacro ReportBox $RetailText 0 51u 100% 62u
  ${NSD_CreateCheckbox} 0 117u 100% 12u "Copy nothing now: I'll copy (not move) RtCW's pak files into WolfOSP's main myself"
  Pop $RetailSkipBox
  ${NSD_OnClick} $RetailSkipBox RetailSkipClicked

  ; where RtCW is: the folder chosen before, then as WolfOSP itself looks
  ; for Steam's and GOG's (sys_win32.c Sys_SteamPath, Sys_GogPath), then the
  ; CD version's key (Activision's; the value's name isn't documented, so
  ; the usual ones are tried), then the usual folders
  StrCpy $R9 $RetailDir
  Call AddRetailCandidate
  ReadRegStr $R9 HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 9010" "InstallLocation"
  Call AddRetailCandidate
  ReadRegStr $R8 HKCU "Software\Valve\Steam" "SteamPath"
  ${If} $R8 == ""
    ReadRegStr $R8 HKCU "Software\Valve\Steam" "InstallPath"
  ${EndIf}
  ${If} $R8 != ""
    StrCpy $R9 "$R8\SteamApps\common\Return To Castle Wolfenstein"
    Call AddRetailCandidate
  ${EndIf}
  ReadRegStr $R9 HKLM "SOFTWARE\GOG.com\Games\1441704976" "PATH"
  Call AddRetailCandidate
  ReadRegStr $R9 HKLM "SOFTWARE\Activision\Return to Castle Wolfenstein" "InstallPath"
  Call AddRetailCandidate
  ReadRegStr $R9 HKLM "SOFTWARE\Activision\Return to Castle Wolfenstein" "InstallDir"
  Call AddRetailCandidate
  ReadRegStr $R9 HKLM "SOFTWARE\Activision\Return to Castle Wolfenstein" "Path"
  Call AddRetailCandidate
  StrCpy $R9 "$PROGRAMFILES32\Return to Castle Wolfenstein"
  Call AddRetailCandidate
  StrCpy $R9 "$PROGRAMFILES64\Return to Castle Wolfenstein"
  Call AddRetailCandidate
  StrCpy $R9 "$PROGRAMFILES32\Steam\steamapps\common\Return To Castle Wolfenstein"
  Call AddRetailCandidate
  StrCpy $R9 "$PROGRAMFILES32\GOG Galaxy\Games\Return to Castle Wolfenstein"
  Call AddRetailCandidate
  StrCpy $R9 "C:\GOG Games\Return to Castle Wolfenstein"
  Call AddRetailCandidate
  ; last, the folder WolfOSP goes into, when an earlier install has the
  ; paks there (RtCW itself may be gone): nothing to copy then
  StrCpy $R9 $INSTDIR
  Call AddRetailCandidate

  ${NSD_CB_GetCount} $RetailList $0
  ${If} $0 > 0
    SendMessage $RetailList ${CB_SETCURSEL} 0 0
  ${EndIf}
  ${If} $RetailSkip = ${BST_CHECKED}
    ${NSD_Check} $RetailSkipBox
    EnableWindow $RetailList 0
    EnableWindow $RetailFolderButton 0
  ${EndIf}
  Call RetailCheck
  nsDialogs::Show
FunctionEnd

Function RetailLeave
  ${NSD_GetState} $RetailSkipBox $RetailSkip
  ${If} $RetailSkip = ${BST_CHECKED}
    Return
  ${EndIf}
  ${If} $RetailState == fail
    MessageBox MB_ICONEXCLAMATION|MB_OK "This setup's helper doesn't run on this PC, so it can't copy RtCW's files: tick Copy nothing now, and copy them into WolfOSP's main folder yourself (don't move them: RtCW needs them too)."
    Abort
  ${EndIf}
  ${If} $RetailState == ""
  ${OrIf} $RetailState == 3
    MessageBox MB_ICONEXCLAMATION|MB_OK "Choose your RtCW's folder, or tick Copy nothing now."
    Abort
  ${EndIf}
  ${If} $RetailState == 2
    MessageBox MB_ICONEXCLAMATION|MB_YESNO|MB_DEFBUTTON2 "WolfOSP can't start without the files the box below the list names: it would stop at once with that message.$\r$\n$\r$\nGo on, and copy the files there are?" IDYES +2
    Abort
  ${EndIf}
FunctionEnd

;--------------------------------
; The player's config

Function CfgSetMode
  ${NSD_GetState} $CfgFileRadio $0
  ${If} $0 = ${BST_CHECKED}
    EnableWindow $CfgList 1
  ${Else}
    EnableWindow $CfgList 0
  ${EndIf}
FunctionEnd

Function CfgRadioClicked
  Pop $0
  Call CfgSetMode
FunctionEnd

Function CfgBrowse
  Pop $0
  nsDialogs::SelectFileDialog open "" "Configs (*.cfg)|*.cfg|All files|*.*"
  Pop $R9
  ${If} $R9 != "error"
  ${AndIf} $R9 != ""
    SendMessage $CfgList ${CB_FINDSTRINGEXACT} -1 "STR:$R9" $0
    ${If} $0 = ${CB_ERR}
      ${NSD_CB_AddString} $CfgList "$R9"
    ${EndIf}
    !insertmacro SelectExact $CfgList "$R9"
    ${NSD_Check} $CfgFileRadio
    ${If} $CfgKeepRadio != ""
      ${NSD_Uncheck} $CfgKeepRadio
    ${EndIf}
    ${If} $CfgNoneRadio != ""
      ${NSD_Uncheck} $CfgNoneRadio
    ${EndIf}
    Call CfgSetMode
  ${EndIf}
FunctionEnd

Function CfgPage
  !insertmacro MUI_HEADER_TEXT "Your settings" "Bring your keys and settings from an older RtCW or OSP config."
  nsDialogs::Create 1018
  Pop $Dialog
  ${If} $Dialog == error
    Abort
  ${EndIf}
  ; (five lines on Windows: about 86 characters to a line, 8u)
  ${NSD_CreateLabel} 0 0 100% 44u "WolfOSP keeps your settings in Documents\WolfOSP\osp\wolfconfig_mp.cfg. It can start with those of an older config (wolfconfig_mp.cfg in an RtCW, OSP or iortcw folder): this setup checks it for WolfOSP first, fixes what wouldn't work there, keeps your keys and other settings, and shows you what it changed. The config you choose stays as it is."
  Pop $0
  StrCpy $CfgKeepRadio ""
  ${If} ${FileExists} "$HomeCfg"
    ${NSD_CreateRadioButton} 0 48u 100% 12u "Keep my WolfOSP settings, checked as well"
    Pop $CfgKeepRadio
    ${NSD_OnClick} $CfgKeepRadio CfgRadioClicked
  ${EndIf}
  ${NSD_CreateRadioButton} 0 62u 100% 12u "Use this config instead:"
  Pop $CfgFileRadio
  ${NSD_OnClick} $CfgFileRadio CfgRadioClicked
  ${NSD_CreateDropList} 12u 76u 70% 12u ""
  Pop $CfgList
  ${NSD_CreateButton} 82% 75u 18% 14u "Browse..."
  Pop $0
  ${NSD_OnClick} $0 CfgBrowse
  ${If} $CfgKeepRadio == ""
    ${NSD_CreateRadioButton} 0 94u 100% 12u "None: start with WolfOSP's settings for a new player"
  ${Else}
    ${NSD_CreateRadioButton} 0 94u 100% 12u "None: WolfOSP's settings for a new player (yours are kept next to them)"
  ${EndIf}
  Pop $CfgNoneRadio
  ${NSD_OnClick} $CfgNoneRadio CfgRadioClicked

  ; older configs: the one chosen before, the RtCW chosen (OSP's, then
  ; RtCW's own: WolfOSP's own order, osp before main), the install folder's
  ; (what WolfOSP would take over itself), and iortcw's home folder
  StrCpy $R9 $CfgFile
  Call AddCfgCandidate
  ${If} $RetailDir != ""
    ; a CD version in Program Files wrote its configs into the VirtualStore
    ; (Windows' file virtualisation for old programs), so those first
    StrCpy $0 $RetailDir 2 1
    ${If} $0 == ":\"
      StrCpy $1 $RetailDir "" 3
      StrCpy $R9 "$LOCALAPPDATA\VirtualStore\$1\osp\wolfconfig_mp.cfg"
      Call AddCfgCandidate
      StrCpy $R9 "$LOCALAPPDATA\VirtualStore\$1\Main\wolfconfig_mp.cfg"
      Call AddCfgCandidate
    ${EndIf}
    StrCpy $R9 "$RetailDir\osp\wolfconfig_mp.cfg"
    Call AddCfgCandidate
    StrCpy $R9 "$RetailDir\Main\wolfconfig_mp.cfg"
    Call AddCfgCandidate
    StrCpy $R9 "$RetailDir\wolfconfig_mp.cfg"
    Call AddCfgCandidate
  ${EndIf}
  StrCpy $R9 "$INSTDIR\osp\wolfconfig_mp.cfg"
  Call AddCfgCandidate
  StrCpy $R9 "$INSTDIR\main\wolfconfig_mp.cfg"
  Call AddCfgCandidate
  StrCpy $R9 "$DOCUMENTS\RTCW\osp\wolfconfig_mp.cfg"
  Call AddCfgCandidate
  StrCpy $R9 "$DOCUMENTS\RTCW\main\wolfconfig_mp.cfg"
  Call AddCfgCandidate

  ${NSD_CB_GetCount} $CfgList $1
  ${If} $1 > 0
    SendMessage $CfgList ${CB_SETCURSEL} 0 0
  ${EndIf}
  ; what was chosen before, else: keep WolfOSP's settings, else an older
  ; config found, else none
  ${If} $CfgMode == ""
    ${If} $CfgKeepRadio != ""
      StrCpy $CfgMode keep
    ${ElseIf} $1 > 0
      StrCpy $CfgMode file
    ${Else}
      StrCpy $CfgMode none
    ${EndIf}
  ${EndIf}
  ${If} $CfgMode == keep
  ${AndIf} $CfgKeepRadio != ""
    ${NSD_Check} $CfgKeepRadio
  ${ElseIf} $CfgMode == file
    ${NSD_Check} $CfgFileRadio
    ${If} $CfgFile != ""
      !insertmacro SelectExact $CfgList "$CfgFile"
    ${EndIf}
  ${Else}
    ${NSD_Check} $CfgNoneRadio
  ${EndIf}
  Call CfgSetMode
  nsDialogs::Show
FunctionEnd

Function CfgLeave
  StrCpy $CfgMode none
  ${If} $CfgKeepRadio != ""
    ${NSD_GetState} $CfgKeepRadio $0
    ${If} $0 = ${BST_CHECKED}
      StrCpy $CfgMode keep
    ${EndIf}
  ${EndIf}
  ${NSD_GetState} $CfgFileRadio $0
  ${If} $0 = ${BST_CHECKED}
    ${NSD_GetText} $CfgList $CfgFile
    ${If} $CfgFile == ""
      MessageBox MB_ICONEXCLAMATION|MB_OK "Choose a config with Browse..., or another choice."
      Abort
    ${EndIf}
    ${If} $CfgFile == $HomeCfg
      StrCpy $CfgMode keep
    ${Else}
      StrCpy $CfgMode file
    ${EndIf}
  ${EndIf}
  ; before the config is read: one changed in the game after it would be
  ; written over
  Call WaitNotRunning
  ${If} $0 = 1
    Abort
  ${EndIf}
FunctionEnd


;--------------------------------
; Installing

Section "WolfOSP" SecMain
  SectionIn RO
  ; RtCW's pak files, which retail-copy adds (all of RtCW 1.41's, in KB)
  AddSize 453416
  ; the uninstaller first: if copying a file fails and the player stops
  ; there, what was copied can still be removed
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall WolfOSP.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "WolfOSP"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\WolfOSP.x86.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "URLInfoAbout" "https://www.wolfosp.com"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall WolfOSP.exe"'
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
  !include "${WORK}\files.nsh"

  ; RtCW's pak files, and which were copied: added to the folder's list,
  ; which the uninstaller goes by (it offers to remove those and no others;
  ; a file there already is not copied, nor listed)
  ${If} $RetailSkip <> ${BST_CHECKED}
  ${AndIf} $RetailDir != ""
    DetailPrint "Copying RtCW's pak files from $RetailDir"
    nsExec::ExecToLog '"$Helper" retail-copy "$RetailArg" "$INSTDIR\main" "$PLUGINSDIR\copied.txt"'
    Pop $0
    ClearErrors
    FileOpen $1 "$PLUGINSDIR\copied.txt" r
    ${IfNot} ${Errors}
      FileOpen $2 "$INSTDIR\${COPIED_LIST}" a
      ${If} ${Errors}
        MessageBox MB_ICONEXCLAMATION|MB_OK "$INSTDIR\${COPIED_LIST} could not be written: the uninstaller will keep the RtCW files copied now."
      ${Else}
        FileSeek $2 0 END
        ${Do}
          ClearErrors
          FileRead $1 $3
          ${If} ${Errors}
            ${ExitDo}
          ${EndIf}
          ${TrimNewLines} "$3" $R0
          Call PakLine
          ${If} $R8 != ""
            FileWrite $2 "$R8$\r$\n"
          ${EndIf}
        ${Loop}
        FileClose $2
      ${EndIf}
      FileClose $1
    ${EndIf}
    ${If} $0 == 2
      MessageBox MB_ICONEXCLAMATION|MB_OK "Some of RtCW's pak files could not be copied: the list of what was done says which. Copy them into $INSTDIR\main yourself (don't move them: RtCW needs them too)."
    ${ElseIf} $0 == 3
      MessageBox MB_ICONEXCLAMATION|MB_OK "There are no RtCW pak files in $RetailDir any more: none were copied. Copy them into $INSTDIR\main yourself (don't move them: RtCW needs them too)."
    ${ElseIf} $0 == 1
    ${AndIf} $RetailState == 0
      ; (all there when the page checked: something changed since)
      MessageBox MB_ICONEXCLAMATION|MB_OK "Some of RtCW's pak files were missing or not RtCW 1.41's when copied, though the folder had them all before: the list of what was done says which. Copy them into $INSTDIR\main yourself (don't move them: RtCW needs them too)."
    ${ElseIf} $0 != 0
    ${AndIf} $0 != 1
      MessageBox MB_ICONEXCLAMATION|MB_OK "RtCW's pak files could not be copied (this setup's helper answered $0). Copy them into $INSTDIR\main yourself (don't move them: RtCW needs them too)."
    ${EndIf}
  ${EndIf}

  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" $0
SectionEnd

Section "Start menu and desktop shortcuts" SecShortcuts
  SetOutPath "$INSTDIR"
  CreateDirectory "$SMPROGRAMS\WolfOSP"
  CreateShortcut "$SMPROGRAMS\WolfOSP\WolfOSP.lnk" "$INSTDIR\WolfOSP.x86.exe"
  CreateShortcut "$SMPROGRAMS\WolfOSP\README.lnk" "$INSTDIR\README-WolfOSP.txt"
  CreateShortcut "$SMPROGRAMS\WolfOSP\Uninstall WolfOSP.lnk" "$INSTDIR\Uninstall WolfOSP.exe"
  CreateShortcut "$DESKTOP\WolfOSP.lnk" "$INSTDIR\WolfOSP.x86.exe"
  ; which folder's they are, for the uninstaller (another install without
  ; shortcuts leaves them to this one)
  WriteRegStr HKCU "Software\WolfOSP" "Shortcuts" "$INSTDIR"
SectionEnd

Section "Play demos from wolfosp.com" SecLinks
  WriteRegStr HKCU "${LINK_KEY}" "" "URL:WolfOSP demo"
  WriteRegStr HKCU "${LINK_KEY}" "URL Protocol" ""
  WriteRegStr HKCU "${LINK_KEY}\shell\open\command" "" '${LINK_COMMAND}'
SectionEnd

; (this folder's, from an earlier run of the setup)
Section "-NoLinks"
  ${IfNot} ${SectionIsSelected} ${SecLinks}
    Call RemoveLinks
  ${EndIf}
SectionEnd

; the player's config, checked (before the packs, which can take long)
Section "-Config" SecConfig
  ; what ReportPage checked and showed: the config chosen, or what stands
  ; in for it when it is not used
  ${If} $CfgResult != 1
  ${AndIf} $CfgResult != 0
    Return	; none could be checked (the helper didn't run)
  ${EndIf}
  ${If} $CfgResult == 0
  ${AndIf} $CfgUse == keep
    Return	; nothing to change
  ${EndIf}
  CreateDirectory "$HomeDir\osp"
  ${If} ${FileExists} "$HomeCfg"
    ${GetTime} "" "L" $0 $1 $2 $3 $4 $5 $6
    StrLen $7 $4	; GetTime gives the hour without a 0 in front
    ${If} $7 = 1
      StrCpy $4 "0$4"
    ${EndIf}
    StrCpy $7 "$HomeDir\osp\wolfconfig_mp.cfg.$2$1$0-$4$5$6.bak"
    CopyFiles /SILENT /FILESONLY "$HomeCfg" "$7"
    ${IfNot} ${FileExists} "$7"
      MessageBox MB_ICONEXCLAMATION|MB_OK "Your WolfOSP settings could not be saved to $7, so they are left as they are."
      Return
    ${EndIf}
    DetailPrint "Your WolfOSP settings were kept as $7"
  ${EndIf}
  ClearErrors
  CopyFiles /SILENT /FILESONLY "$PLUGINSDIR\wolfconfig_mp.cfg" "$HomeCfg"
  ${If} ${Errors}
    MessageBox MB_ICONEXCLAMATION|MB_OK "Your settings could not be written to $HomeCfg."
    Return
  ${EndIf}
  CopyFiles /SILENT /FILESONLY "$PLUGINSDIR\cfgreport.txt" "$HomeDir\osp\wolfconfig_mp-setup-report.txt"
  ${If} $CfgUse == file
    CopyFiles /SILENT /FILESONLY "$CfgFile" "$HomeDir\osp\wolfconfig_mp.cfg.original"
    DetailPrint "Your settings from $CfgFile, checked for WolfOSP, are in $HomeCfg (the original is next to it as wolfconfig_mp.cfg.original, and what was changed in wolfconfig_mp-setup-report.txt)"
  ${ElseIf} $CfgUse == none
    DetailPrint "WolfOSP's settings for a new player are in $HomeCfg"
  ${Else}
    DetailPrint "Your settings, checked for WolfOSP, are in $HomeCfg (what was changed: wolfconfig_mp-setup-report.txt)"
  ${EndIf}
SectionEnd

; "Skip the downloads": a button in the window's bottom row, at its left,
; which FetchPack shows while it downloads. A check box that looks like a
; button: Windows itself keeps it pressed, and the helper asks it whether it
; is. No function of this script runs for it, as it would beside the sections
; (they have a thread of their own, but NSIS runs one piece of script at a
; time). Made here, before the sections start, so that it is the window's.
Function InstShow
  GetDlgItem $0 $HWNDPARENT 2	; Cancel: as high as it, in its font
  System::Call '*(i 0, i 0, i 0, i 0) p.r1'
  System::Call 'user32::GetWindowRect(p r0, p r1)'
  System::Call 'user32::MapWindowPoints(p 0, p $HWNDPARENT, p r1, i 2)'
  System::Call '*$1(i .r2, i .r3, i .r4, i .r5)'
  System::Call 'user32::GetClientRect(p $HWNDPARENT, p r1)'
  System::Call '*$1(i, i, i .r6, i)'
  System::Free $1
  IntOp $6 $6 - $4	; as far from the left as Cancel is from the right
  IntOp $5 $5 - $3
  IntOp $4 $4 - $2
  IntOp $4 $4 * 7
  IntOp $4 $4 / 4
  ; WS_CHILD, WS_TABSTOP, BS_PUSHLIKE, BS_AUTO3STATE (a double-click ends in
  ; the third state, pressed too, not back at the first); not visible yet
  System::Call 'user32::CreateWindowExW(i 0, w "BUTTON", w "Skip the downloads", i 0x40011006, i r6, i r3, i r4, i r5, p $HWNDPARENT, p 1500, p 0, p 0) p.r1'
  StrCpy $SkipButton $1
  SendMessage $0 ${WM_GETFONT} 0 0 $1
  SendMessage $SkipButton ${WM_SETFONT} $1 1
FunctionEnd

; PackSkipped, $R0 the pack's name: the button left it out
Function PackSkipped
  ${If} ${FileExists} "$HomeDir\main\$R0.pk3"
    StrCpy $PacksUnchecked "$PacksUnchecked $R0.pk3"
  ${Else}
    StrCpy $PacksSkipped "$PacksSkipped $R0.pk3"
  ${EndIf}
FunctionEnd

; FetchPack, $R0 the pack's name: from the site into the home folder's main
Function FetchPack
  ${If} $PacksSkip = 1
    Call PackSkipped
    Return
  ${EndIf}
  CreateDirectory "$HomeDir\main"
  DetailPrint "Downloading $R0.pk3 from ${PACK_URL}"
  ; (above the bar, where it stays until the pack is there: the list gets a
  ; line only every 10 %)
  SetDetailsPrint textonly
  ${If} $SkipButton <> 0
    DetailPrint "This can take a while. Too slow? $\"Skip the downloads$\" goes on without them."
    ShowWindow $SkipButton ${SW_SHOW}
  ${Else}
    DetailPrint "This can take a while on a slow connection. Please leave this window open."
  ${EndIf}
  SetDetailsPrint both
  nsExec::ExecToLog '"$Helper" fetch "${PACK_URL}$R0.pk3" "$INSTDIR\main\$R0.pakkey" "$HomeDir\main\$R0.pk3" $SkipButton'
  Pop $0
  ${If} $SkipButton <> 0
    ShowWindow $SkipButton ${SW_HIDE}
  ${EndIf}
  ${If} $0 == 3
    ; the button: the helper stopped at once, and left what it had
    Delete "$HomeDir\main\$R0.pk3.part"
    StrCpy $PacksSkip 1
    Call PackSkipped
    Return
  ${EndIf}
  ${If} $0 != 0
    StrCpy $PacksFailed "$PacksFailed $R0.pk3"
  ${EndIf}
  ; (the helper says why itself when it answers 2, or 9, unless it didn't
  ; start or was stopped)
  ${If} $0 == error
    DetailPrint "  This setup's helper could not be started: Windows or an antivirus stopped it."
  ${ElseIf} $0 <> 0
  ${AndIf} $0 <> 2
  ${AndIf} $0 <> 9
    DetailPrint "  This setup's helper stopped unexpectedly (it answered $0)."
  ${EndIf}
FunctionEnd

SectionGroup "HD packs (downloads)" SecPacks
  !include "${WORK}\packs.nsh"
SectionGroupEnd

Section "-Done"
  ; the config was written before the packs came: without the sound pack
  ; RtCW's own sounds get an extra treble at the pack's 44 kHz
  StrCpy $1 ""
  ${If} $SoundPack != ""
  ${AndIfNot} ${FileExists} "$HomeDir\main\mp_zhdsound.pk3"
  ${AndIfNot} ${FileExists} "$INSTDIR\main\mp_zhdsound.pk3"
    StrCpy $1 "$\r$\n$\r$\nUntil you have the sound pack, choose 22 khz as Sound Quality on the game's Sound page: this setup may have set 44 khz for it."
  ${EndIf}
  ${If} $PacksFailed != ""
    MessageBox MB_ICONEXCLAMATION|MB_OK "Not downloaded:$PacksFailed.$\r$\n$\r$\nThe list of what was done says why. Run this setup again to try once more, or download them from ${PACK_URL} into Documents\WolfOSP\main yourself.$1"
    StrCpy $1 ""	; (once)
  ${EndIf}
  StrCpy $0 ""
  ${If} $PacksSkipped != ""
    StrCpy $0 "Skipped, as you chose:$PacksSkipped.$\r$\n$\r$\n"
  ${EndIf}
  ${If} $PacksUnchecked != ""
    StrCpy $0 "$0There already, left as they are (maybe an older version):$PacksUnchecked.$\r$\n$\r$\n"
  ${EndIf}
  ${If} $0 != ""
    MessageBox MB_ICONINFORMATION|MB_OK "$0WolfOSP plays without the packs too. To get or check them later, run this setup again, or download them from ${PACK_URL} into Documents\WolfOSP\main yourself.$1"
  ${EndIf}
SectionEnd

!include "${WORK}\packs-more.nsh"

; (after the sections: these use their names)

Function ComponentsPre
  ${If} $PacksProbed = 1
    Return
  ${EndIf}
  StrCpy $PacksProbed 1
  ; (in the window's heading, not with NSIS's Banner plugin: a virus scanner
  ; flags its Banner.dll. The page sets its own heading after this. 0x180:
  ; RDW_UPDATENOW and RDW_ALLCHILDREN, as nothing is drawn while the helper runs)
  !insertmacro MUI_HEADER_TEXT "Choose Components" "Asking for the HD packs' sizes..."
  System::Call 'user32::RedrawWindow(p $HWNDPARENT, p 0, p 0, i 0x180)'
  nsExec::Exec '"$Helper" probe "$PLUGINSDIR\sizes.txt" ${PACK_URL_ARGS}'
  Pop $0
  ClearErrors
  FileOpen $R4 "$PLUGINSDIR\sizes.txt" r
  ${If} ${Errors}
    Return
  ${EndIf}
  FileReadWord $R4 $R5
  ${If} $R5 <> 0xFEFF
    FileSeek $R4 0 SET
  ${EndIf}
  StrCpy $R2 0
  ${Do}
    ClearErrors
    FileReadUTF16LE $R4 $R1
    ${If} ${Errors}
      ${ExitDo}
    ${EndIf}
    IntOp $R2 $R2 + 1
    IntOp $R1 $R1 + 0
    !insertmacro PACK_SIZE_SET
  ${Loop}
  FileClose $R4
FunctionEnd

;--------------------------------
; The check of the config

Function ReportPage
  !insertmacro PACKS_CHOSEN
  StrCpy $Compress ""
  ${If} $R0 = 1
    StrCpy $Compress "--compress"
  ${EndIf}
  StrCpy $SoundPack ""
  ${If} $R1 = 1
    StrCpy $SoundPack "--hdsound"
  ${EndIf}
  StrCpy $CfgResult ""
  StrCpy $RmodeArg ""
  StrCpy $CfgUse $CfgMode
  ${If} $CfgMode == keep
    StrCpy $CfgIn $HomeCfg
  ${ElseIf} $CfgMode == file
    StrCpy $CfgIn $CfgFile
  ${Else}
    ; none: a new player's config (with compression on for a texture pack),
    ; written all the same. With no config in Documents, WolfOSP would take
    ; an older one unchecked: its install folder's, or Steam's or GOG's RtCW's
    ; (files.c FS_Startup's search path, FS_ReadFile)
    StrCpy $CfgIn "$PLUGINSDIR\newplayer.cfg"
  ${EndIf}
  Call CfgCheckRun
  ; a config not used: its report kept aside, and what stands in for it
  ; checked too (so that the packs' settings, texture compression above
  ; all, are there all the same): the WolfOSP settings in Documents when
  ; another file was chosen, else (or when those can't be used either) a
  ; new player's, which WolfOSP itself would start with
  StrCpy $R3 ""	; 1: the config chosen is not used
  StrCpy $R4 ""	; its text when the helper didn't run
  StrCpy $R5 ""	; 1: the WolfOSP settings can't be used either
  ${If} $CfgResult == 2
  ${AndIf} $CfgUse != none
    StrCpy $R3 1
    StrCpy $R4 $R2
    Delete "$PLUGINSDIR\cfgreport-notused.txt"
    Rename "$PLUGINSDIR\cfgreport.txt" "$PLUGINSDIR\cfgreport-notused.txt"
    ${If} $CfgUse == file
    ${AndIf} ${FileExists} "$HomeCfg"
      StrCpy $CfgUse keep
      StrCpy $CfgIn $HomeCfg
      Call CfgCheckRun
    ${ElseIf} $CfgUse == keep
      StrCpy $R5 1
    ${EndIf}
    ${If} $CfgResult == 2
      ${If} $CfgUse == keep
        StrCpy $R5 1
      ${EndIf}
      StrCpy $CfgUse none
      StrCpy $CfgIn "$PLUGINSDIR\newplayer.cfg"
      Call CfgCheckRun
    ${EndIf}
  ${EndIf}

  ; an r_mode WolfOSP has, but not -2 (Automatic (Native) in the game's
  ; menu): this page asks whether to change it. An answer given before
  ; (Back, then Next) counts for the same config with the same r_mode
  Call RmodeLoad
  ${If} $RmodeText != ""
    ${If} $RmodeFor != "$CfgIn|$RmodeText|$RmodeWindow"
      StrCpy $RmodeFor "$CfgIn|$RmodeText|$RmodeWindow"
      StrCpy $RmodeAnswer ""
    ${EndIf}
    ${If} $RmodeAnswer == native
      StrCpy $RmodeArg "--native"
      Call CfgCheckRun
    ${EndIf}
  ${EndIf}

  !insertmacro MUI_HEADER_TEXT "Your settings, checked" "What this setup changes in the config for WolfOSP."
  nsDialogs::Create 1018
  Pop $Dialog
  ${If} $Dialog == error
    Abort
  ${EndIf}
  ${If} $CfgMode == none
    ${NSD_CreateLabel} 0 0 100% 20u "You chose no config: you start with WolfOSP's settings for a new player, and these:"
  ${ElseIf} $CfgMode == keep
    ${NSD_CreateLabel} 0 0 100% 20u "$HomeCfg"
  ${Else}
    ${NSD_CreateLabel} 0 0 100% 20u "$CfgFile"
  ${EndIf}
  Pop $0
  ${If} $RmodeText == ""
    !insertmacro ReportBox $CfgReportText 0 22u 100% 84u
    ${NSD_CreateLabel} 0 110u 100% 30u ""
    Pop $CfgReportLabel
  ${Else}
    !insertmacro ReportBox $CfgReportText 0 22u 100% 40u
    StrCpy $1 "This config has"
    ${If} $CfgUse == keep
      StrCpy $1 "Your WolfOSP settings have"
    ${EndIf}
    StrCpy $1 "$1 r_mode $RmodeText, which may not behave the same in WolfOSP as in RtCW. Use Automatic (Native), your desktop's resolution, instead?"
    ${If} $RmodeWindow != ""
      StrCpy $1 "$1 (You play in a window, r_fullscreen 0: at that size it takes up the whole screen.)"
    ${EndIf}
    ${NSD_CreateLabel} 0 65u 100% 24u "$1"
    Pop $0
    ${NSD_CreateRadioButton} 0 90u 100% 11u "Yes, use Automatic (Native): r_mode -2"
    Pop $RmodeNativeRadio
    ${NSD_OnClick} $RmodeNativeRadio RmodeClicked
    ${NSD_CreateRadioButton} 0 101u 100% 11u "No, keep r_mode $RmodeText"
    Pop $RmodeKeepRadio
    ${NSD_OnClick} $RmodeKeepRadio RmodeClicked
    ${If} $RmodeAnswer == native
      ${NSD_Check} $RmodeNativeRadio
    ${ElseIf} $RmodeAnswer == keep
      ${NSD_Check} $RmodeKeepRadio
    ${EndIf}
    ${NSD_CreateLabel} 0 116u 100% 24u ""
    Pop $CfgReportLabel
  ${EndIf}
  Call ReportShow
  nsDialogs::Show
FunctionEnd

; the check's report, and below it what happens with the config
Function ReportShow
  SendMessage $CfgReportText ${WM_SETTEXT} 0 "STR:"
  ${If} $R3 == 1
    ${If} $R4 == ""
      !insertmacro AppendReport $CfgReportText "$PLUGINSDIR\cfgreport-notused.txt"
    ${Else}
      !insertmacro AppendText $CfgReportText "$R4$\r$\n"
    ${EndIf}
    ${If} $CfgResult == 2
      ; nothing could be checked (the helper didn't run): no "instead",
      ; only what it answered
      !insertmacro AppendText $CfgReportText "$\r$\n"
    ${Else}
      ${If} $R5 == 1
      ${AndIf} $CfgMode == file
        !insertmacro AppendText $CfgReportText "$\r$\nYour WolfOSP settings there now ($HomeCfg) can't be used either.$\r$\n"
      ${EndIf}
      ${If} $CfgUse == keep
        !insertmacro AppendText $CfgReportText "$\r$\n________ Instead: your WolfOSP settings ($HomeCfg), checked ________$\r$\n$\r$\n"
      ${Else}
        !insertmacro AppendText $CfgReportText "$\r$\n________ Instead: WolfOSP's settings for a new player ________$\r$\n$\r$\n"
      ${EndIf}
    ${EndIf}
  ${EndIf}
  ${If} $R2 == ""
    !insertmacro AppendReport $CfgReportText "$PLUGINSDIR\cfgreport.txt"
  ${Else}
    !insertmacro AppendText $CfgReportText "$R2"
  ${EndIf}
  ${If} $CfgResult == 2
    StrCpy $0 "No config could be checked: your settings are left as they are."
  ${ElseIf} $R3 == 1
  ${AndIf} $CfgUse == keep
  ${AndIf} $CfgResult == 0
    StrCpy $0 "This file is not used: go Back to choose another, or Next to keep your WolfOSP settings as they are."
  ${ElseIf} $R3 == 1
  ${AndIf} $CfgUse == keep
    StrCpy $0 "This file is not used: go Back to choose another, or Next to go on with your WolfOSP settings, changed as shown below the line (the file there now is kept next to it)."
  ${ElseIf} $R3 == 1
    StrCpy $0 "This file is not used: go Back to choose another, or Next to start with WolfOSP's settings for a new player, shown below the line (a config there now is kept next to it)."
  ${ElseIf} $CfgResult == 0
  ${AndIf} $CfgUse == keep
    StrCpy $0 "Your WolfOSP settings stay as they are."
  ${ElseIf} ${FileExists} "$HomeCfg"
    StrCpy $0 "It goes to Documents\WolfOSP\osp\wolfconfig_mp.cfg. The config there now is kept next to it, with the time in its name."
  ${Else}
    StrCpy $0 "It goes to Documents\WolfOSP\osp\wolfconfig_mp.cfg."
  ${EndIf}
  SendMessage $CfgReportLabel ${WM_SETTEXT} 0 "STR:$0"
  SendMessage $CfgReportText ${EM_SETSEL} 0 0
  SendMessage $CfgReportText ${EM_SCROLLCARET} 0 0
FunctionEnd

; the r_mode to ask about, as the check just run wrote it
Function RmodeLoad
  StrCpy $RmodeText ""
  StrCpy $RmodeWindow ""
  ClearErrors
  FileOpen $0 "$PLUGINSDIR\rmode.txt" r
  ${If} ${Errors}
    Return	; nothing to ask
  ${EndIf}
  FileRead $0 $1
  ${TrimNewLines} "$1" $RmodeText
  FileRead $0 $1
  ${TrimNewLines} "$1" $RmodeWindow
  FileClose $0
FunctionEnd

; the answer, from the buttons; the config is checked again when its copy
; changes by it, so the page shows what is installed
Function RmodeRead
  StrCpy $RmodeAnswer ""
  StrCpy $1 ""
  ${NSD_GetState} $RmodeNativeRadio $0
  ${If} $0 = ${BST_CHECKED}
    StrCpy $RmodeAnswer native
    StrCpy $1 "--native"
  ${EndIf}
  ${NSD_GetState} $RmodeKeepRadio $0
  ${If} $0 = ${BST_CHECKED}
    StrCpy $RmodeAnswer keep
  ${EndIf}
  ${If} $1 != $RmodeArg
    StrCpy $RmodeArg $1
    Call CfgCheckRun
    Call ReportShow
  ${EndIf}
FunctionEnd

Function RmodeClicked
  Pop $0
  Call RmodeRead
FunctionEnd

; CfgCheckRun: the helper's check of $CfgIn into $PLUGINSDIR\wolfconfig_mp.cfg
; and cfgreport.txt: $CfgResult 0, 1 or 2, and $R2 the text shown instead of
; the report when the helper didn't run ("" when it did); rmode.txt is there
; when there is an r_mode to ask about (RmodeLoad)
Function CfgCheckRun
  Delete "$PLUGINSDIR\wolfconfig_mp.cfg"
  Delete "$PLUGINSDIR\cfgreport.txt"
  Delete "$PLUGINSDIR\rmode.txt"
  nsExec::Exec '"$Helper" cfgcheck "$CfgIn" "$PLUGINSDIR\wolfconfig_mp.cfg" "$PLUGINSDIR\cfgreport.txt" --mode "$PLUGINSDIR\rmode.txt" $RmodeArg $Compress $SoundPack'
  Pop $CfgResult
  StrCpy $R2 ""
  ${If} $CfgResult != 0
  ${AndIf} $CfgResult != 1
  ${AndIf} $CfgResult != 2
    ${If} $CfgIn == "$PLUGINSDIR\newplayer.cfg"
      StrCpy $R2 "WolfOSP's settings for a new player could not be checked (this setup's helper answered $CfgResult): no config is written."
    ${Else}
      StrCpy $R2 "$CfgIn could not be checked (this setup's helper answered $CfgResult): it is not used."
    ${EndIf}
    StrCpy $CfgResult 2
  ${EndIf}
FunctionEnd

Function ReportLeave
  ${If} $RmodeText != ""
    Call RmodeRead
    ${If} $RmodeAnswer == ""
      MessageBox MB_ICONEXCLAMATION|MB_OK "Choose whether to use Automatic (Native) or to keep r_mode $RmodeText."
      Abort
    ${EndIf}
  ${EndIf}
  ; (again: it may have been started since the config was read)
  Call WaitNotRunning
  ${If} $0 = 1
    Abort
  ${EndIf}
FunctionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "The game, the server, OSP and the README: the files of the win32 zip."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecShortcuts} "WolfOSP in the Start menu and on the desktop."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecLinks} "A click on a demo on wolfosp.com downloads it and plays it in WolfOSP. Only for your Windows user."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecPacks} "Sharper textures, clearer sounds. A pure server must allow them (this release's servers do)."
  !insertmacro PACK_DESCRIPTIONS
!insertmacro MUI_FUNCTION_DESCRIPTION_END

;--------------------------------
; Finish

; RtCW's pak file $R1 where WolfOSP looks for it (files.c FS_Startup):
; in GOG's and Steam's RtCW ($R2, $R3: sys_win32.c Sys_GogPath and
; Sys_SteamPath), the folder it is installed in, its home folder. $R0 1
; when it is in none
Function FinishFind
  ${If} ${FileExists} "$INSTDIR\main\$R1"
  ${OrIf} ${FileExists} "$DOCUMENTS\WolfOSP\main\$R1"
    Return
  ${EndIf}
  ${If} $R2 != ""
  ${AndIf} ${FileExists} "$R2\main\$R1"
    Return
  ${EndIf}
  ${If} $R3 != ""
  ${AndIf} ${FileExists} "$R3\main\$R1"
    Return
  ${EndIf}
  StrCpy $R0 1
FunctionEnd

; without the RtCW pak files WolfOSP can't start without (files.c
; FS_CheckPak0 and FS_CheckMPPaks: none were copied, or they couldn't be,
; and WolfOSP finds none elsewhere): where to put them, and no "Start
; WolfOSP", which would stop at once
Function FinishShow
  ReadRegStr $R2 HKLM "SOFTWARE\GOG.com\Games\1441704976" "PATH"
  ReadRegStr $R3 HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 9010" "InstallLocation"
  ${If} $R3 == ""
    ReadRegStr $R3 HKCU "Software\Valve\Steam" "SteamPath"
    ${If} $R3 == ""
      ReadRegStr $R3 HKCU "Software\Valve\Steam" "InstallPath"
    ${EndIf}
    ${If} $R3 != ""
      StrCpy $R3 "$R3\SteamApps\common\Return To Castle Wolfenstein"
    ${EndIf}
  ${EndIf}
  StrCpy $R0 0
  StrCpy $R1 "pak0.pk3"
  Call FinishFind
  ${For} $R4 0 5
    StrCpy $R1 "mp_pak$R4.pk3"
    Call FinishFind
  ${Next}
  ${If} $R0 = 1
    SendMessage $mui.FinishPage.Text ${WM_SETTEXT} 0 "STR:WolfOSP is installed, but it can't start yet: copy (don't move) the pak files of your RtCW's Main folder into $INSTDIR\main (README 2. names them)."
    ${NSD_Uncheck} $mui.FinishPage.Run
    ShowWindow $mui.FinishPage.Run ${SW_HIDE}
    ${NSD_SetFocus} $mui.FinishPage.ShowReadme
  ${EndIf}
FunctionEnd

;--------------------------------
; Uninstalling

!include "${WORK}\uninstall.nsh"

; $R0, a file's path in the folder: when it is there and in use, named in
; the details and added to $R2 (as far as the message holds; $R3 counts
; them all, $R7 those in $R2). A running program's file can't be opened
; for writing (renaming it would work), and one another program holds
; open without letting it be deleted can't be opened for deleting: either
; is a sharing violation. A read-only file can't be opened for writing at
; all: its read-only bit is off while it is tried (Delete takes it off
; too), and back after
Function un.CheckInUse
  ${IfNot} ${FileExists} "$INSTDIR\$R0"
    Return
  ${EndIf}
  System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR\$R0") i.R9'
  IntOp $9 $R9 & 1
  ${If} $R9 <> -1
  ${AndIf} $9 <> 0
    IntOp $9 $R9 & -2
    ${If} $9 = 0
      StrCpy $9 128	; (FILE_ATTRIBUTE_NORMAL: 0 would change nothing)
    ${EndIf}
    System::Call 'kernel32::SetFileAttributesW(w "$INSTDIR\$R0", i r9)'
  ${Else}
    StrCpy $R9 -1	; (nothing to put back)
  ${EndIf}
  ; (GENERIC_WRITE, then DELETE; sharing everything, OPEN_EXISTING)
  System::Call 'kernel32::CreateFileW(w "$INSTDIR\$R0", i 0x40000000, i 7, p 0, i 3, i 0, p 0) p.R4 ?e'
  Pop $R8
  ${If} $R4 P<> -1
    System::Call 'kernel32::CloseHandle(p R4)'
    System::Call 'kernel32::CreateFileW(w "$INSTDIR\$R0", i 0x10000, i 7, p 0, i 3, i 0, p 0) p.R4 ?e'
    Pop $R8
    ${If} $R4 P<> -1
      System::Call 'kernel32::CloseHandle(p R4)'
      StrCpy $R8 0
    ${EndIf}
  ${EndIf}
  ${If} $R9 <> -1
    System::Call 'kernel32::SetFileAttributesW(w "$INSTDIR\$R0", i R9)'
  ${EndIf}
  ; (ERROR_SHARING_VIOLATION, ERROR_LOCK_VIOLATION)
  ${If} $R8 <> 32
  ${AndIf} $R8 <> 33
    Return
  ${EndIf}
  DetailPrint "In use: $INSTDIR\$R0"
  IntOp $R3 $R3 + 1
  ; (the message, with the folder's name, within NSIS's 1024 characters)
  StrLen $R4 $R2
  StrLen $R8 $INSTDIR
  IntOp $R4 $R4 + $R8
  ${If} $R4 < 500
    StrCpy $R2 "$R2$\r$\n    $R0"
    IntOp $R7 $R7 + 1
  ${EndIf}
FunctionEnd

; $R0, a file's path in the folder: removed ($R1 1, and the file named in
; the details, when it is there and can't be)
Function un.DeleteFile
  ClearErrors
  Delete "$INSTDIR\$R0"
  ${If} ${Errors}
    DetailPrint "Could not remove: $INSTDIR\$R0"
    StrCpy $R1 1
  ${EndIf}
FunctionEnd

; What goes to the Recycle Bin, so that it can be brought back, all of it
; in one go (Windows asks once when the Recycle Bin can't take it):
; un.RecycleNew, un.RecycleAdd for each file or folder, un.Recycle
Var RecycleList	; the paths, each with a NUL after it, and one more NUL at the end
Var RecycleEnd	; where the next one goes

Function un.RecycleNew
  ; GPTR: zeroed memory. Room for RtCW's 15 pak files with paths as long as
  ; NSIS has them (1024 characters of 2 bytes, the NUL included)
  System::Call 'kernel32::GlobalAlloc(i 0x40, p 32768) p.s'
  Pop $RecycleList
  StrCpy $RecycleEnd $RecycleList
FunctionEnd

Function un.RecycleAdd	; $R0: a path
  ${If} $RecycleList P<> 0
    System::Call 'kernel32::lstrcpyW(p $RecycleEnd, w "$R0")'
    StrLen $R8 $R0
    IntOp $R8 $R8 + 1
    IntOp $R8 $R8 * 2
    IntPtrOp $RecycleEnd $RecycleEnd + $R8
  ${EndIf}
FunctionEnd

Function un.Recycle	; $5: what came of it, for a message
  ; SHFileOperationW, FO_DELETE (3) with FOF_ALLOWUNDO (0x40, to the
  ; Recycle Bin), FOF_NOCONFIRMATION (0x10) and FOF_WANTNUKEWARNING
  ; (0x4000: Windows asks first when the Recycle Bin can't take it).
  ; SHFILEOPSTRUCTW is packed on 32-bit Windows (shellapi.h, pshpack1), 30
  ; bytes: hwnd 0, wFunc 4, pFrom 8, pTo 12, fFlags 16 (2 bytes),
  ; fAnyOperationsAborted 18, hNameMappings 22, lpszProgressTitle 26
  System::Call 'kernel32::GlobalAlloc(i 0x40, p 30) p.r4'
  ; (equal: nothing was added, or there was no memory for it. A FO_DELETE
  ; without a path isn't left to Windows)
  ${If} $RecycleEnd P<> $RecycleList
  ${AndIf} $4 P<> 0
    System::Call '*$4(p $HWNDPARENT, i 3, p $RecycleList, p 0, &i2 0x4050)'
    System::Call 'shell32::SHFileOperationW(p r4) i.r5'
    StrCpy $5 "Windows answered $5"
  ${Else}
    StrCpy $5 "out of memory"
  ${EndIf}
  System::Call 'kernel32::GlobalFree(p r4)'
  System::Call 'kernel32::GlobalFree(p $RecycleList)'
FunctionEnd

; $R0, the name of one of RtCW's pak files: when the one in the folder's
; main is a copy this setup made, it is added to $R2 (how many) and $R3
; (their size, in KB), and with $R5 recycle to what goes to the Recycle
; Bin. The last line of the folder's list with the name counts: it must be
; the file's (un.PakLine), so RtCW's own file put there since isn't taken
; for the copy. A setup of 1.0.3 or 1.0.4 wrote only the name: $R7 1 then.
; $R5 count: the details name those that aren't the copies any more. $R5
; left: they don't, as they have already
Function un.CopiedPak
  Call un.PakLine
  ${If} $R8 == ""
    Return
  ${EndIf}
  ClearErrors
  FileOpen $R6 "$INSTDIR\${COPIED_LIST}" r
  ${If} ${Errors}
    Return
  ${EndIf}
  StrCpy $1 ""
  StrLen $2 "$R0 "
  ${Do}
    ClearErrors
    FileRead $R6 $3
    ${If} ${Errors}
      ${ExitDo}
    ${EndIf}
    ${un.TrimNewLines} "$3" $3
    StrCpy $4 $3 $2
    ${If} $3 == $R0
    ${OrIf} $4 == "$R0 "
      StrCpy $1 $3
    ${EndIf}
  ${Loop}
  FileClose $R6
  ${If} $1 == $R0
    StrCpy $R7 1
  ${ElseIf} $1 != $R8
    ${If} $1 != ""
    ${AndIf} $R5 == count
      DetailPrint "$INSTDIR\main\$R0 is kept: it isn't the copy WolfOSP's setup made (another size or time)."
    ${EndIf}
    Return
  ${EndIf}
  IntOp $R2 $R2 + 1
  IntOp $R9 $R9 / 1024
  IntOp $R3 $R3 + $R9
  ${If} $R5 == recycle
    StrCpy $R0 "$INSTDIR\main\$R0"
    Call un.RecycleAdd
  ${EndIf}
FunctionEnd

; un.CopiedPak for each of RtCW 1.41's pak files (nothing else, whatever
; the list says)
Function un.CopiedPaks
  StrCpy $R2 0
  StrCpy $R3 0
  StrCpy $R7 0
  StrCpy $R0 "pak0.pk3"
  Call un.CopiedPak
  StrCpy $R0 "mp_bin.pk3"
  Call un.CopiedPak
  ${For} $R4 0 5
    StrCpy $R0 "mp_pak$R4.pk3"
    Call un.CopiedPak
  ${Next}
  ${For} $R4 0 6
    StrCpy $R0 "mp_pakmaps$R4.pk3"
    Call un.CopiedPak
  ${Next}
FunctionEnd

; the RtCW files this setup copied: the player chooses whether they go too
; (No by default, and a silent uninstall keeps them): RtCW may be gone by
; now, and they the only copy. They are kept without asking when another
; program's .exe is in the folder: then RtCW was moved or installed into
; WolfOSP's folder, or WolfOSP's files were moved into RtCW's, and RtCW
; needs them
Function un.RemoveCopied
  StrCpy $R5 count
  Call un.CopiedPaks
  ${If} $R2 = 0
    Return
  ${EndIf}
  Call un.OtherExe
  ${If} $2 != ""
    DetailPrint "RtCW's pak files in $INSTDIR\main are kept: $2 is in $INSTDIR, so they may be RtCW's own."
    Return
  ${EndIf}
  IntOp $R3 $R3 / 1024
  StrCpy $1 ""
  ${If} $R7 = 1
    StrCpy $1 " An earlier setup noted only their names, so files of these names you put there yourself are counted too."
  ${EndIf}
  MessageBox MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2 "Remove RtCW's pak files from $INSTDIR\main as well ($R2 files, $R3 MB)? WolfOSP's setup copied them there from your RtCW.$1 If you don't have that RtCW any more, they may be your only copy.$\r$\n$\r$\nYes moves them to the Recycle Bin. No keeps them: a later WolfOSP can use them." /SD IDNO IDYES copied_remove
  DetailPrint "RtCW's pak files in $INSTDIR\main are kept."
  Return
copied_remove:
  DetailPrint "Moving RtCW's pak files in $INSTDIR\main to the Recycle Bin"
  Call un.RecycleNew
  StrCpy $R5 recycle
  Call un.CopiedPaks
  Call un.Recycle
  StrCpy $R5 left
  Call un.CopiedPaks
  ${If} $R2 > 0
    DetailPrint "  $R2 were not removed ($5)."
    MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "$R2 of RtCW's pak files in $INSTDIR\main were not removed: a program uses them, for example, or the removal was cancelled.$\r$\n$\r$\nQuit what uses them, then click Retry. Cancel leaves them there." /SD IDCANCEL IDRETRY copied_remove
    DetailPrint "RtCW's pak files left in $INSTDIR\main are kept."
  ${EndIf}
FunctionEnd

; Documents\WolfOSP, WolfOSP's home folder (sys_win32.c
; Sys_DefaultHomePath: CSIDL_PERSONAL\WolfOSP): the player's settings and
; configs, OSP player id (osp\ospkey.dat, README 5.5) and CD key (rtcwkey),
; downloaded maps, HD packs, demos, screenshots, a server's logs, stats
; and API key (by default ospstats\<port>\api_key.txt, README 5.4 and
; 5.6), which every WolfOSP of this Windows user uses. The player chooses
; whether it goes too (No by default, and a silent uninstall keeps
; it); it goes to the Recycle Bin, so that it can be brought back. $0: the
; folder Windows' entry for WolfOSP named before this uninstall, another
; install's when it isn't this one's, or ""

; $R0, a folder: $3 becomes it when a WolfOSP is installed there (the
; game, or a server's folder with its server only), $8 when RtCW or its
; pak files are there
Function un.HomeGameAt
  ${If} ${FileExists} "$R0\WolfOSP.x86.exe"
  ${OrIf} ${FileExists} "$R0\WolfOSPded.x86.exe"
    StrCpy $3 $R0
  ${EndIf}
  ${If} ${FileExists} "$R0\WolfMP.exe"
  ${OrIf} ${FileExists} "$R0\pak0.pk3"
  ${OrIf} ${FileExists} "$R0\mp_pak*.pk3"
    StrCpy $8 $R0
  ${EndIf}
FunctionEnd

Function un.RemoveHome
  ${If} $DOCUMENTS == ""
  ${OrIfNot} ${FileExists} "$DOCUMENTS\WolfOSP\*.*"
    Return
  ${EndIf}
  ; not with another WolfOSP installed in it (the setup takes a new or
  ; empty folder there, a zip may be unzipped there), which would go too:
  ; the one Windows' entry names (when its game is there: not a folder
  ; removed by hand), or one in the folder itself, in a folder of it or in
  ; a folder of that (the setup's Browse... adds \WolfOSP to the folder
  ; chosen). This install's is removed by now
  StrCpy $1 "$DOCUMENTS\WolfOSP\"
  StrLen $2 $1
  StrCpy $3 ""
  StrCpy $8 ""
  ${If} $0 != $INSTDIR
  ${AndIf} ${FileExists} "$0\WolfOSP.x86.exe"
    StrCpy $4 $0 $2
    ${If} $4 == $1
    ${OrIf} $0 == "$DOCUMENTS\WolfOSP"
      StrCpy $3 $0
    ${EndIf}
  ${EndIf}
  ${If} $3 == ""
    StrCpy $R0 "$DOCUMENTS\WolfOSP"
    Call un.HomeGameAt
  ${EndIf}
  ${If} $3 == ""
    FindFirst $4 $5 "$DOCUMENTS\WolfOSP\*"
    ${DoWhile} $5 != ""
      ${If} $5 != "."
      ${AndIf} $5 != ".."
        StrCpy $R0 "$DOCUMENTS\WolfOSP\$5"
        Call un.HomeGameAt
        ${If} $3 == ""
          ; (a file's name gives no folder: FindFirst finds nothing)
          FindFirst $6 $7 "$DOCUMENTS\WolfOSP\$5\*"
          ${DoWhile} $7 != ""
            ${If} $7 != "."
            ${AndIf} $7 != ".."
              StrCpy $R0 "$DOCUMENTS\WolfOSP\$5\$7"
              Call un.HomeGameAt
              ${If} $3 != ""
                ${ExitDo}
              ${EndIf}
            ${EndIf}
            FindNext $6 $7
          ${Loop}
          ${If} $6 != ""
            FindClose $6
          ${EndIf}
        ${EndIf}
        ${If} $3 != ""
          ${ExitDo}
        ${EndIf}
      ${EndIf}
      FindNext $4 $5
    ${Loop}
    ${If} $4 != ""
      FindClose $4
    ${EndIf}
  ${EndIf}
  ${If} $3 != ""
    DetailPrint "$DOCUMENTS\WolfOSP is kept: another WolfOSP is installed in $3."
    Return
  ${EndIf}
  StrCpy $1 ""
  ${If} $0 != ""
  ${AndIf} $0 != $INSTDIR
  ${AndIf} ${FileExists} "$0\WolfOSP.x86.exe"
    StrCpy $1 "$\r$\n$\r$\nThe WolfOSP in $0 uses it too."
  ${EndIf}
  ${If} $8 != ""
    StrCpy $1 "$1$\r$\n$\r$\nRtCW files are in it too, which may be your only copy: $8"
  ${EndIf}
  MessageBox MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2 "Remove $DOCUMENTS\WolfOSP as well? It holds what every WolfOSP of yours keeps: settings and configs, your OSP player id (without it your stats on the site start over) and CD key, downloaded maps, HD packs, demos, screenshots, a server's logs, stats and the stats site's API key.$1$\r$\n$\r$\nYes moves it to the Recycle Bin. No keeps it, for a later WolfOSP." /SD IDNO IDYES home_remove
  DetailPrint "$DOCUMENTS\WolfOSP is kept."
  Return
home_remove:
  ; (a WolfOSP started since would hold files there, or write its config
  ; there again when it quits)
  Call un.HomeWaitNotRunning
  ${If} $0 = 1
    DetailPrint "$DOCUMENTS\WolfOSP is kept."
    Return
  ${EndIf}
  DetailPrint "Moving $DOCUMENTS\WolfOSP to the Recycle Bin"
  Call un.RecycleNew
  StrCpy $R0 "$DOCUMENTS\WolfOSP"
  Call un.RecycleAdd
  Call un.Recycle
  ${If} ${FileExists} "$DOCUMENTS\WolfOSP\*.*"
    DetailPrint "  It was not removed, or not all of it ($5): what is left stays."
    MessageBox MB_ICONEXCLAMATION|MB_OK "$DOCUMENTS\WolfOSP was not removed, or not all of it: a file in it is in use, for example, or the removal was cancelled. What is left stays there." /SD IDOK
  ${EndIf}
FunctionEnd

Section "Uninstall"
  ; first whether a file is in use: by a WolfOSP server started from this
  ; folder, for example, whose window isn't the game's (un.WaitNotRunning),
  ; or by another program. Then nothing is removed, so that the install
  ; stays whole, until that has quit
  ${Do}
    StrCpy $R2 ""
    StrCpy $R3 0
    StrCpy $R7 0
    !insertmacro WOLFOSP_FILES un.CheckInUse
    ${If} $R3 = 0
      ${ExitDo}
    ${EndIf}
    ${If} $R3 > $R7
      IntOp $R4 $R3 - $R7
      StrCpy $R2 "$R2$\r$\n    and $R4 more (the details name them)"
    ${EndIf}
    MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "These WolfOSP files in $INSTDIR are in use, by a WolfOSP server started from this folder, for example, or another program:$\r$\n$R2$\r$\n$\r$\nQuit what uses them, then click Retry. Cancel removes nothing." /SD IDCANCEL IDRETRY +2
    Abort "Nothing was removed: some of WolfOSP's files are in use."
  ${Loop}

  StrCpy $R1 0
  !insertmacro WOLFOSP_FILES un.DeleteFile
  !insertmacro WOLFOSP_DIRS
  ; (one that came into use since: the list, the uninstaller and the
  ; entries stay, to run it again when that has quit)
  ${If} $R1 = 1
    MessageBox MB_ICONEXCLAMATION|MB_OK "Some of WolfOSP's files in $INSTDIR could not be removed: the details name them. Quit what uses them, then run the uninstaller again: it is kept for that." /SD IDOK
    Abort
  ${EndIf}
  ; (after the folders: a main that is a junction to RtCW's Main is gone
  ; then, and RtCW's files with it)
  Call un.RemoveCopied
  Delete "$INSTDIR\${COPIED_LIST}"
  Delete "$INSTDIR\Uninstall WolfOSP.exe"
  RMDir "$INSTDIR\main"
  RMDir "$INSTDIR"
  ; the demo links, the shortcuts and Windows' entry, each when it is this
  ; folder's: one in another folder, installed later, may have them now
  Call un.RemoveLinks
  ReadRegStr $0 HKCU "Software\WolfOSP" "Shortcuts"
  ${If} $0 == $INSTDIR
    Delete "$SMPROGRAMS\WolfOSP\WolfOSP.lnk"
    Delete "$SMPROGRAMS\WolfOSP\README.lnk"
    Delete "$SMPROGRAMS\WolfOSP\Uninstall WolfOSP.lnk"
    RMDir "$SMPROGRAMS\WolfOSP"
    Delete "$DESKTOP\WolfOSP.lnk"
    DeleteRegValue HKCU "Software\WolfOSP" "Shortcuts"
    DeleteRegKey /ifempty HKCU "Software\WolfOSP"
  ${EndIf}
  ReadRegStr $0 HKCU "${UNINST_KEY}" "InstallLocation"
  ${If} $0 == ""
  ${OrIf} $0 == $INSTDIR
    DeleteRegKey HKCU "${UNINST_KEY}"
  ${EndIf}
  ; last, once WolfOSP's files are gone
  Call un.RemoveHome
SectionEnd
