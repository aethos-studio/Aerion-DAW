; Options for updates started by Aerion itself (Source/Updates/UpdateChecker.cpp).
;
; Aerion runs the installer as
;   <installer> /S [/RELAUNCH] [/DESKTOP] /REFRACT|/NOREFRACT /D=<the folder Aerion runs from>
; /S and /D= are NSIS's own (silent, install folder; /D= must come last).
;   /RELAUNCH  open Aerion again once the files are in place (Restart Now).
;   /DESKTOP   keep the desktop shortcut. A silent install takes the defaults of
;              the Install Options page, where the shortcut is off, and the old
;              version's uninstaller has just removed the shortcut it had.
;   /REFRACT, /NOREFRACT   install the Refract component or leave it out, as
;              chosen in Aerion's update window (AerionComponents.nsh).
;
; CPack puts this file at the top level of the script (CPACK_NSIS_DEFINES), so
; it only defines functions. The install section calls AerionReadUpdateOptions
; before it reads the Install Options (CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS) and
; AerionRelaunchIfAsked at its end (CPACK_NSIS_EXTRA_INSTALL_COMMANDS).
;
; The command line is searched by hand: FileFunc's ${GetOptions} defines its
; own function on first use, which cannot happen inside another function.

Var AerionOption
Var AerionOptionFound
Var AerionRelaunch

; Sets $AerionOptionFound to 1 if $AerionOption (e.g. " /RELAUNCH", with the
; space before it) is on the command line, otherwise 0. Case-insensitive.
Function AerionFindOption
  Push $0
  Push $1
  Push $2
  StrLen $1 $AerionOption
  StrCpy $2 0
  StrCpy $AerionOptionFound 0
aerion_find_loop:
  StrCpy $0 $CMDLINE $1 $2
  StrCmp $0 "" aerion_find_done
  StrCmp $0 $AerionOption aerion_find_found
  IntOp $2 $2 + 1
  Goto aerion_find_loop
aerion_find_found:
  StrCpy $AerionOptionFound 1
aerion_find_done:
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

Function AerionReadUpdateOptions
  StrCpy $AerionOption " /DESKTOP"
  Call AerionFindOption
  StrCmp $AerionOptionFound 1 0 aerion_no_desktop
    ; The install section reads the shortcut choice from this page's file
    ; (Field 5) right after this; .onInit has extracted it.
    WriteINIStr "$PLUGINSDIR\NSIS.InstallOptions.ini" "Field 5" "State" "1"
aerion_no_desktop:

  StrCpy $AerionOption " /RELAUNCH"
  Call AerionFindOption
  StrCpy $AerionRelaunch $AerionOptionFound
FunctionEnd

Function AerionRelaunchIfAsked
  StrCmp $AerionRelaunch 1 0 aerion_no_relaunch
    ; The installer runs as administrator, and so would anything it started
    ; directly. Explorer starts Aerion as the signed-in user instead, so drag
    ; and drop from Explorer and per-user settings work as usual.
    DetailPrint "Starting Aerion DAW..."
    Exec '"$WINDIR\explorer.exe" "$INSTDIR\Aerion DAW.exe"'
aerion_no_relaunch:
FunctionEnd
