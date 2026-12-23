; Per-user installer: no administrator rights needed.
; makensis -DSTAGE=<portable folder> -DOUT=<setup.exe> installer.nsi
Unicode true
Target amd64-unicode
!include "MUI2.nsh"
!include "FileFunc.nsh"
!define NAME "Loom Studio"
!ifndef VERSION
  !define VERSION "0.1.0"
!endif
!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\LoomStudio"

Name "${NAME} ${VERSION}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\Loom Studio"
InstallDirRegKey HKCU "${UNINST}" "InstallLocation"
RequestExecutionLevel user
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "CompanyName" "${NAME}"
VIAddVersionKey "FileDescription" "${NAME} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "AGPL-3.0"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\Loom Studio.exe"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; Loom starts the setup with /S /UPDATE and then closes. Wait for that, replace the files and start it again.
Var UPDATING
Function .onInit
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  IfErrors done
  StrCpy $UPDATING 1
  StrCpy $2 0
wait:
  IfFileExists "$INSTDIR\Loom Studio.exe" 0 done
  ClearErrors
  FileOpen $1 "$INSTDIR\Loom Studio.exe" a
  IfErrors busy
  FileClose $1
  Goto done
busy:
  Sleep 250
  IntOp $2 $2 + 1
  IntCmp $2 240 0 wait
  MessageBox MB_OK|MB_ICONEXCLAMATION "Loom Studio is still open, so it was not updated. Close it and try again."
  Abort
done:
FunctionEnd

Function .onInstSuccess
  StrCmp $UPDATING 1 0 +2
  Exec '"$INSTDIR\Loom Studio.exe"'
FunctionEnd

Section "Loom Studio" Main
  SectionIn RO
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*.*"
  CreateShortCut "$SMPROGRAMS\Loom Studio.lnk" "$INSTDIR\Loom Studio.exe"
  WriteRegStr HKCU "Software\Classes\.loom" "" "LoomStudio.Project"
  WriteRegStr HKCU "Software\Classes\LoomStudio.Project" "" "Loom Studio project"
  WriteRegStr HKCU "Software\Classes\LoomStudio.Project\DefaultIcon" "" "$INSTDIR\Loom Studio.exe,0"
  WriteRegStr HKCU "Software\Classes\LoomStudio.Project\shell\open\command" "" '"$INSTDIR\Loom Studio.exe" "%1"'
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${UNINST}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\Loom Studio.exe"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
SectionEnd

Section "Desktop shortcut" Desktop
  StrCmp $UPDATING 1 +2 ; it may have been deleted on purpose
  CreateShortCut "$DESKTOP\Loom Studio.lnk" "$INSTDIR\Loom Studio.exe"
SectionEnd

; Removes only what was installed. Projects, settings and added samples stay.
Section "Uninstall"
  Delete "$INSTDIR\Loom Studio.exe"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\THIRD-PARTY.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\content"
  Delete "$INSTDIR\demo\Night Thread.loom"
  RMDir "$INSTDIR\demo"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Loom Studio.lnk"
  Delete "$DESKTOP\Loom Studio.lnk"
  DeleteRegKey HKCU "Software\Classes\.loom"
  DeleteRegKey HKCU "Software\Classes\LoomStudio.Project"
  DeleteRegKey HKCU "${UNINST}"
SectionEnd
