; Aerion's look for the Windows installer: Theme's colours on the header and on
; every page (see below), Aerion's own words, and an "Open Aerion DAW"
; box at the end. The images are InstallerWelcome.bmp and InstallerHeader.bmp
; (make_installer_art.py); CMakeLists.txt hands them to CPack.
;
; AerionInstaller.nsh brings this file in at the top level of the script,
; before the pages, so each page picks up its settings when it is inserted.

!define MUI_BGCOLOR "11141A"                ; Theme::bgPanel
!define MUI_TEXTCOLOR "F0F4F8"              ; Theme::textMain
!define MUI_HEADER_TRANSPARENT_TEXT
!define MUI_HEADERIMAGE_RIGHT
!define MUI_INSTFILESPAGE_COLORS "F0F4F8 0B0E13"
!define MUI_INSTFILESPAGE_PROGRESSBAR "smooth"

; CPack's script uses Modern UI 1, which hands these texts to InstallOptions in an
; INI file: a line break is written \r\n, not $\r$\n, which would end the text.
!define MUI_WELCOMEPAGE_TITLE "Welcome to Aerion DAW ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "This installs Aerion DAW ${VERSION} by Aethos Studio on this computer.\r\n\r\nTempo, key and chord detection are built in. Refract (Convert to MIDI and Separate Stems, with machine-learning models) is optional: tick it on the Components page if you want it. It runs only on this computer, and your audio never leaves it.\r\n\r\nClose Aerion before you continue if it is open.\r\n\r\nClick Next to continue."

!define MUI_COMPONENTSPAGE_TEXT_DESCRIPTION_INFO "Select a component to see what it adds."

!define MUI_FINISHPAGE_TITLE "Aerion DAW is installed"
!define MUI_FINISHPAGE_TEXT "Aerion DAW ${VERSION} is ready.\r\n\r\nThe User Manual is under Help in the menu bar."
!define MUI_FINISHPAGE_RUN_TEXT "Open Aerion DAW"
!define MUI_FINISHPAGE_RUN_FUNCTION AerionOpenFromFinishPage

; As AerionRelaunchIfAsked: the installer runs as administrator, and so would
; anything it started directly. Explorer starts Aerion as the signed-in user,
; so drag and drop from Explorer and per-user settings work as usual.
Function AerionOpenFromFinishPage
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\Aerion DAW.exe"'
FunctionEnd

; ---------------------------------------------------------------------------
; Dark on every page, in Theme's colours. MUI colours only the header and the
; Welcome and Finish pages; the rest of the window, the inner pages and the
; window frame are themed here.
;
; The window: AerionDarkWindow (once, before the first page) darkens the title
; bar (Windows 11), the strip with the buttons and the buttons themselves.
; Each page: CMakeLists.txt gives CPack a copy of its NSIS template with
; AERION_DARK_PAGE before every page, so AerionDarkPage runs as each page is
; shown and colours its controls. Windows draws themed check boxes, radio
; buttons and group boxes with black text whatever colour is asked for, so
; those lose their theme and are drawn plainly in Theme's colours.

!define AERION_BG     "11141A"       ; Theme::bgPanel
!define AERION_FIELD  "1C212B"       ; Theme::surface
!define AERION_TEXT   "F0F4F8"       ; Theme::textMain
!define AERION_MUTED  "8A99A8"       ; Theme::textMuted
; The same as Windows COLORREFs (0x00BBGGRR)
!define AERION_BG_REF     0x001A1411
!define AERION_FIELD_REF  0x002B211C
!define AERION_TEXT_REF   0x00F8F4F0
!define AERION_BORDER_REF 0x0048372D  ; Theme::border
!define AERION_ACCENT_REF 0x00EDB363  ; Theme::accent

!define MUI_CUSTOMFUNCTION_GUIINIT   AerionDarkWindow
!define MUI_CUSTOMFUNCTION_UNGUIINIT un.AerionDarkWindow

; A page that is not a Modern UI page (CPack's Install Options) puts its
; dialog here before it calls AerionDarkPage: InstallOptions builds it inside
; the page's placeholder, which is what FindWindow finds.
Var AerionDarkTarget

!macro AERION_DARK_PAGE
  !ifndef MUI_PAGE_CUSTOMFUNCTION_SHOW
    !define MUI_PAGE_CUSTOMFUNCTION_SHOW AerionDarkPage
  !endif
!macroend
!macro AERION_DARK_UNPAGE
  !ifndef MUI_PAGE_CUSTOMFUNCTION_SHOW
    !define MUI_PAGE_CUSTOMFUNCTION_SHOW un.AerionDarkPage
  !endif
!macroend

!macro AERION_DARK_WINDOW_BODY
  Push $0
  ; Title bar: dark mode, then Theme's colours where Windows 11 allows them.
  System::Call 'dwmapi::DwmSetWindowAttribute(p $HWNDPARENT, i 20, *i 1, i 4)'
  System::Call 'dwmapi::DwmSetWindowAttribute(p $HWNDPARENT, i 35, *i ${AERION_BG_REF}, i 4)'
  System::Call 'dwmapi::DwmSetWindowAttribute(p $HWNDPARENT, i 36, *i ${AERION_TEXT_REF}, i 4)'
  System::Call 'dwmapi::DwmSetWindowAttribute(p $HWNDPARENT, i 34, *i ${AERION_BORDER_REF}, i 4)'
  ; The window behind the pages: the strip with the buttons.
  SetCtlColors $HWNDPARENT ${AERION_TEXT} ${AERION_BG}
  ; Back, Next, Cancel
  GetDlgItem $0 $HWNDPARENT 1
  System::Call 'uxtheme::SetWindowTheme(p r0, w "DarkMode_Explorer", p 0)'
  GetDlgItem $0 $HWNDPARENT 2
  System::Call 'uxtheme::SetWindowTheme(p r0, w "DarkMode_Explorer", p 0)'
  GetDlgItem $0 $HWNDPARENT 3
  System::Call 'uxtheme::SetWindowTheme(p r0, w "DarkMode_Explorer", p 0)'
  ; "Aerion DAW - Aethos Studio" above the buttons. Windows draws it disabled,
  ; grey with a white copy behind it: enabled, it takes Theme's colour.
  GetDlgItem $0 $HWNDPARENT 1028
  EnableWindow $0 1
  SetCtlColors $0 ${AERION_MUTED} ${AERION_BG}
  Pop $0
!macroend

!macro AERION_DARK_PAGE_BODY
  Push $0
  Push $1
  Push $2
  Push $3
  ; White on a dark window, so hidden: the copy behind the branding text (1256)
  ; and the etched lines above the buttons (1035; 1045 on Welcome and Finish).
  ; Modern UI shows them again after each Welcome or Finish page, so every
  ; page hides them.
  GetDlgItem $0 $HWNDPARENT 1256
  ShowWindow $0 ${SW_HIDE}
  GetDlgItem $0 $HWNDPARENT 1035
  ShowWindow $0 ${SW_HIDE}
  GetDlgItem $0 $HWNDPARENT 1045
  ShowWindow $0 ${SW_HIDE}
  FindWindow $0 "#32770" "" $HWNDPARENT        ; the page
  StrCmp $AerionDarkTarget "" +3               ; or the one the caller names
    StrCpy $0 $AerionDarkTarget
    StrCpy $AerionDarkTarget ""
  ; Welcome, Finish and other InstallOptions pages build their dialog inside it.
  FindWindow $1 "#32770" "" $0
  StrCmp $1 0 +2
    StrCpy $0 $1
  StrCmp $0 0 aerion_dark_done
  SetCtlColors $0 ${AERION_TEXT} ${AERION_BG}
  FindWindow $1 "" "" $0                       ; its first control
aerion_dark_next:
  StrCmp $1 0 aerion_dark_done
  System::Call 'user32::GetClassNameW(p r1, w .r2, i 64)'
  StrCmp $2 "Button" aerion_dark_button
  StrCmp $2 "Static" aerion_dark_static
  StrCmp $2 "Edit" aerion_dark_field
  StrCmp $2 "ListBox" aerion_dark_field
  StrCmp $2 "SysTreeView32" aerion_dark_tree
  StrCmp $2 "SysListView32" aerion_dark_list
  StrCmp $2 "msctls_progress32" aerion_dark_progress
  StrCmp $2 "RichEdit20A" aerion_dark_rich
  StrCmp $2 "RichEdit20W" aerion_dark_rich
  Goto aerion_dark_advance
aerion_dark_button:
  System::Call 'user32::GetWindowLongW(p r1, i -16) i .r3'
  IntOp $3 $3 & 0xF
  IntCmp $3 1 aerion_dark_push aerion_dark_push   ; BS_PUSHBUTTON, BS_DEFPUSHBUTTON
  ; Check box, radio button or group box.
  System::Call 'uxtheme::SetWindowTheme(p r1, w " ", w " ")'
  SetCtlColors $1 ${AERION_TEXT} ${AERION_BG}
  Goto aerion_dark_advance
aerion_dark_push:
  System::Call 'uxtheme::SetWindowTheme(p r1, w "DarkMode_Explorer", p 0)'
  Goto aerion_dark_advance
aerion_dark_static:
  SetCtlColors $1 ${AERION_TEXT} ${AERION_BG}
  Goto aerion_dark_advance
aerion_dark_field:
  System::Call 'uxtheme::SetWindowTheme(p r1, w "DarkMode_CFD", p 0)'
  SetCtlColors $1 ${AERION_TEXT} ${AERION_FIELD}
  Goto aerion_dark_advance
aerion_dark_tree:
  System::Call 'uxtheme::SetWindowTheme(p r1, w "DarkMode_Explorer", p 0)'
  SendMessage $1 0x111D 0 ${AERION_FIELD_REF}    ; TVM_SETBKCOLOR
  SendMessage $1 0x111E 0 ${AERION_TEXT_REF}     ; TVM_SETTEXTCOLOR
  SendMessage $1 0x1128 0 ${AERION_BORDER_REF}   ; TVM_SETLINECOLOR
  ; Components: the first entry starts selected, so its description shows
  ; (AerionSelectedSection). The mouse move, posted so it arrives once the
  ; page is visible, makes NSIS ask for it.
  SendMessage $1 0x110A 9 0 $3                   ; TVM_GETNEXTITEM, TVGN_CARET
  IntCmp $3 0 0 aerion_dark_tree_shown aerion_dark_tree_shown
  SendMessage $1 0x110A 0 0 $3                   ; TVGN_ROOT
  SendMessage $1 0x110B 9 $3                     ; TVM_SELECTITEM, TVGN_CARET
aerion_dark_tree_shown:
  System::Call 'user32::PostMessageW(p r1, i 0x0200, p 0, p 0)'   ; WM_MOUSEMOVE
  Goto aerion_dark_advance
aerion_dark_list:
  System::Call 'uxtheme::SetWindowTheme(p r1, w "DarkMode_Explorer", p 0)'
  Goto aerion_dark_advance
aerion_dark_progress:
  System::Call 'uxtheme::SetWindowTheme(p r1, w " ", w " ")'
  SendMessage $1 0x0409 0 ${AERION_ACCENT_REF}   ; PBM_SETBARCOLOR
  SendMessage $1 0x2001 0 ${AERION_FIELD_REF}    ; PBM_SETBKCOLOR
  Goto aerion_dark_advance
aerion_dark_rich:                                ; the licence text
  SendMessage $1 0x0443 0 ${AERION_FIELD_REF}    ; EM_SETBKGNDCOLOR
  ; CHARFORMAT: cbSize 92, dwMask CFM_COLOR, crTextColor; to all the text (SCF_ALL)
  System::Call '*(i 92, i 0x40000000, i 0, i 0, i 0, i ${AERION_TEXT_REF}, &l68) p .r3'
  SendMessage $1 0x0444 4 $3                     ; EM_SETCHARFORMAT
  System::Free $3
aerion_dark_advance:
  FindWindow $1 "" "" $0 $1
  Goto aerion_dark_next
aerion_dark_done:
  Pop $3
  Pop $2
  Pop $1
  Pop $0
!macroend

Function AerionDarkWindow
  !insertmacro AERION_DARK_WINDOW_BODY
FunctionEnd
Function un.AerionDarkWindow
  !insertmacro AERION_DARK_WINDOW_BODY
FunctionEnd
Function AerionDarkPage
  !insertmacro AERION_DARK_PAGE_BODY
FunctionEnd
Function un.AerionDarkPage
  !insertmacro AERION_DARK_PAGE_BODY
FunctionEnd

; ---------------------------------------------------------------------------
; Components: the description is the selected entry's, not the one under the
; mouse. NSIS calls .onMouseOverSection with the section under the mouse (or
; -1 off the list); AerionSelectedSection puts the selected one in $0 first.
; CPack writes the descriptions with MUI_FUNCTION_DESCRIPTION_BEGIN (Modern
; UI is already included here), so that macro is replaced with one that does.

Function AerionSelectedSection
  Push $1
  Push $2
  Push $3
  StrCpy $0 -1
  FindWindow $1 "#32770" "" $HWNDPARENT
  GetDlgItem $1 $1 1032                          ; the components list
  StrCmp $1 0 aerion_selected_done
  SendMessage $1 0x110A 9 0 $2                   ; TVM_GETNEXTITEM, TVGN_CARET
  StrCmp $2 0 aerion_selected_done
  ; TVITEM with TVIF_PARAM: NSIS keeps the section index in lParam.
  System::Call '*(i 4, p r2, i 0, i 0, p 0, i 0, i 0, i 0, i 0, p 0) p .r3'
  SendMessage $1 0x113E 0 $3                     ; TVM_GETITEMW
  System::Call '*$3(i, p, i, i, p, i, i, i, i, p .r0)'
  System::Free $3
aerion_selected_done:
  Pop $3
  Pop $2
  Pop $1
FunctionEnd

!macroundef MUI_FUNCTION_DESCRIPTION_BEGIN
!macro MUI_FUNCTION_DESCRIPTION_BEGIN
  Function .onMouseOverSection
    Call AerionSelectedSection
    !insertmacro MUI_DESCRIPTION_BEGIN
!macroend
