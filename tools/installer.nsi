; Makes "AS1 Setup x.y.z.exe" for 64 and 32 bit. No administrator needed: it installs for the current user only.
;   makensis -INPUTCHARSET UTF8 -DVERSION=0.34.0 -DEXE64="AS1 64 Bit.exe" -DEXE32="AS1 32 Bit.exe" -DOUT="AS1 Setup.exe" tools/installer.nsi
; Songs, settings and backups are never touched, neither by installing nor by removing.
Unicode true
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include FileFunc.nsh

!define APP "AS1"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AS1"

Name "${APP} ${VERSION}"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\AS1"
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
BrandingText "AS1 ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1031 ProductName "${APP}"
VIAddVersionKey /LANG=1031 CompanyName "M4NU"
VIAddVersionKey /LANG=1031 FileDescription "AS1 Setup"
VIAddVersionKey /LANG=1031 FileVersion "${VERSION}"
VIAddVersionKey /LANG=1031 ProductVersion "${VERSION}"
VIAddVersionKey /LANG=1031 LegalCopyright "M4NU"

!define MUI_ICON "..\assets\icon.ico"
!define MUI_UNICON "..\assets\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "..\assets\side.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "..\assets\head.bmp"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\AS1.exe"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "German"

; A running AS1 may hold a song that is not saved. It is asked for, never closed.
!macro WaitUntilClosed un
Function ${un}waitUntilClosed
  again:
    IfFileExists "$INSTDIR\AS1.exe" 0 done
    ClearErrors
    FileOpen $0 "$INSTDIR\AS1.exe" a
    IfErrors 0 free
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "AS1 läuft noch. Bitte speichern und schließen, dann auf Wiederholen klicken." /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Quit
  free:
    FileClose $0
  done:
FunctionEnd
!macroend
!insertmacro WaitUntilClosed ""
!insertmacro WaitUntilClosed "un."

Function .onInit
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "AS1 braucht Windows 10 oder neuer." /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
FunctionEnd

Section "AS1" SecMain
  SectionIn RO
  Call waitUntilClosed
  SetOutPath "$INSTDIR"
  ${If} ${RunningX64}
    File "/oname=AS1.exe" "${EXE64}"
  ${Else}
    File "/oname=AS1.exe" "${EXE32}"
  ${EndIf}
  File "..\Lizenzen.txt"
  WriteUninstaller "$INSTDIR\Entfernen.exe"
  CreateShortcut "$SMPROGRAMS\AS1.lnk" "$INSTDIR\AS1.exe"

  WriteRegStr HKCU "${UNKEY}" "DisplayName" "AS1"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "M4NU"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\AS1.exe"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Entfernen.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Entfernen.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" $0
SectionEnd

Section "Projekte (.m4nu, .as1) per Doppelklick öffnen"
  WriteRegStr HKCU "Software\Classes\.as1" "" "AS1.Projekt"
  WriteRegStr HKCU "Software\Classes\.m4nu" "" "AS1.Projekt"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt" "" "AS1 Projekt"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\DefaultIcon" "" "$INSTDIR\AS1.exe,0"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\shell\open\command" "" '"$INSTDIR\AS1.exe" "%1"'
  ${RefreshShellIcons}
SectionEnd

Section /o "Symbol auf dem Desktop"
  CreateShortcut "$DESKTOP\AS1.lnk" "$INSTDIR\AS1.exe"
SectionEnd

Section "Uninstall"
  Call un.waitUntilClosed
  Delete "$INSTDIR\AS1.exe"
  Delete "$INSTDIR\Lizenzen.txt"
  Delete "$INSTDIR\Entfernen.exe"
  RMDir "$INSTDIR" ; only when empty: whatever else lies there stays
  Delete "$SMPROGRAMS\AS1.lnk"
  Delete "$DESKTOP\AS1.lnk"
  ReadRegStr $0 HKCU "Software\Classes\.m4nu" ""
  ${If} $0 == "AS1.Projekt"
    DeleteRegKey HKCU "Software\Classes\.m4nu"
  ${EndIf}
  ReadRegStr $0 HKCU "Software\Classes\.as1" ""
  ${If} $0 == "AS1.Projekt"
    DeleteRegKey HKCU "Software\Classes\.as1"
  ${EndIf}
  DeleteRegKey HKCU "Software\Classes\AS1.Projekt"
  DeleteRegKey HKCU "${UNKEY}"
  ${RefreshShellIcons}
SectionEnd
