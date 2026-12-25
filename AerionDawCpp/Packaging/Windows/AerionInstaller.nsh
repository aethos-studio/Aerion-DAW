; Everything Aerion adds at the top level of CPack's installer script.
;
; CMakeLists.txt puts this file where CPack writes the installer icon
; (CPACK_NSIS_INSTALLER_MUI_ICON_CODE): top level, after Sections.nsh and
; MUI2, before the pages and the component sections. CPACK_NSIS_DEFINES does
; not work for this: with components, CPack replaces it with its own defines.
; So the icons CPack would have written are defined here.
!define MUI_ICON   "${__FILEDIR__}\..\..\Resources\Aerion_Ico.ico"
!define MUI_UNICON "${__FILEDIR__}\..\..\Resources\Aerion_Ico.ico"

!include "${__FILEDIR__}\AerionUpdate.nsh"
!include "${__FILEDIR__}\AerionLook.nsh"
!include "${__FILEDIR__}\AerionComponents.nsh"
