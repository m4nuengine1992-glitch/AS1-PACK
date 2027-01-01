; Makes "AS1 PAC Setup x.y.z.exe" for 64 and 32 bit. No administrator needed: it installs for the current user only.
;   makensis -INPUTCHARSET UTF8 -DVERSION=0.34.0 -DEXE64="AS1 PAC 64 Bit.exe" -DEXE32="AS1 PAC 32 Bit.exe" -DOUT="AS1 PAC Setup.exe" tools/installer.nsi
; Songs, settings and backups are never touched, neither by installing nor by removing.
Unicode true
; A setup is made to be handed out, so it never contains a program with ASIO.
!system 'cmake "-DEXE=${EXE64}" -P no-asio.cmake' = 0
!system 'cmake "-DEXE=${EXE32}" -P no-asio.cmake' = 0
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include FileFunc.nsh
!include LogicLib.nsh

!define APP "AS1 PAC"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AS1" ; never changes with the name, so an update replaces the old entry

; What the program was called before: AS1 up to 0.50.0, AS1 PACK up to 0.58.0
!macro ForOldNames what
  !insertmacro ${what} "AS1"
  !insertmacro ${what} "AS1 PACK"
!macroend

Var old ; where the last version is installed

Name "${APP} ${VERSION}"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\AS1 PAC"
SetCompressor /SOLID lzma
; Groesser als ein Programm, damit die Instrumente in 64 und 32 Bit nur einmal zaehlen.
SetCompressorDictSize 128
ManifestDPIAware true
ManifestSupportedOS all
BrandingText "AS1 PAC ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1031 ProductName "${APP}"
VIAddVersionKey /LANG=1031 CompanyName "FINSTA AUDIOWORKS"
VIAddVersionKey /LANG=1031 FileDescription "AS1 PAC Setup"
VIAddVersionKey /LANG=1031 FileVersion "${VERSION}"
VIAddVersionKey /LANG=1031 ProductVersion "${VERSION}"
VIAddVersionKey /LANG=1031 LegalCopyright "(c) 2026 Manuel Steinke (FINSTA AUDIOWORKS)"

!define MUI_ICON "..\assets\icon.ico"
!define MUI_UNICON "..\assets\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "..\assets\side.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "..\assets\head.bmp"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\AS1 PAC.exe"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "German"

; A running AS1 PAC may hold a song that is not saved. It is asked for, never closed.
!macro WaitFor file name
  !define ID ${__COUNTER__}
  again${ID}:
    IfFileExists "${file}" 0 next${ID}
    ClearErrors
    FileOpen $0 "${file}" a
    IfErrors 0 free${ID}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${name} läuft noch. Bitte speichern und schließen, dann auf Wiederholen klicken." /SD IDCANCEL IDRETRY again${ID}
    SetErrorLevel 2
    Quit
  free${ID}:
    FileClose $0
  next${ID}:
  !undef ID
!macroend
!macro WaitForOld name
  !insertmacro WaitFor "$old\${name}.exe" "${name}"
!macroend

Function waitUntilClosed
  !insertmacro WaitFor "$INSTDIR\${APP}.exe" "${APP}"
  !insertmacro ForOldNames WaitForOld
FunctionEnd

Function un.waitUntilClosed
  !insertmacro WaitFor "$INSTDIR\${APP}.exe" "${APP}"
FunctionEnd

Function .onInit
  ReadRegStr $old HKCU "${UNKEY}" "InstallLocation"
  ${If} $old == ""
    StrCpy $old "$LOCALAPPDATA\Programs\AS1"
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "AS1 PAC braucht Windows 10 oder neuer." /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
FunctionEnd

; The old names had folders of their own. Only the files of the installer go.
!macro RemoveOld name
  ${If} ${FileExists} "$old\${name}.exe"
    Delete "$old\${name}.exe"
    Delete "$old\Lizenzen.txt"
    Delete "$old\Entfernen.exe"
    RMDir "$old" ; only when empty
  ${EndIf}
  Delete "$SMPROGRAMS\${name}.lnk"
  ${If} ${FileExists} "$DESKTOP\${name}.lnk"
    Delete "$DESKTOP\${name}.lnk"
    CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\${APP}.exe"
  ${EndIf}
!macroend

Function removeOldNames
  !insertmacro ForOldNames RemoveOld
FunctionEnd

Section "AS1 PAC" SecMain
  SectionIn RO
  Call waitUntilClosed
  Call removeOldNames
  SetOutPath "$INSTDIR"
  ${If} ${RunningX64}
    File "/oname=AS1 PAC.exe" "${EXE64}"
  ${Else}
    File "/oname=AS1 PAC.exe" "${EXE32}"
  ${EndIf}
  File "..\Lizenzen.txt"
  WriteUninstaller "$INSTDIR\Entfernen.exe"
  CreateShortcut "$SMPROGRAMS\AS1 PAC.lnk" "$INSTDIR\AS1 PAC.exe"

  WriteRegStr HKCU "${UNKEY}" "DisplayName" "AS1 PAC"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "FINSTA AUDIOWORKS"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\AS1 PAC.exe"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Entfernen.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Entfernen.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" $0
SectionEnd

Section "AS1-PAC-Projekte per Doppelklick öffnen"
  WriteRegStr HKCU "Software\Classes\.as1" "" "AS1.Projekt"
  WriteRegStr HKCU "Software\Classes\.m4nu" "" "AS1.Projekt"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt" "" "AS1 PAC Projekt"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\DefaultIcon" "" "$INSTDIR\AS1 PAC.exe,0"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\shell\open\command" "" '"$INSTDIR\AS1 PAC.exe" "%1"'
  ${RefreshShellIcons}
SectionEnd

Section /o "Symbol auf dem Desktop"
  CreateShortcut "$DESKTOP\AS1 PAC.lnk" "$INSTDIR\AS1 PAC.exe"
SectionEnd

Section "Uninstall"
  Call un.waitUntilClosed
  Delete "$INSTDIR\AS1 PAC.exe"
  Delete "$INSTDIR\Lizenzen.txt"
  Delete "$INSTDIR\Entfernen.exe"
  RMDir "$INSTDIR" ; only when empty: whatever else lies there stays
  Delete "$SMPROGRAMS\AS1 PAC.lnk"
  Delete "$DESKTOP\AS1 PAC.lnk"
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
