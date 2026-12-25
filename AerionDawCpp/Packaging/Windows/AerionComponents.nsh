; The installer's components (CMakeLists.txt, cpack_add_component):
;   Aerion DAW                             always installed
;   Local AI                               opt-in: unticked on a first install
;   Aetheris Plugin Suite                  greyed out, coming later: nothing to install yet
;
; CPack remembers a component choice in the uninstall registry key, but an
; update first runs the old version's uninstaller, which deletes that key. So
; Aerion keeps its own record: whether this computer chose Local AI. It ticks
; Local AI again for an update, interactive (before the first page) or silent
; (the updater in Aerion runs the installer with /S), and is written at the end
; of every install.
;
; CPack puts this file at the top level of the script (CPACK_NSIS_DEFINES),
; before Sections.nsh and before the component sections: so the section is
; found by its name, and SF_SELECTED is written as 1.

!define AERION_CHOICES_KEY "Software\Aethos Studio Ltd.\Aerion DAW Installer"

Var AerionLocalAISection
Var AerionChoicesApplied

; Sets $AerionLocalAISection to the index of the "Local AI" section, or -1.
Function AerionFindLocalAI
  Push $0
  Push $1
  StrCpy $AerionLocalAISection -1
  StrCpy $0 0
aerion_find_section:
  ClearErrors
  SectionGetText $0 $1
  IfErrors aerion_find_section_done   ; past the last section
  StrCmp $1 "Local AI" 0 +3
    StrCpy $AerionLocalAISection $0
    Goto aerion_find_section_done
  IntOp $0 $0 + 1
  IntCmp $0 64 aerion_find_section_done aerion_find_section aerion_find_section_done
aerion_find_section_done:
  Pop $1
  Pop $0
FunctionEnd

; Ticks Local AI if this computer chose it before. Once per run.
Function AerionApplyComponentChoices
  StrCmp $AerionChoicesApplied 1 aerion_apply_done
  StrCpy $AerionChoicesApplied 1
  Push $0
  Push $1
  Call AerionFindLocalAI
  IntCmp $AerionLocalAISection 0 0 aerion_apply_pop   ; not found
  ClearErrors
  ReadRegDWORD $0 HKLM "${AERION_CHOICES_KEY}" "LocalAI"
  IfErrors aerion_apply_pop
  StrCmp $0 1 0 aerion_apply_pop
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
  Call AerionFindLocalAI
  IntCmp $AerionLocalAISection 0 0 aerion_remember_done
  SectionGetFlags $AerionLocalAISection $0
  IntOp $0 $0 & 1                                      ; SF_SELECTED
  WriteRegDWORD HKLM "${AERION_CHOICES_KEY}" "LocalAI" $0
aerion_remember_done:
  Pop $0
FunctionEnd

; Interactive: before the Welcome page, so the Components page shows the choice.
!define MUI_PAGE_CUSTOMFUNCTION_PRE AerionApplyComponentChoices

; Silent (updates): this hidden section is the script's first, so it runs
; before the Local AI section is installed or skipped.
Section "-Aerion component choices"
  IfSilent 0 +2
    Call AerionApplyComponentChoices
SectionEnd
