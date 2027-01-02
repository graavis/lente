; Lente for Windows: the installer. Built by build.sh with NSIS.
Unicode true
!include MUI2.nsh
!include LogicLib.nsh
!include x64.nsh
!include WinVer.nsh
Name "Lente"
OutFile "${OUT}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "Lente ${VER}"
VIProductVersion "${VER}.0"
VIAddVersionKey "ProductName" "Lente"
VIAddVersionKey "FileDescription" "Lente installer"
VIAddVersionKey "FileVersion" "${VER}"
VIAddVersionKey "ProductVersion" "${VER}"
VIAddVersionKey "LegalCopyright" ""
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Lente"
Var Target
Var Failed

!define MUI_ICON "lente.ico"
!define MUI_UNICON "lente.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "side.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP_STRETCH AspectFitHeight
!define MUI_WELCOMEPAGE_TITLE "Lente ${VER}"
!define MUI_WELCOMEPAGE_TEXT "Tape saturation, wow and flutter, as a 64-bit VST3 effect.$\r$\n$\r$\nClose your music app before you continue. If an earlier version is installed, this one replaces it, and songs made with it still open.$\r$\n$\r$\nIt goes into the folder where music apps look for VST3 plug-ins:$\r$\nC:\Program Files\Common Files\VST3"
!define MUI_FINISHPAGE_TITLE "Lente is installed"
!define MUI_FINISHPAGE_TEXT "Open your music app and look for Lente among the VST3 effects, under Distortion. If it is not there, rescan plug-ins in the app's settings."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

!macro FindTarget
  SetShellVarContext all
  SetRegView 64
  StrCpy $Target "$COMMONFILES64\VST3\Lente.vst3"
!macroend

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Lente needs 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "Lente needs Windows 10 or 11." /SD IDOK
    Abort
  ${EndIf}
  !insertmacro FindTarget
FunctionEnd
Function un.onInit
  !insertmacro FindTarget
FunctionEnd

; A plug-in that is loaded cannot be renamed, so this finds out before anything is changed.
!macro MoveAside un
Function ${un}MoveAside
  StrCpy $Failed 0
  again:
  ${If} ${FileExists} "$Target\Contents\x86_64-win\Lente.vst3"
    ClearErrors
    Delete "$Target\Contents\x86_64-win\Lente.vst3"
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Lente is in use. Close your music app, then try again." /SD IDCANCEL IDRETRY again
      StrCpy $Failed 1
      Return
    ${EndIf}
  ${EndIf}
  RMDir /r "$Target\Contents"
  RMDir "$Target"
FunctionEnd
!macroend
!insertmacro MoveAside ""
!insertmacro MoveAside "un."

Section
  InitPluginsDir
  File "/oname=$PLUGINSDIR\tidy.exe" "${TIDY}"
  check:
  nsExec::ExecToLog '"$PLUGINSDIR\tidy.exe" check "$Target"'
  Pop $0
  ${If} $0 == 2
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Another copy of Lente is in use. Close your music app, then try again." /SD IDCANCEL IDRETRY check
    StrCpy $Failed 1
  ${Else}
    Call MoveAside
  ${EndIf}
  ${If} $Failed == 1
    SetErrorLevel 2
    Abort "Nothing was changed."
  ${EndIf}
  ; Copies elsewhere, such as in a user's own VST3 folder, or a loose Lente.vst3 file where the folder goes now.
  nsExec::ExecToLog '"$PLUGINSDIR\tidy.exe" run "$Target"'
  Pop $0
  ${If} $0 != 0
    MessageBox MB_ICONEXCLAMATION "An older copy of Lente could not be removed. Your music app may open that one instead. Restart the computer and run this installer again." /SD IDOK
  ${EndIf}
  ; An entry that an older installer may have left where Windows keeps those of 32-bit programs
  SetRegView 32
  DeleteRegKey HKLM "${KEY}"
  SetRegView 64
  ClearErrors
  SetOutPath "$Target"
  File /r "${BUNDLE}/Contents"
  SetOutPath "$PROGRAMFILES64\Lente"
  File "lente.ico"
  WriteUninstaller "$PROGRAMFILES64\Lente\Uninstall.exe"
  ${If} ${Errors}
    SetErrorLevel 2
    MessageBox MB_ICONSTOP "Some files could not be written. Lente may not be complete, so please run this installer again." /SD IDOK
    Abort "Some files could not be written."
  ${EndIf}
  WriteRegStr HKLM "${KEY}" "DisplayName" "Lente"
  WriteRegStr HKLM "${KEY}" "Publisher" "internetadraugi"
  WriteRegStr HKLM "${KEY}" "DisplayVersion" "${VER}"
  WriteRegStr HKLM "${KEY}" "DisplayIcon" "$PROGRAMFILES64\Lente\lente.ico"
  WriteRegStr HKLM "${KEY}" "UninstallString" '"$PROGRAMFILES64\Lente\Uninstall.exe"'
  WriteRegDWORD HKLM "${KEY}" "EstimatedSize" 1600
  WriteRegDWORD HKLM "${KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  Call un.MoveAside
  ${If} $Failed == 1
    SetErrorLevel 2
    Abort "Nothing was removed."
  ${EndIf}
  SetOutPath "$TEMP"
  Delete "$PROGRAMFILES64\Lente\lente.ico"
  Delete "$PROGRAMFILES64\Lente\Uninstall.exe"
  RMDir "$PROGRAMFILES64\Lente"
  DeleteRegKey HKLM "${KEY}"
SectionEnd
