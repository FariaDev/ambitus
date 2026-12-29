; Ambitus NSIS installation script for Windows, from the one of Xournal++
; Author: The Xournal++ Team
;
; Ambitus has its own name, folder and registry keys: it lives beside a Xournal++ that is installed, and neither the
; installer nor the uninstaller touches anything of it. The programs inside keep the file name of Xournal++.

;--------------------------------
; NSIS setup

Unicode true

;--------------------------------
; Includes

!include "MUI2.nsh"
!include x64.nsh
!include "${SCRIPT_DIR}\FileAssociation.nsh"
!include nsDialogs.nsh

; Options for MultiUser plugin
!define MULTIUSER_INSTALLMODE_INSTDIR "Ambitus"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY "Software\Ambitus"

!define MULTIUSER_EXECUTIONLEVEL Highest ; Mixed-mode installer that can both be per-machine or per-user
!define MULTIUSER_MUI
!define MULTIUSER_INSTALLMODE_COMMANDLINE
!define MULTIUSER_USE_PROGRAMFILES64
!include MultiUser.nsh


;--------------------------------
; Initialization

Function un.onInit
	${If} ${RunningX64}
		# 64 bit code
		SetRegView 64
	${Else}
		# 32 bit code
		MessageBox MB_OK "Ambitus requires 64-bit Windows. Sorry!"
		Abort
	${EndIf}

    !insertmacro MULTIUSER_UNINIT
FunctionEnd

; Name and file
Name "Ambitus ${XOURNALPP_VERSION}"
OutFile "${OUTPUT_INSTALLER_FILE}"

;--------------------------------
; Global Variables

Var StartMenuFolder

;--------------------------------
; Interface Settings

!define MUI_ABORTWARNING

;--------------------------------
; Pages
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SCRIPT_DIR}\..\LICENSE"
!insertmacro MULTIUSER_PAGE_INSTALLMODE
!insertmacro MUI_PAGE_COMPONENTS
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE OnDirectoryLeave
!insertmacro MUI_PAGE_DIRECTORY

;Start Menu Folder Page Configuration
!define MUI_STARTMENUPAGE_REGISTRY_ROOT "SHCTX"
!define MUI_STARTMENUPAGE_REGISTRY_KEY "Software\Ambitus"
!define MUI_STARTMENUPAGE_REGISTRY_VALUENAME "StartMenuEntry"
!define MUI_STARTMENUPAGE_DEFAULTFOLDER "Ambitus"

!insertmacro MUI_PAGE_STARTMENU Application $StartMenuFolder

!insertmacro MUI_PAGE_INSTFILES

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

;--------------------------------
; Languages

!insertmacro MUI_LANGUAGE "English"

;-------------------------------
; Uninstall previous version

Section "" SecUninstallPrevious
	ReadRegStr $R0 SHCTX "Software\Ambitus" ""
	${If} $R0 != ""
	${AndIf} ${FileExists} "$R0\Uninstall.exe"
		DetailPrint "Removing previous version located at $R0"
		; with _?= the uninstaller runs in place and the installer waits for it
		ExecWait '"$R0\Uninstall.exe" /S _?=$R0'
	${EndIf}
SectionEnd

;-------------------------------
; File association macros
; see https://docs.microsoft.com/en-us/windows/win32/shell/fa-file-types#registering-a-file-type

!macro SetDefaultExt EXT PROGID
	WriteRegStr SHCTX "Software\Classes\${EXT}" "" "${PROGID}"
!macroend

!macro RegisterExt EXT PROGID
	WriteRegStr SHCTX "Software\Classes\${EXT}\OpenWithProgIds" "${PROGID}" ""
	WriteRegStr SHCTX "Software\Classes\Applications\ambitus.exe\SupportedTypes" "${EXT}" ""
!macroend

!macro UnregisterExt EXT PROGID
	DeleteRegValue SHCTX "Software\Classes\${EXT}\OpenWithProgIds" "${PROGID}"
	; the default only when it is still ours: the person may have chosen another program since
	ReadRegStr $0 SHCTX "Software\Classes\${EXT}" ""
	${If} $0 == "${PROGID}"
		DeleteRegValue SHCTX "Software\Classes\${EXT}" ""
	${EndIf}
!macroend

; Files that another program opens already (a Xournal++ that is installed) stay with it, unless the box is checked
!macro KeepOtherDefault EXT PROGID SECTION
	ReadRegStr $0 HKCR "${EXT}" ""
	${If} $0 != ""
	${AndIf} $0 != "${PROGID}"
		!insertmacro UnselectSection ${SECTION}
	${EndIf}
!macroend

!macro AddProgId PROGID CMD DESC
	; Define ProgId. See https://docs.microsoft.com/en-us/windows/win32/shell/fa-progids
	WriteRegStr SHCTX "Software\Classes\${PROGID}" "" "${DESC}"
	WriteRegStr SHCTX "Software\Classes\${PROGID}\DefaultIcon" "" '"${CMD}",0'
	WriteRegStr SHCTX "Software\Classes\${PROGID}\shell" "" "open"
	WriteRegStr SHCTX "Software\Classes\${PROGID}\shell\open\command" "" '"${CMD}" "%1"'
	WriteRegStr SHCTX "Software\Classes\${PROGID}\shell\edit" "" "Edit with Ambitus"
	WriteRegStr SHCTX "Software\Classes\${PROGID}\shell\edit\command" "" '"${CMD}" "%1"'
!macroend

!macro DeleteProgId PROGID
	; See https://docs.microsoft.com/en-us/windows/win32/shell/fa-file-types#deleting-registry-information-during-uninstallation
	DeleteRegKey SHCTX "Software\Classes\${PROGID}"
!macroend

!define SHCNE_ASSOCCHANGED 0x08000000
!define SHCNE_CREATE 0x2
!define SHCNE_DELETE 0x4

!define SHCNF_IDLIST 0x0
!define SHCNF_PATH 0x1
!define SHCNF_FLUSH 0x1000

!macro RefreshShellIconCreate FILEPATH
	DetailPrint "Refreshing shell icon create ${FILEPATH}"
	System::Call 'shell32::SHChangeNotify(i ${SHCNE_CREATE}, i ${SHCNF_FLUSH} | ${SHCNF_PATH}, w "${FILEPATH}", i 0)'
!macroend

!macro RefreshShellIconDelete FILEPATH
	DetailPrint "Refreshing shell icon delete ${FILEPATH}"
	System::Call 'shell32::SHChangeNotify(i ${SHCNE_DELETE}, i ${SHCNF_FLUSH} | ${SHCNF_PATH}, w "${FILEPATH}", i 0)'
!macroend

;-------------------------------
; Installer Sections

Section "Associate .xopp files with Ambitus" SecFileXopp
	!insertmacro SetDefaultExt ".xopp" "Ambitus.File"
SectionEnd

Section "Associate .xopt files with Ambitus" SecFileXopt
	!insertmacro SetDefaultExt ".xopt" "Ambitus.Template"
SectionEnd

Section "Associate .xoj files with Ambitus" SecFileXoj
	!insertmacro SetDefaultExt ".xoj" "Ambitus.Xournal"
SectionEnd

Function OnDirectoryLeave
    ${IfNot} ${FileExists} "$INSTDIR\*.*"
        Return
    ${EndIf}
        
    ; Initialize Flag: 1 = Empty, 0 = Not Empty
    StrCpy $1 1 
    
    FindFirst $2 $3 "$INSTDIR\*.*"
    
	${If} $2 == ""
		Return
	${EndIf}

    ${Do}
        ${If} $3 != "."
        ${AndIf} $3 != ".."
            StrCpy $1 0
            ${Break}
        ${EndIf}
        ClearErrors
        FindNext $2 $3

        ${If} ${Errors}
            ${Break}
        ${EndIf}
    ${Loop}
    FindClose $2

    ; Check the result
    ${If} $1 == 0
        MessageBox MB_ICONEXCLAMATION|MB_YESNO|MB_DEFBUTTON2 \
        "The folder $INSTDIR is not empty.$\r$\nDo you want to continue using this folder?" \
        IDYES ignore

        Abort
        
        ignore:
    ${EndIf}
FunctionEnd

Function .onVerifyInstDir
    ; Get last component of path
    ${GetFileName} $INSTDIR $0
    
    ${If} $0 != "Ambitus"
        StrCpy $INSTDIR "$INSTDIR\Ambitus"
    ${EndIf}
FunctionEnd

Section "Ambitus" SecXournalpp
	; Required
	SectionIn RO

	SetOutPath "$INSTDIR"

	; Files to put into the setup
	File /r ${SETUP_DIR}\*

	; Set install information
	WriteRegStr SHCTX "Software\Ambitus" "" "$INSTDIR"

	; Set program information
	WriteRegStr SHCTX "Software\Classes\Applications\ambitus.exe" "" '"$INSTDIR\bin\xournalpp-wrapper.exe"'
	WriteRegStr SHCTX "Software\Classes\Applications\ambitus.exe" "FriendlyAppName" "Ambitus"
	WriteRegExpandStr SHCTX "Software\Classes\Applications\ambitus.exe" "DefaultIcon" '"$INSTDIR\bin\xournalpp-wrapper.exe",0'
	WriteRegStr SHCTX "Software\Classes\Applications\ambitus.exe\shell\open\command" "" '"$INSTDIR\bin\xournalpp-wrapper.exe" "%1"'
	; The name that Summa opens it by ("ambitus.exe"), to come back to the page that was sent. The full path,
	; with no quotes, as Windows documents the value
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\App Paths\ambitus.exe" "" "$INSTDIR\bin\xournalpp-wrapper.exe"

	; Add file type information
	!insertmacro RegisterExt ".xopp" "Ambitus.File"
	!insertmacro RegisterExt ".xopt" "Ambitus.Template"
	!insertmacro RegisterExt ".xoj" "Ambitus.Xournal"
	!insertmacro RegisterExt ".pdf" "Ambitus.AnnotatePdf"
	push $R0
	StrCpy $R0 "$INSTDIR\bin\xournalpp-wrapper.exe"
	!insertmacro AddProgId "Ambitus.File" "$R0" "Ambitus file"
	!insertmacro AddProgId "Ambitus.Template" "$R0" "Ambitus template file"
	!insertmacro AddProgId "Ambitus.Xournal" "$R0" "Xournal file"
	!insertmacro AddProgId "Ambitus.AnnotatePdf" "$R0" "PDF file"
	pop $R0

	; Create uninstaller
	WriteUninstaller "$INSTDIR\Uninstall.exe"
	; Add uninstall entry. See https://docs.microsoft.com/en-us/windows/win32/msi/uninstall-registry-key
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "DisplayIcon" '"$INSTDIR\bin\xournalpp-wrapper.exe"'
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "DisplayName" "Ambitus"
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "DisplayVersion" "${XOURNALPP_VERSION}"
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "Publisher" "Ambitus"
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "URLInfoAbout" "https://github.com/FariaDev/ambitus"
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "InstallLocation" '"$INSTDIR"'
	WriteRegStr SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "UninstallString" '"$INSTDIR\Uninstall.exe"'
	WriteRegDWORD SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "NoModify" 1
	WriteRegDWORD SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus" "NoRepair" 1

	!insertmacro MUI_STARTMENU_WRITE_BEGIN Application
		;Create shortcuts
		CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
		CreateShortcut "$SMPROGRAMS\$StartMenuFolder\Ambitus.lnk" '"$INSTDIR\bin\xournalpp-wrapper.exe"'
		CreateShortcut "$SMPROGRAMS\$StartMenuFolder\Uninstall.lnk" '"$INSTDIR\Uninstall.exe"'
		
		!insertmacro RefreshShellIconCreate "$SMPROGRAMS\$StartMenuFolder\Ambitus.lnk"
	!insertmacro MUI_STARTMENU_WRITE_END

	!insertmacro RefreshShellIcons
SectionEnd

;--------------------------------
; Descriptions

; Language strings
LangString DESC_SecXournalpp ${LANG_ENGLISH} "Ambitus executable"
LangString DESC_SecFileXopp ${LANG_ENGLISH} "Open .xopp files with Ambitus"
LangString DESC_SecFileXopt ${LANG_ENGLISH} "Open .xopt files with Ambitus"
LangString DESC_SecFileXoj ${LANG_ENGLISH} "Open .xoj files with Ambitus"

; Assign language strings to sections
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
	!insertmacro MUI_DESCRIPTION_TEXT ${SecXournalpp} $(DESC_SecXournalpp)
	!insertmacro MUI_DESCRIPTION_TEXT ${SecFileXopp} $(DESC_SecFileXopp)
	!insertmacro MUI_DESCRIPTION_TEXT ${SecFileXopt} $(DESC_SecFileXopt)
	!insertmacro MUI_DESCRIPTION_TEXT ${SecFileXoj} $(DESC_SecFileXoj)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

;--------------------------------
; Before the installer starts (after the sections, which it names)

Function .onInit
	${If} ${RunningX64}
		# 64 bit code
		SetRegView 64
	${Else}
		# 32 bit code
		MessageBox MB_OK "Ambitus requires 64-bit Windows. Sorry!"
		Abort
	${EndIf}

	!insertmacro MULTIUSER_INIT

	!insertmacro KeepOtherDefault ".xopp" "Ambitus.File" ${SecFileXopp}
	!insertmacro KeepOtherDefault ".xopt" "Ambitus.Template" ${SecFileXopt}
	!insertmacro KeepOtherDefault ".xoj" "Ambitus.Xournal" ${SecFileXoj}
FunctionEnd

;--------------------------------
; Uninstaller

Section "Uninstall"

	SetRegView 64

	; FIXME: ask if the user wants to uninstall the user or system wide install
	ReadRegStr $0 HKCU "Software\Ambitus" ""
	${IF} $0 == ""
		SetShellVarContext all
	${ELSE}
		SetShellVarContext current
	${ENDIF}

	; Remove registry keys
	DeleteRegKey SHCTX "Software\Ambitus"
	DeleteRegKey SHCTX "Software\Classes\Applications\ambitus.exe"
	DeleteRegKey SHCTX "Software\Microsoft\Windows\CurrentVersion\App Paths\ambitus.exe"
	DeleteRegKey SHCTX "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ambitus"

	!insertmacro UnregisterExt ".xopp" "Ambitus.File"
	!insertmacro UnregisterExt ".xopt" "Ambitus.Template"
	!insertmacro UnregisterExt ".xoj" "Ambitus.Xournal"
	!insertmacro UnregisterExt ".pdf" "Ambitus.AnnotatePdf"

	!insertmacro DeleteProgId "Ambitus.File"
	!insertmacro DeleteProgId "Ambitus.Template"
	!insertmacro DeleteProgId "Ambitus.Xournal"
	!insertmacro DeleteProgId "Ambitus.AnnotatePdf"

	; Clean up start menu
	!insertmacro MUI_STARTMENU_GETFOLDER Application $StartMenuFolder
	Delete "$SMPROGRAMS\$StartMenuFolder\Ambitus.lnk"
	Delete "$SMPROGRAMS\$StartMenuFolder\Uninstall.lnk"
	RMDir "$SMPROGRAMS\$StartMenuFolder"

	; Remove files
	RMDir /r "$INSTDIR\bin"
	RMDir /r "$INSTDIR\lib"
	RMDir /r "$INSTDIR\share"
	RMDir /r "$INSTDIR\ui"
	Delete "$INSTDIR\Uninstall.exe"
	RMDir "$INSTDIR"

	!insertmacro RefreshShellIconDelete "$SMPROGRAMS\$StartMenuFolder\Ambitus.lnk"
	!insertmacro RefreshShellIcons
SectionEnd
