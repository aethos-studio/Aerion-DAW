; The installer's components (CMakeLists.txt, cpack_add_component):
;   Aerion DAW                             always installed
;   Refract                                opt-in: unticked on a first install
;   Aetheris Suite VST3                    opt-in: the suite for other music programs
;
; CPack remembers a component choice in the uninstall registry key, but an
; update first runs the old version's uninstaller, which deletes that key. So
; Aerion keeps its own record: whether this computer chose Refract (Aerion's
; local AI tools: Convert to MIDI, Separate Stems) and the VST3 plugins. It
; ticks them again for an update, interactive (before the first page) or silent (the updater in
; Aerion runs the installer with /S), and is written at the end of every
; install. Refract's registry value keeps its first name, LocalAI.
;
; CPack puts this file at the top level of the script (CPACK_NSIS_DEFINES),
; before Sections.nsh and before the component sections: so the section is
; found by its name, and SF_SELECTED is written as 1.

!define AERION_CHOICES_KEY "Software\Aethos Studio Ltd.\Aerion DAW Installer"

; Where other music programs look for VST3 plugins.
!ifndef AERION_VST3_FOLDER
  !define AERION_VST3_FOLDER "$COMMONFILES64\VST3"
!endif

Var AerionSectionName
Var AerionLocalAISection
Var AerionSuiteSection
Var AerionChoicesApplied

; Puts the index of the section called $AerionSectionName, or -1, in $AerionSectionName.
Function AerionFindSection
  Push $0
  Push $1
  StrCpy $0 0
aerion_find_section:
  ClearErrors
  SectionGetText $0 $1
  IfErrors aerion_find_section_done   ; past the last section
  StrCmp $1 $AerionSectionName 0 +3
    StrCpy $AerionSectionName $0
    Goto aerion_find_section_end
  IntOp $0 $0 + 1
  IntCmp $0 64 aerion_find_section_done aerion_find_section aerion_find_section_done
aerion_find_section_done:
  StrCpy $AerionSectionName -1
aerion_find_section_end:
  Pop $1
  Pop $0
FunctionEnd

; The names are the components' DISPLAY_NAMEs in CMakeLists.txt.
Function AerionFindComponents
  StrCpy $AerionSectionName "Refract"
  Call AerionFindSection
  StrCpy $AerionLocalAISection $AerionSectionName
  StrCpy $AerionSectionName "Aetheris Suite VST3"
  Call AerionFindSection
  StrCpy $AerionSuiteSection $AerionSectionName
FunctionEnd

; Ticks the VST3 plugins if this computer chose them before.
; Ticks or unticks Refract: as the command line says (/REFRACT, /NOREFRACT: an
; update, where the user chose in Aerion), else as this computer chose before.
; Once per run.
Function AerionApplyComponentChoices
  StrCmp $AerionChoicesApplied 1 aerion_apply_done
  StrCpy $AerionChoicesApplied 1
  Push $0
  Push $1
  Call AerionFindComponents
  IntCmp $AerionSuiteSection 0 0 aerion_apply_refract   ; not found
  ClearErrors
  ReadRegDWORD $0 HKLM "${AERION_CHOICES_KEY}" "SuiteVST3"
  IfErrors aerion_apply_refract
  StrCmp $0 1 0 aerion_apply_refract
    SectionGetFlags $AerionSuiteSection $1
    IntOp $1 $1 | 1                                    ; SF_SELECTED
    SectionSetFlags $AerionSuiteSection $1
aerion_apply_refract:
  IntCmp $AerionLocalAISection 0 0 aerion_apply_pop   ; not found
  StrCpy $AerionOption " /NOREFRACT"
  Call AerionFindOption
  StrCmp $AerionOptionFound 1 0 aerion_apply_wanted
    SectionGetFlags $AerionLocalAISection $1
    IntOp $1 $1 | 1
    IntOp $1 $1 - 1                                    ; SF_SELECTED off
    SectionSetFlags $AerionLocalAISection $1
    Goto aerion_apply_pop
aerion_apply_wanted:
  StrCpy $AerionOption " /REFRACT"
  Call AerionFindOption
  StrCmp $AerionOptionFound 1 aerion_apply_tick
  ClearErrors
  ReadRegDWORD $0 HKLM "${AERION_CHOICES_KEY}" "LocalAI"
  IfErrors aerion_apply_pop
  StrCmp $0 1 0 aerion_apply_pop
aerion_apply_tick:
    SectionGetFlags $AerionLocalAISection $1
    IntOp $1 $1 | 1                                    ; SF_SELECTED
    SectionSetFlags $AerionLocalAISection $1
aerion_apply_pop:
  Pop $1
  Pop $0
aerion_apply_done:
FunctionEnd

; Writes down what this install chose. Called at the end of the install section.
Function AerionRememberComponents
  Push $0
  Call AerionFindComponents
  IntCmp $AerionSuiteSection 0 0 aerion_remember_refract
  SectionGetFlags $AerionSuiteSection $0
  IntOp $0 $0 & 1                                      ; SF_SELECTED
  WriteRegDWORD HKLM "${AERION_CHOICES_KEY}" "SuiteVST3" $0
aerion_remember_refract:
  IntCmp $AerionLocalAISection 0 0 aerion_remember_done
  SectionGetFlags $AerionLocalAISection $0
  IntOp $0 $0 & 1                                      ; SF_SELECTED
  WriteRegDWORD HKLM "${AERION_CHOICES_KEY}" "LocalAI" $0
aerion_remember_done:
  Pop $0
FunctionEnd

; Takes the suite out of the VST3 folder: the folder is Aerion's own.
!macro AERION_REMOVE_SUITE
  RMDir /r "${AERION_VST3_FOLDER}\Aetheris Suite"
!macroend

; The component's files are in $INSTDIR by now. Moves them to the VST3 folder,
; with a note that says where Aerion's recorded sounds are. Left unticked, an
; earlier copy goes. Not Rename: Aerion may be on another drive.
Function AerionInstallSuite
  Push $0
  Call AerionFindComponents
  IntCmp $AerionSuiteSection 0 0 aerion_suite_done
  !insertmacro AERION_REMOVE_SUITE
  SectionGetFlags $AerionSuiteSection $0
  IntOp $0 $0 & 1                                      ; SF_SELECTED
  StrCmp $0 1 0 aerion_suite_done
  DetailPrint "Installing the Aetheris Suite VST3 plugins..."
  CreateDirectory "${AERION_VST3_FOLDER}\Aetheris Suite"
  ClearErrors
  CopyFiles /SILENT "$INSTDIR\Aetheris Suite\*.*" "${AERION_VST3_FOLDER}\Aetheris Suite"
  IfErrors aerion_suite_failed
  FileOpen $0 "${AERION_VST3_FOLDER}\Aetheris Suite\Shared\Sounds.txt" w
  IfErrors aerion_suite_failed
  FileWriteUTF16LE /BOM $0 "$INSTDIR\Sounds"
  FileClose $0
  Goto aerion_suite_clean
aerion_suite_failed:
  MessageBox MB_OK|MB_ICONEXCLAMATION \
    "Not all Aetheris Suite VST3 plugins could be installed. Another music program may be using them.$\n$\nAerion DAW itself is installed. For the plugins, close your other music programs and run this installer again." \
    /SD IDOK
aerion_suite_clean:
  RMDir /r "$INSTDIR\Aetheris Suite"
aerion_suite_done:
  Pop $0
FunctionEnd

; Interactive: before the Welcome page, so the Components page shows the choice.
!define MUI_PAGE_CUSTOMFUNCTION_PRE AerionApplyComponentChoices

; Silent (updates): this hidden section is the script's first, so it runs
; before the other sections are installed or skipped.
Section "-Aerion component choices"
  IfSilent 0 +2
    Call AerionApplyComponentChoices
SectionEnd
