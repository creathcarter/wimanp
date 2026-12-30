; WimAnp installer (NSIS 3, Unicode). This file is UTF-8 with a byte-order mark, which
; NSIS needs to read the accented letter in the authors' names correctly; keep it when editing.
; Built by scripts/make-installer.sh, which passes
;   /DVERSION=<x.y>  /DSRC=<staged portable folder>  /DOUT=<setup exe>  /DROOT=<repo root>
;
; Installs for the current user only (no administrator rights), which matches the
; player's own per-user Explorer integration: files in %LOCALAPPDATA%\Programs\WimAnp,
; settings in %APPDATA%\WimAnp (there is no portable.txt in an installed copy).

Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "StrFunc.nsh"
${Using:StrFunc} UnStrStr

!define APP "WimAnp"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP}"

Name "${APP} ${VERSION}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\${APP}"
InstallDirRegKey HKCU "${UNINST_KEY}" "InstallLocation"
RequestExecutionLevel user
SetCompressor /SOLID lzma

VIProductVersion "${VERSION}.0.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Copyright 2026 Creath Carter and Fablé Cinco-Dos"

!define MUI_ICON "${ROOT}\assets\icons\wimanp.ico"
!define MUI_UNICON "${ROOT}\assets\icons\wimanp.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\wimanp.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start ${APP}"

; The note about the Windows SmartScreen warning that unsigned programs get sits between the
; first line and the rest of the usual welcome text. The wording is the authors'; keep it as written.
!define MUI_WELCOMEPAGE_TEXT "Setup will guide you through the installation of $(^NameDA).$\r$\n$\r$\nThe installation of WimAnp may produce a warning from Windows $\"Smart Screen$\" about the legitimacy of this application.  It is safe to accept the installation of WimAnp, and these warnings are a product of Microsofts attempt at fear-mongering.  Microsoft and Windows are not trustworthy authorities for open-source software or its security.  Always use a virus scanner.$\r$\n$\r$\nIt is recommended that you close all other applications before starting Setup. This will make it possible to update relevant system files without having to reboot your computer.$\r$\n$\r$\n$_CLICK"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${ROOT}\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; The player holds this mutex while it runs; its files cannot be replaced until it is closed.
!macro CheckRunning
  retry:
  System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "Local\WimAnp.SingleInstance") p .r0'
  ${If} $0 P<> 0
    System::Call 'kernel32::CloseHandle(p r0)'
    IfSilent 0 +2
      Abort
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${APP} is running. Close it (right-click its tray icon and choose Exit), then choose Retry." IDRETRY retry
    Abort
  ${EndIf}
!macroend

Function .onInit
  !insertmacro CheckRunning
FunctionEnd

Function un.onInit
  !insertmacro CheckRunning
FunctionEnd

Section "${APP} (required)" SecMain
  SectionIn RO
  SetOutPath "$INSTDIR"
  File "${SRC}\wimanp.exe"
  File "${SRC}\NotoSans-Regular.ttf"
  File "${SRC}\OFL.txt"
  File "${SRC}\wimanp.png"
  File "${SRC}\wimanp.ico"
  File "${SRC}\logo_text.png"
  File "${SRC}\README.md"
  SetOutPath "$INSTDIR\licenses"
  File "${SRC}\licenses\*.*"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "Creath Carter and Fablé Cinco-Dos"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\wimanp.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegStr HKCU "${UNINST_KEY}" "URLInfoAbout" "https://www.github.com/creathcarter/wimanp"
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "Start Menu shortcut" SecStart
  CreateShortcut "$SMPROGRAMS\${APP}.lnk" "$INSTDIR\wimanp.exe"
SectionEnd

Section /o "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\wimanp.exe"
SectionEnd

Section "Uninstall"
  ; Remove the Explorer integration only if it points at this copy (a portable copy
  ; elsewhere may have registered itself instead).
  ReadRegStr $0 HKCU "Software\Classes\WimAnp.AudioFile\shell\open\command" ""
  ${UnStrStr} $1 "$0" "$INSTDIR\"
  ${If} $1 != ""
    ExecWait '"$INSTDIR\wimanp.exe" --unregister-shell'
  ${EndIf}

  Delete "$SMPROGRAMS\${APP}.lnk"
  Delete "$DESKTOP\${APP}.lnk"
  Delete "$INSTDIR\wimanp.exe"
  Delete "$INSTDIR\NotoSans-Regular.ttf"
  Delete "$INSTDIR\OFL.txt"
  Delete "$INSTDIR\wimanp.png"
  Delete "$INSTDIR\wimanp.ico"
  Delete "$INSTDIR\logo_text.png"
  Delete "$INSTDIR\README.md"
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINST_KEY}"
  ; Settings and the saved playlist in %APPDATA%\WimAnp are left in place.
SectionEnd
