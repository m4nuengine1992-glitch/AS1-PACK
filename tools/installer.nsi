; Makes "AS1 PACK Setup x.y.z.exe" for 64 and 32 bit. No administrator needed: it installs for the current user only.
;   makensis -INPUTCHARSET UTF8 -DVERSION=0.34.0 -DEXE64="AS1 PACK 64 Bit.exe" -DEXE32="AS1 PACK 32 Bit.exe" -DOUT="AS1 PACK Setup.exe" tools/installer.nsi
; Songs, settings and backups are never touched, neither by installing nor by removing.
Unicode true
; A setup is made to be handed out, so it never contains a program with ASIO.
!system 'cmake "-DEXE=${EXE64}" -P no-asio.cmake' = 0
!system 'cmake "-DEXE=${EXE32}" -P no-asio.cmake' = 0
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include FileFunc.nsh

!define APP "AS1 PACK"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AS1" ; as before the name got its second word, so an update replaces the old entry

Var old ; where AS1 up to 0.50.0 is installed

Name "${APP} ${VERSION}"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\AS1 PACK"
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
BrandingText "AS1 PACK ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1031 ProductName "${APP}"
VIAddVersionKey /LANG=1031 CompanyName "M4NU"
VIAddVersionKey /LANG=1031 FileDescription "AS1 PACK Setup"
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
!define MUI_FINISHPAGE_RUN "$INSTDIR\AS1 PACK.exe"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "German"

; A running AS1 PACK may hold a song that is not saved. It is asked for, never closed.
!macro WaitUntilClosed un
Function ${un}waitUntilClosed
  StrCpy $1 "$INSTDIR\AS1 PACK.exe"
  again:
    IfFileExists $1 0 next
    ClearErrors
    FileOpen $0 $1 a
    IfErrors 0 free
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "AS1 PACK läuft noch. Bitte speichern und schließen, dann auf Wiederholen klicken." /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Quit
  free:
    FileClose $0
  next:
    StrCmp $1 "$old\AS1.exe" done
    StrCpy $1 "$old\AS1.exe" ; the old name
    Goto again
  done:
FunctionEnd
!macroend
!insertmacro WaitUntilClosed ""
!insertmacro WaitUntilClosed "un."

Function .onInit
  ReadRegStr $old HKCU "${UNKEY}" "InstallLocation"
  ${If} $old == ""
    StrCpy $old "$LOCALAPPDATA\Programs\AS1"
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "AS1 PACK braucht Windows 10 oder neuer." /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
FunctionEnd

; Up to 0.50.0 the program was called AS1 and had its own folder. Only the files of the installer go.
Function removeOldName
  IfFileExists "$old\AS1.exe" 0 shortcuts
    Delete "$old\AS1.exe"
    Delete "$old\Lizenzen.txt"
    Delete "$old\Entfernen.exe"
    RMDir "$old" ; only when empty
  shortcuts:
  Delete "$SMPROGRAMS\AS1.lnk"
  IfFileExists "$DESKTOP\AS1.lnk" 0 done
    Delete "$DESKTOP\AS1.lnk"
    CreateShortcut "$DESKTOP\AS1 PACK.lnk" "$INSTDIR\AS1 PACK.exe"
  done:
FunctionEnd

Section "AS1 PACK" SecMain
  SectionIn RO
  Call waitUntilClosed
  Call removeOldName
  SetOutPath "$INSTDIR"
  ${If} ${RunningX64}
    File "/oname=AS1 PACK.exe" "${EXE64}"
  ${Else}
    File "/oname=AS1 PACK.exe" "${EXE32}"
  ${EndIf}
  File "..\Lizenzen.txt"
  WriteUninstaller "$INSTDIR\Entfernen.exe"
  CreateShortcut "$SMPROGRAMS\AS1 PACK.lnk" "$INSTDIR\AS1 PACK.exe"

  WriteRegStr HKCU "${UNKEY}" "DisplayName" "AS1 PACK"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "M4NU"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\AS1 PACK.exe"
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
  WriteRegStr HKCU "Software\Classes\AS1.Projekt" "" "AS1 PACK Projekt"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\DefaultIcon" "" "$INSTDIR\AS1 PACK.exe,0"
  WriteRegStr HKCU "Software\Classes\AS1.Projekt\shell\open\command" "" '"$INSTDIR\AS1 PACK.exe" "%1"'
  ${RefreshShellIcons}
SectionEnd

Section /o "Symbol auf dem Desktop"
  CreateShortcut "$DESKTOP\AS1 PACK.lnk" "$INSTDIR\AS1 PACK.exe"
SectionEnd

Section "Uninstall"
  Call un.waitUntilClosed
  Delete "$INSTDIR\AS1 PACK.exe"
  Delete "$INSTDIR\Lizenzen.txt"
  Delete "$INSTDIR\Entfernen.exe"
  RMDir "$INSTDIR" ; only when empty: whatever else lies there stays
  Delete "$SMPROGRAMS\AS1 PACK.lnk"
  Delete "$DESKTOP\AS1 PACK.lnk"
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
