Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!define REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\NightCircuit.LuhGeekyTune"
!ifdef TEST_ROOT
  RequestExecutionLevel user
  !define APPROOT "${TEST_ROOT}\LuhGeekyTune"
  !define BUNDLE "${TEST_ROOT}\VST3\Luh Geeky Tune.vst3"
!else
  RequestExecutionLevel admin
  !define APPROOT "$PROGRAMFILES64\LuhGeekyTune"
  !define BUNDLE "$COMMONFILES64\VST3\Luh Geeky Tune.vst3"
!endif
Name "Luh Geeky Tune ${VERSION} x64"
OutFile "${DEST}"
BrandingText "Luh Geeky Tune   /   VST3 x64"
SetCompressor /SOLID lzma
SetCompressorDictSize 16
CRCCheck force
ShowInstDetails show
ShowUninstDetails show
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "Luh Geeky Tune VST3"
VIAddVersionKey /LANG=1033 "FileDescription" "Luh Geeky Tune Windows x64 Installer"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Luh Geeky Tune contributors, 2026"
!define MUI_ICON "${STAGE}\mark.ico"
!define MUI_UNICON "${STAGE}\mark.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\welcome.bmp"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Install Luh Geeky Tune"
!define MUI_WELCOMEPAGE_TEXT "Close FL Studio and other audio hosts first.$\r$\n$\r$\nSetup adds the 64-bit vocal effect and 168 presets to the system VST3 folder. The guide, license and source are included in Program Files\LuhGeekyTune.$\r$\n$\r$\nYour other vocal plug-ins and saved presets stay in place."
!define MUI_WELCOMEPAGE_TITLE_3LINES
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "Luh Geeky Tune is installed"
!define MUI_FINISHPAGE_TEXT "Open FL Studio and go to Options > Manage plugins > Find installed plugins.$\r$\n$\r$\nAdd Luh Geeky Tune to your vocal mixer insert. New instances start in Live. For existing songs, select Live to record.$\r$\n$\r$\nFor reverb after a limiter, see the quick start guide."
!define MUI_FINISHPAGE_SHOWREADME "${APPROOT}\Quick-Start.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Open the quick start guide"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Luh Geeky Tune needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  StrCpy $INSTDIR "${APPROOT}"
FunctionEnd

Section "Luh Geeky Tune"
  SetShellVarContext all
  SetOverwrite on
  SetOutPath "${APPROOT}"
  File "${STAGE}\Quick-Start.txt"
  File "${STAGE}\COPYING.txt"
  File "${STAGE}\LuhGeekyTune-Source.zip"
  SetOutPath "${BUNDLE}\Contents\x86_64-win"
  File "${STAGE}\Luh Geeky Tune.vst3"
  SetOutPath "${APPROOT}"
  WriteUninstaller "${APPROOT}\Uninstall.exe"
  !ifndef TEST_ROOT
    WriteRegStr HKLM "${REGKEY}" "DisplayName" "Luh Geeky Tune VST3 (x64)"
    WriteRegStr HKLM "${REGKEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${REGKEY}" "Publisher" "Night Circuit"
    WriteRegStr HKLM "${REGKEY}" "DisplayIcon" "${APPROOT}\Uninstall.exe"
    WriteRegStr HKLM "${REGKEY}" "InstallLocation" "${APPROOT}"
    WriteRegStr HKLM "${REGKEY}" "UninstallString" '$\"${APPROOT}\Uninstall.exe$\"'
    WriteRegDWORD HKLM "${REGKEY}" "EstimatedSize" ${SIZEKB}
    WriteRegDWORD HKLM "${REGKEY}" "NoModify" 1
    WriteRegDWORD HKLM "${REGKEY}" "NoRepair" 1
  !endif
SectionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  SetOutPath "$TEMP"
  ClearErrors
  Delete "${BUNDLE}\Contents\x86_64-win\Luh Geeky Tune.vst3"
  IfErrors fileBusy donePlugin
  fileBusy:
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Close any open audio hosts and retry." /SD IDCANCEL IDRETRY retry
    Abort
  retry:
    ClearErrors
    Delete "${BUNDLE}\Contents\x86_64-win\Luh Geeky Tune.vst3"
    IfErrors fileBusy donePlugin
  donePlugin:
  RMDir "${BUNDLE}\Contents\x86_64-win"
  RMDir "${BUNDLE}\Contents"
  RMDir "${BUNDLE}"
  Delete "${APPROOT}\Quick-Start.txt"
  Delete "${APPROOT}\COPYING.txt"
  Delete "${APPROOT}\LuhGeekyTune-Source.zip"
  Delete "${APPROOT}\Uninstall.exe"
  RMDir "${APPROOT}"
  !ifndef TEST_ROOT
    DeleteRegKey HKLM "${REGKEY}"
  !endif
SectionEnd

