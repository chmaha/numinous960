; Numinous960 Windows installer (NSIS 3)
; Copyright (C) 2026 chmaha, GPL-3.0-or-later

Unicode true
!include "MUI2.nsh"
!include "x64.nsh"

!ifndef VERSION
  !define VERSION "1.0.2"
!endif
!ifndef STAGE
  !error "STAGE must point at the staged files"
!endif
!ifndef OUTFILE
  !define OUTFILE "Numinous960-${VERSION}-windows-x64.exe"
!endif

Name "Numinous960 ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$COMMONFILES64\VST3"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails show
BrandingText "Numinous960 ${VERSION}"

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Numinous960"
!define DATA_DIR "$COMMONPROGRAMDATA\Numinous960"

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Numinous960 needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "VST3 plug-in" SecVST3
  SetOutPath "$COMMONFILES64\VST3"
  File /r "${STAGE}\Numinous960.vst3"
SectionEnd

Section "CLAP plug-in" SecCLAP
  SetOutPath "$COMMONFILES64\CLAP"
  File "${STAGE}\Numinous960.clap"
SectionEnd

Section "-Documents" SecData
  SetShellVarContext all
  SetOutPath "${DATA_DIR}"
  File "${STAGE}\LICENSE.txt"
  File "${STAGE}\THIRD_PARTY_NOTICES.md"
  File /nonfatal "${STAGE}\Numinous960 Manual.pdf"
  File "${STAGE}\Vapor960.irdata"
  WriteUninstaller "${DATA_DIR}\Uninstall Numinous960.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "Numinous960"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "chmaha"
  WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "https://github.com/chmaha/numinous960"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"${DATA_DIR}\Uninstall Numinous960.exe"'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVST3} "Numinous960.vst3 in Common Files\VST3"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCLAP} "Numinous960.clap in Common Files\CLAP"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetShellVarContext all
  RMDir /r "$COMMONFILES64\VST3\Numinous960.vst3"
  Delete "$COMMONFILES64\CLAP\Numinous960.clap"
  Delete "${DATA_DIR}\LICENSE.txt"
  Delete "${DATA_DIR}\THIRD_PARTY_NOTICES.md"
  Delete "${DATA_DIR}\Numinous960 Manual.pdf"
  Delete "${DATA_DIR}\Vapor960.irdata"
  Delete "${DATA_DIR}\Uninstall Numinous960.exe"
  RMDir "${DATA_DIR}"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
