; Ein Installer für 32 und 64 Bit. Eigene Presets und Projekte werden nie angefasst.
; makensis -INPUTCHARSET UTF8 -DVERSION=1.1.0 -DDIR32=<Ordner> -DDIR64=<Ordner> -DOUT=<Setup.exe> tools/setup.nsi
Unicode true
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include FileFunc.nsh

!define APP "Master Channel"
!define BUNDLE "M4NN4M Master Channel.vst3"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\M4NN4M-MasterChannel"

Name "${APP}"
OutFile "${OUT}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
BrandingText "M4NN4M"
ShowInstDetails nevershow
ShowUninstDetails nevershow

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1031 ProductName "${APP}"
VIAddVersionKey /LANG=1031 CompanyName "M4NN4M"
VIAddVersionKey /LANG=1031 FileDescription "${APP} Setup"
VIAddVersionKey /LANG=1031 FileVersion "${VERSION}"
VIAddVersionKey /LANG=1031 ProductVersion "${VERSION}"
VIAddVersionKey /LANG=1031 LegalCopyright "M4NN4M"

!define MUI_ICON "setup\icon.ico"
!define MUI_UNICON "setup\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "setup\side.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "setup\side.bmp"
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_WELCOMEPAGE_TITLE "${APP}"
!define MUI_WELCOMEPAGE_TEXT "$(welcome)"
!define MUI_FINISHPAGE_TITLE "$(doneTitle)"
!define MUI_FINISHPAGE_TEXT "$(done)"
!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_PRE skipOn32
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "German"

LangString welcome ${LANG_GERMAN} "Das Plugin wird automatisch in den richtigen Ordner für deine DAW installiert.$\r$\n$\r$\nBitte schließe vorher deine DAW."
LangString welcome ${LANG_ENGLISH} "The plugin is installed into the right folder for your DAW automatically.$\r$\n$\r$\nPlease close your DAW first."
LangString doneTitle ${LANG_GERMAN} "Fertig"
LangString doneTitle ${LANG_ENGLISH} "Done"
LangString done ${LANG_GERMAN} "Starte deine DAW und suche nach M4NN4M Master Channel.$\r$\n$\r$\nTaucht es nicht auf, lass die DAW einmal nach neuen Plugins suchen."
LangString done ${LANG_ENGLISH} "Start your DAW and look for M4NN4M Master Channel.$\r$\n$\r$\nIf it does not show up, let the DAW scan for new plugins once."
LangString extra32 ${LANG_GERMAN} "Zusätzlich für alte 32-Bit-DAWs"
LangString extra32 ${LANG_ENGLISH} "Also for old 32-bit DAWs"
LangString inUse ${LANG_GERMAN} "Das Plugin wird gerade benutzt. Bitte schließe deine DAW und klicke auf Wiederholen."
LangString inUse ${LANG_ENGLISH} "The plugin is in use. Please close your DAW and click Retry."
LangString needs10 ${LANG_GERMAN} "${APP} braucht Windows 10 oder neuer."
LangString needs10 ${LANG_ENGLISH} "${APP} needs Windows 10 or later."

Var home

; $0 ist die Plugin-Datei. Erst prüfen, dann ersetzen, damit nie ein halbes Plugin liegen bleibt.
!macro WaitFree un
Function ${un}waitFree
  again:
    IfFileExists "$0" 0 free
    ClearErrors
    FileOpen $1 "$0" a
    IfErrors 0 close
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(inUse)" /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Quit
  close:
    FileClose $1
  free:
FunctionEnd
!macroend
!insertmacro WaitFree ""
!insertmacro WaitFree "un."

!macro SetHome
  ${If} ${RunningX64}
    SetRegView 64
    StrCpy $home "$PROGRAMFILES64\M4NN4M\${APP}"
  ${Else}
    StrCpy $home "$PROGRAMFILES32\M4NN4M\${APP}"
  ${EndIf}
!macroend

Section "${APP}" SecMain
  SectionIn RO
  ${If} ${RunningX64}
    StrCpy $0 "$COMMONFILES64\VST3\${BUNDLE}\Contents\x86_64-win\${BUNDLE}"
    Call waitFree
    RMDir /r "$COMMONFILES64\VST3\${BUNDLE}"
    SetOutPath "$COMMONFILES64\VST3\${BUNDLE}"
    File /r "${DIR64}\${BUNDLE}\*"
  ${Else}
    StrCpy $0 "$COMMONFILES32\VST3\${BUNDLE}\Contents\x86-win\${BUNDLE}"
    Call waitFree
    RMDir /r "$COMMONFILES32\VST3\${BUNDLE}"
    SetOutPath "$COMMONFILES32\VST3\${BUNDLE}"
    File /r "${DIR32}\${BUNDLE}\*"
  ${EndIf}
  SetOutPath "$home"
  File "/oname=Schriftlizenz.txt" "..\Assets\fonts\Inter-LICENSE.txt"
  File "setup\icon.ico"
  WriteUninstaller "$home\Uninstall.exe"
  WriteRegStr HKLM "${UNKEY}" "DisplayName" "${APP}"
  WriteRegStr HKLM "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNKEY}" "Publisher" "M4NN4M"
  WriteRegStr HKLM "${UNKEY}" "DisplayIcon" "$home\icon.ico"
  WriteRegStr HKLM "${UNKEY}" "InstallLocation" "$home"
  WriteRegStr HKLM "${UNKEY}" "UninstallString" '"$home\Uninstall.exe"'
  WriteRegStr HKLM "${UNKEY}" "QuietUninstallString" '"$home\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNKEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNKEY}" "EstimatedSize" 10500
SectionEnd

Section /o "$(extra32)" Sec32
  StrCpy $0 "$COMMONFILES32\VST3\${BUNDLE}\Contents\x86-win\${BUNDLE}"
  Call waitFree
  RMDir /r "$COMMONFILES32\VST3\${BUNDLE}"
  SetOutPath "$COMMONFILES32\VST3\${BUNDLE}"
  File /r "${DIR32}\${BUNDLE}\*"
SectionEnd

Function .onInit
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "$(needs10)" /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
  !insertmacro SetHome
  ; Setup.exe /S /32BIT installiert ohne Fenster beide Versionen.
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/32BIT" $R1
  ${IfNot} ${Errors}
  ${AndIf} ${RunningX64}
    SectionSetFlags ${Sec32} ${SF_SELECTED}
  ${EndIf}
FunctionEnd

; Auf 32-Bit-Windows gibt es nichts auszuwählen.
Function skipOn32
  ${IfNot} ${RunningX64}
    Abort
  ${EndIf}
FunctionEnd

Function un.onInit
  !insertmacro SetHome
FunctionEnd

Section "Uninstall"
  StrCpy $0 "$COMMONFILES32\VST3\${BUNDLE}\Contents\x86-win\${BUNDLE}"
  Call un.waitFree
  ${If} ${RunningX64}
    StrCpy $0 "$COMMONFILES64\VST3\${BUNDLE}\Contents\x86_64-win\${BUNDLE}"
    Call un.waitFree
    RMDir /r "$COMMONFILES64\VST3\${BUNDLE}"
  ${EndIf}
  RMDir /r "$COMMONFILES32\VST3\${BUNDLE}"
  Delete "$home\Schriftlizenz.txt"
  Delete "$home\icon.ico"
  Delete "$home\Uninstall.exe"
  RMDir "$home"
  RMDir "$home\.."
  DeleteRegKey HKLM "${UNKEY}"
SectionEnd
