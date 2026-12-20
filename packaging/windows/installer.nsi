; ---------------------------------------------------------------------------
; FFChan Windows installer (NSIS 3.x, Unicode)
;
; The wizard wears the same identity as the application: #F6F7FB canvas,
; #1A1D26 ink, white rounded card, the chibi icon and its teal -> pink accent
; (see packaging/windows/assets/ and make-branding.py).
;
; Build-time inputs (all optional, sensible defaults):
;   /DAPP_VERSION          vYY.MM.DD.N   full version, shown in the UI
;   /DAPP_VERSION_DISPLAY  YY.MM.DD.N    short version for Add/Remove Programs
;   /DAPP_VERSION_QUAD     A.B.C.D       numeric version resource
;   /DAPP_ARCH             x64 | arm64
;   /DDIST_DIR             staged portable payload (FFChan.exe + Qt runtime)
;   /DOUT_FILE             output setup executable
;   /DFFMPEG_PRESENT       1 to expose the optional FFmpeg component
;
; Use packaging/windows/build-installer.{ps1,sh}; they derive all of the above
; and are the supported entry points.
; ---------------------------------------------------------------------------

Unicode true
ManifestDPIAware true
ManifestSupportedOS all

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinVer.nsh"

; ---------------------------------------------------------------------------
; Build inputs
; ---------------------------------------------------------------------------
!ifndef APP_VERSION
  !define APP_VERSION "v.dev"
!endif
!ifndef APP_VERSION_DISPLAY
  !define APP_VERSION_DISPLAY "dev"
!endif
!ifndef APP_VERSION_QUAD
  !define APP_VERSION_QUAD "0.0.0.0"
!endif
!ifndef APP_ARCH
  !define APP_ARCH "x64"
!endif
!ifndef DIST_DIR
  !define DIST_DIR "${__FILEDIR__}\..\..\dist\FFChan-Windows-x64"
!endif
!ifndef OUT_FILE
  !define OUT_FILE "${__FILEDIR__}\FFChan-setup.exe"
!endif
!ifndef ICON_FILE
  !define ICON_FILE "${__FILEDIR__}\..\..\icon.ico"
!endif
!ifndef BRANDING_DIR
  !define BRANDING_DIR "${__FILEDIR__}\assets"
!endif
!ifndef PRODUCT_PUBLISHER
  !define PRODUCT_PUBLISHER "Ariasaka"
!endif
!ifndef PRODUCT_URL
  !define PRODUCT_URL "https://github.com/LYXOfficial/FFChan"
!endif

!ifndef FFMPEG_PRESENT
  !if /FileExists "${DIST_DIR}\ffmpeg\ffmpeg.exe"
    !define FFMPEG_PRESENT "1"
  !else
    !define FFMPEG_PRESENT "0"
  !endif
!endif

!if /FileExists "${DIST_DIR}\LICENSE.md"
  !define EFFECTIVE_LICENSE "${DIST_DIR}\LICENSE.md"
!else
  !define EFFECTIVE_LICENSE "${__FILEDIR__}\..\..\LICENSE.md"
!endif

; ---------------------------------------------------------------------------
; Product identity
; ---------------------------------------------------------------------------
!define PRODUCT_NAME "FFChan"
!define PRODUCT_EXE "FFChan.exe"
!define PRODUCT_SHELL_DLL "FFChanShell.dll"
!define PRODUCT_SHELL_MSIX "FFChanShell.msix"
!define PRODUCT_SHELL_CER "FFChanShell.cer"
!define PRODUCT_SHELL_PACKAGE_NAME "FFChan.Shell"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\FFChan"
!define APP_PATHS_KEY "Software\Microsoft\Windows\CurrentVersion\App Paths\FFChan.exe"
!define SHELL_CLSID "{7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}"
!define SHELL_APP_KEY "Software\FFChan\Shell"
!define INSTALLER_LANG_KEY "Software\FFChan\Installer"

Name "${PRODUCT_NAME} ${APP_VERSION_DISPLAY}"
Caption "${PRODUCT_NAME} ${APP_VERSION_DISPLAY}"
BrandingText " "

OutFile "${OUT_FILE}"
InstallDir "$PROGRAMFILES64\FFChan"
RequestExecutionLevel admin
AllowRootDirInstall false
AutoCloseWindow false
CRCCheck on
SetCompressor /SOLID lzma
SetCompressorDictSize 32

Icon "${ICON_FILE}"
UninstallIcon "${ICON_FILE}"

VIProductVersion "${APP_VERSION_QUAD}"
VIAddVersionKey "ProductName" "${PRODUCT_NAME}"
VIAddVersionKey "FileDescription" "FFChan Setup"
VIAddVersionKey "FileVersion" "${APP_VERSION_DISPLAY}"
VIAddVersionKey "ProductVersion" "${APP_VERSION_DISPLAY}"
VIAddVersionKey "CompanyName" "${PRODUCT_PUBLISHER}"
VIAddVersionKey "LegalCopyright" "Copyright (c) 2026 Ariasaka"
VIAddVersionKey "Comments" "${PRODUCT_URL}"

; ---------------------------------------------------------------------------
; Wizard appearance: mirrors the app's light canvas, ink and card assets
; ---------------------------------------------------------------------------
!define MUI_ABORTWARNING
!define MUI_ABORTWARNING_TEXT "$(AbortText)"
!define MUI_ABORTWARNING_CANCEL_DEFAULT
!define MUI_ICON "${ICON_FILE}"
!define MUI_UNICON "${ICON_FILE}"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "${BRANDING_DIR}\header.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_WELCOMEFINISHPAGE_BITMAP "${BRANDING_DIR}\welcome.bmp"
!define MUI_BGCOLOR "F6F7FB"
!define MUI_TEXTCOLOR "1A1D26"

!define MUI_WELCOMEPAGE_TITLE "$(WelcomeTitle)"
!define MUI_WELCOMEPAGE_TEXT "$(WelcomeText)"
!define MUI_LICENSEPAGE_TEXT_TOP "$(LicenseTop)"
!define MUI_DIRECTORYPAGE_TEXT_TOP "$(DirTop)"
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "$(FinishRun)"
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchAppDeElevated
!define MUI_FINISHPAGE_TEXT "$(FinishText)"
!define MUI_UNCONFIRMPAGE_TEXT_TOP "$(UninstallConfirm)"

!define MUI_LANGDLL_REGISTRY_ROOT "HKCU"
!define MUI_LANGDLL_REGISTRY_KEY "${INSTALLER_LANG_KEY}"
!define MUI_LANGDLL_REGISTRY_VALUENAME "Language"
!define MUI_LANGDLL_WINDOWTITLE "FFChan — 安装语言 / Setup language"
!define MUI_LANGDLL_INFO "请选择安装程序使用的语言 / Choose the installer language"

; ---------------------------------------------------------------------------
; Pages
; ---------------------------------------------------------------------------
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${EFFECTIVE_LICENSE}"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

; Chinese is listed first: the project and the app default to zh_CN.
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------
; Localized strings
; ---------------------------------------------------------------------------
LangString BrandTagline ${LANG_SIMPCHINESE} "媒体小工坊！"
LangString BrandTagline ${LANG_ENGLISH} "Media Little Studio!"

LangString WelcomeTitle ${LANG_SIMPCHINESE} "欢迎安装 FFChan"
LangString WelcomeTitle ${LANG_ENGLISH} "Welcome to FFChan"

LangString WelcomeText ${LANG_SIMPCHINESE} "本向导将把 FFChan 安装到这台电脑。首次启动会显示设置向导，可选择主题、语言与 FFmpeg。"
LangString WelcomeText ${LANG_ENGLISH} "This wizard installs FFChan on this computer. The first launch walks you through theme, language and FFmpeg."

LangString LicenseTop ${LANG_SIMPCHINESE} "FFChan 以 MIT 许可证发布；可选的内置 FFmpeg 是独立的 GPL 程序。"
LangString LicenseTop ${LANG_ENGLISH} "FFChan is MIT-licensed. The optional bundled FFmpeg is a separate GPL program."

LangString SecApp ${LANG_SIMPCHINESE} "FFChan 主程序（必需）"
LangString SecApp ${LANG_ENGLISH} "FFChan (required)"
LangString SecAppDesc ${LANG_SIMPCHINESE} "主程序、Qt 运行时与 Win11 菜单扩展。"
LangString SecAppDesc ${LANG_ENGLISH} "App, Qt runtime and Win11 menu extension."

LangString SecFFmpeg ${LANG_SIMPCHINESE} "内置 FFmpeg（推荐）"
LangString SecFFmpeg ${LANG_ENGLISH} "Bundled FFmpeg (recommended)"
LangString SecFFmpegDesc ${LANG_SIMPCHINESE} "随包 FFmpeg 与 FFprobe；取消则使用系统 FFmpeg。"
LangString SecFFmpegDesc ${LANG_ENGLISH} "Bundles FFmpeg + FFprobe; clear to use a system FFmpeg."

LangString SecOpenWith ${LANG_SIMPCHINESE} "添加到系统“打开方式”"
LangString SecOpenWith ${LANG_ENGLISH} "Register for Open With"
LangString SecOpenWithDesc ${LANG_SIMPCHINESE} "让 FFChan 出现在文件“打开方式”列表中（不改变任何文件默认打开程序）。"
LangString SecOpenWithDesc ${LANG_ENGLISH} "Show FFChan in Explorer's Open With list without changing any default app."

LangString SecDesktop ${LANG_SIMPCHINESE} "创建桌面快捷方式"
LangString SecDesktop ${LANG_ENGLISH} "Desktop shortcut"
LangString SecDesktopDesc ${LANG_SIMPCHINESE} "在公共桌面放置快捷方式。"
LangString SecDesktopDesc ${LANG_ENGLISH} "Shortcut on the public desktop."

LangString DirTop ${LANG_SIMPCHINESE} "选择 FFChan 的安装位置。安装到 Program Files 时，设置会保存在当前用户的 AppData 目录中。"
LangString DirTop ${LANG_ENGLISH} "Choose where FFChan should be installed. Under Program Files, settings are stored in the current user's AppData folder."

LangString AbortText ${LANG_SIMPCHINESE} "确定要退出 FFChan 安装程序吗？"
LangString AbortText ${LANG_ENGLISH} "Are you sure you want to quit the FFChan installer?"

LangString MsgAppRunning ${LANG_SIMPCHINESE} "FFChan 正在运行。请关闭它，然后选择“重试”继续。"
LangString MsgAppRunning ${LANG_ENGLISH} "FFChan is running. Close it and choose Retry to continue."

LangString MsgUninstallRunning ${LANG_SIMPCHINESE} "FFChan 正在运行。请先关闭它再卸载。"
LangString MsgUninstallRunning ${LANG_ENGLISH} "FFChan is running. Close it before uninstalling."

LangString MsgNeedWin10 ${LANG_SIMPCHINESE} "FFChan 需要 64 位 Windows 10 或更高版本。"
LangString MsgNeedWin10 ${LANG_ENGLISH} "FFChan requires 64-bit Windows 10 or later."

LangString MsgNeedX64 ${LANG_SIMPCHINESE} "这是 64 位 FFChan 安装程序，但当前 Windows 不是 64 位。"
LangString MsgNeedX64 ${LANG_ENGLISH} "This is the 64-bit FFChan installer, but Windows is not 64-bit."

LangString MsgNeedArm64 ${LANG_SIMPCHINESE} "这是 Windows on ARM 安装程序，请下载 x64 版本安装包。"
LangString MsgNeedArm64 ${LANG_ENGLISH} "This is the Windows on ARM installer. Please download the x64 package instead."

LangString FinishRun ${LANG_SIMPCHINESE} "立即运行 FFChan"
LangString FinishRun ${LANG_ENGLISH} "Launch FFChan"

LangString FinishText ${LANG_SIMPCHINESE} "FFChan 已安装完成。首次启动会引导你选择主题、语言与 FFmpeg。"
LangString FinishText ${LANG_ENGLISH} "FFChan is installed. The first launch walks you through theme, language and FFmpeg."

LangString UninstallConfirm ${LANG_SIMPCHINESE} "将从本机移除 FFChan。你的个人设置与任务历史会保留。"
LangString UninstallConfirm ${LANG_ENGLISH} "FFChan will be removed from this computer. Your settings and task history are kept."

LangString UninstallShortcut ${LANG_SIMPCHINESE} "卸载 FFChan"
LangString UninstallShortcut ${LANG_ENGLISH} "Uninstall FFChan"

LangString MsgRemovingPrevious ${LANG_SIMPCHINESE} "正在移除旧版本……"
LangString MsgRemovingPrevious ${LANG_ENGLISH} "Removing the previous version..."

; ---------------------------------------------------------------------------
; Helpers
; ---------------------------------------------------------------------------
Function CheckAppRunning
  ${Do}
    ; findstr exits 0 only when the image is actually present; plain tasklist
    ; prints an informational line, so filter it out.
    nsExec::ExecToStack `cmd /C tasklist /FI "IMAGENAME eq ${PRODUCT_EXE}" /NH | findstr /I /C:"${PRODUCT_EXE}"`
    Pop $0
    Pop $1
    ${If} $0 != "0"
      Return
    ${EndIf}
    ${If} ${Silent}
      SetErrorLevel 2
      Quit
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(MsgAppRunning)" /SD IDCANCEL IDRETRY retry
    SetErrorLevel 2
    Quit
    retry:
  ${Loop}
FunctionEnd

Function un.CheckAppRunning
  ${Do}
    nsExec::ExecToStack `cmd /C tasklist /FI "IMAGENAME eq ${PRODUCT_EXE}" /NH | findstr /I /C:"${PRODUCT_EXE}"`
    Pop $0
    Pop $1
    ${If} $0 != "0"
      Return
    ${EndIf}
    ${If} ${Silent}
      SetErrorLevel 2
      Quit
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(MsgUninstallRunning)" /SD IDCANCEL IDRETRY unretry
    SetErrorLevel 2
    Quit
    unretry:
  ${Loop}
FunctionEnd

; Run the previous version's uninstaller, but only when the registry proves the
; directory belongs to FFChan. This keeps a user-chosen install directory from
; accumulating stale Qt DLLs across upgrades without ever touching a random
; uninstall.exe the user may have pointed us at.
Function UninstallPrevious
  ${IfNot} ${FileExists} "$INSTDIR\uninstall.exe"
    Return
  ${EndIf}
  ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
  ${If} $0 == ""
    Return
  ${EndIf}
  ${If} $0 != "$INSTDIR"
    Return
  ${EndIf}
  DetailPrint "$(MsgRemovingPrevious)"
  ExecWait '"$INSTDIR\uninstall.exe" /S _?=$INSTDIR'
  Delete "$INSTDIR\uninstall.exe"
FunctionEnd


Function un.onInit
  SetRegView 64
  SetShellVarContext all

  ; Prefer the machine-wide copy written at install time: the uninstaller may
  ; be started by an administrator other than the installing user.
  ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLanguage"
  ${If} $0 == ""
    ReadRegStr $0 HKCU "${INSTALLER_LANG_KEY}" "Language"
  ${EndIf}
  ${If} $0 != ""
    StrCpy $LANGUAGE $0
  ${EndIf}

  Call un.CheckAppRunning
FunctionEnd

; ---------------------------------------------------------------------------
; Install
; ---------------------------------------------------------------------------
Section "$(SecApp)" SEC_APP
  SectionIn RO
  SetShellVarContext all
  SetOverwrite on

  Call CheckAppRunning
  Call UninstallPrevious

  SetOutPath "$INSTDIR"
  ; Never ship a packing machine's portable config (see CONFIG.md).
  File /r /x ffmpeg /x ffchan_config.yaml /x ffchan_history.json /x *.pdb "${DIST_DIR}\*"

  ; Trust the self-signed certificate for the Windows 11 sparse package once
  ; during elevated setup so enabling the context menu in Settings needs no UAC.
  ${If} ${FileExists} "$INSTDIR\${PRODUCT_SHELL_CER}"
    nsExec::Exec `"$SYSDIR\certutil.exe" -addstore -f TrustedPeople "$INSTDIR\${PRODUCT_SHELL_CER}"`
    Pop $0
  ${EndIf}

  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; "Run" and "Open with" entry points.
  WriteRegStr HKLM "${APP_PATHS_KEY}" "" "$INSTDIR\${PRODUCT_EXE}"
  WriteRegStr HKLM "${APP_PATHS_KEY}" "Path" "$INSTDIR"

  ; Start Menu.
  CreateDirectory "$SMPROGRAMS\FFChan"
  CreateShortCut "$SMPROGRAMS\FFChan\FFChan.lnk" "$INSTDIR\${PRODUCT_EXE}" "" "$INSTDIR\${PRODUCT_EXE}" 0
  CreateShortCut "$SMPROGRAMS\FFChan\$(UninstallShortcut).lnk" "$INSTDIR\uninstall.exe" "" "$INSTDIR\uninstall.exe" 0

  ; Add/Remove Programs entry.
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION_DISPLAY}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${PRODUCT_EXE},0"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "${PRODUCT_PUBLISHER}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "URLInfoAbout" "${PRODUCT_URL}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallSource" "$EXEDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" `"$INSTDIR\uninstall.exe"`
  WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" `"$INSTDIR\uninstall.exe" /S`
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLanguage" "$LANGUAGE"
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1

  !insertmacro MUI_LANGDLL_SAVELANGUAGE

  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "EstimatedSize" $0
SectionEnd

!if "${FFMPEG_PRESENT}" == "1"
Section "$(SecFFmpeg)" SEC_FFMPEG
  SetOutPath "$INSTDIR\ffmpeg"
  File /r "${DIST_DIR}\ffmpeg\*"
SectionEnd
!endif

!macro RegisterOpenWithExt ext
  WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT_EXE}\SupportedTypes" ".${ext}" ""
  WriteRegStr HKLM "Software\FFChan\Capabilities\FileAssociations" ".${ext}" "FFChan.OpenWith"
!macroend

Section "$(SecOpenWith)" SEC_OPENWITH
  WriteRegStr HKLM "Software\Classes\FFChan.OpenWith" "" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\Classes\FFChan.OpenWith" "FriendlyTypeName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\Classes\FFChan.OpenWith\DefaultIcon" "" "$INSTDIR\${PRODUCT_EXE},0"
  WriteRegStr HKLM "Software\Classes\FFChan.OpenWith\shell\open" "FriendlyAppName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\Classes\FFChan.OpenWith\shell\open\command" "" `"$INSTDIR\${PRODUCT_EXE}" "%1"`

  WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT_EXE}" "FriendlyAppName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT_EXE}\DefaultIcon" "" "$INSTDIR\${PRODUCT_EXE},0"
  WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT_EXE}\shell\open" "FriendlyAppName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT_EXE}\shell\open\command" "" `"$INSTDIR\${PRODUCT_EXE}" "%1"`

  WriteRegStr HKLM "Software\Classes\SystemFileAssociations\video\OpenWithList\${PRODUCT_EXE}" "" ""
  WriteRegStr HKLM "Software\Classes\SystemFileAssociations\audio\OpenWithList\${PRODUCT_EXE}" "" ""
  WriteRegStr HKLM "Software\Classes\SystemFileAssociations\image\OpenWithList\${PRODUCT_EXE}" "" ""
  WriteRegStr HKLM "Software\Classes\SystemFileAssociations\text\OpenWithList\${PRODUCT_EXE}" "" ""

  WriteRegStr HKLM "Software\FFChan\Capabilities" "ApplicationName" "${PRODUCT_NAME}"
  WriteRegStr HKLM "Software\FFChan\Capabilities" "ApplicationDescription" "FFChan Media, Image, Code & Document Studio"
  WriteRegStr HKLM "Software\RegisteredApplications" "${PRODUCT_NAME}" "Software\FFChan\Capabilities"

  !insertmacro RegisterOpenWithExt "mp4"
  !insertmacro RegisterOpenWithExt "mkv"
  !insertmacro RegisterOpenWithExt "webm"
  !insertmacro RegisterOpenWithExt "mov"
  !insertmacro RegisterOpenWithExt "avi"
  !insertmacro RegisterOpenWithExt "flv"
  !insertmacro RegisterOpenWithExt "ts"
  !insertmacro RegisterOpenWithExt "wmv"
  !insertmacro RegisterOpenWithExt "gif"
  !insertmacro RegisterOpenWithExt "mp3"
  !insertmacro RegisterOpenWithExt "m4a"
  !insertmacro RegisterOpenWithExt "flac"
  !insertmacro RegisterOpenWithExt "wav"
  !insertmacro RegisterOpenWithExt "ogg"
  !insertmacro RegisterOpenWithExt "opus"
  !insertmacro RegisterOpenWithExt "aac"
  !insertmacro RegisterOpenWithExt "png"
  !insertmacro RegisterOpenWithExt "jpg"
  !insertmacro RegisterOpenWithExt "jpeg"
  !insertmacro RegisterOpenWithExt "jfif"
  !insertmacro RegisterOpenWithExt "webp"
  !insertmacro RegisterOpenWithExt "avif"
  !insertmacro RegisterOpenWithExt "bmp"
  !insertmacro RegisterOpenWithExt "ico"
  !insertmacro RegisterOpenWithExt "tiff"
  !insertmacro RegisterOpenWithExt "svg"
  !insertmacro RegisterOpenWithExt "heic"
  !insertmacro RegisterOpenWithExt "pdf"
  !insertmacro RegisterOpenWithExt "doc"
  !insertmacro RegisterOpenWithExt "docx"
  !insertmacro RegisterOpenWithExt "wps"
  !insertmacro RegisterOpenWithExt "ofd"
  !insertmacro RegisterOpenWithExt "odt"
  !insertmacro RegisterOpenWithExt "rtf"
  !insertmacro RegisterOpenWithExt "ppt"
  !insertmacro RegisterOpenWithExt "pptx"
  !insertmacro RegisterOpenWithExt "odp"
  !insertmacro RegisterOpenWithExt "xls"
  !insertmacro RegisterOpenWithExt "xlsx"
  !insertmacro RegisterOpenWithExt "ods"
  !insertmacro RegisterOpenWithExt "epub"
  !insertmacro RegisterOpenWithExt "txt"
  !insertmacro RegisterOpenWithExt "md"
  !insertmacro RegisterOpenWithExt "html"
  !insertmacro RegisterOpenWithExt "json"
  !insertmacro RegisterOpenWithExt "yaml"
  !insertmacro RegisterOpenWithExt "yml"
  !insertmacro RegisterOpenWithExt "xml"
  !insertmacro RegisterOpenWithExt "py"
  !insertmacro RegisterOpenWithExt "js"
  !insertmacro RegisterOpenWithExt "cpp"
  !insertmacro RegisterOpenWithExt "h"
  !insertmacro RegisterOpenWithExt "go"
  !insertmacro RegisterOpenWithExt "rs"

  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section "$(SecDesktop)" SEC_DESKTOP
  CreateShortCut "$DESKTOP\FFChan.lnk" "$INSTDIR\${PRODUCT_EXE}" "" "$INSTDIR\${PRODUCT_EXE}" 0
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_APP} "$(SecAppDesc)"
  !if "${FFMPEG_PRESENT}" == "1"
    !insertmacro MUI_DESCRIPTION_TEXT ${SEC_FFMPEG} "$(SecFFmpegDesc)"
  !endif
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_OPENWITH} "$(SecOpenWithDesc)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DESKTOP} "$(SecDesktopDesc)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function LaunchAppDeElevated
  ; Setup runs elevated (RequestExecutionLevel admin). Launching through the
  ; interactive user's Explorer starts FFChan de-elevated so it uses AppData
  ; instead of writing admin-owned config into Program Files, and keeps
  ; Explorer drag-and-drop working across UIPI.
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\${PRODUCT_EXE}"'
FunctionEnd

Function .onInit
  SetRegView 64
  SetShellVarContext all

  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "$(MsgNeedWin10)"
    Quit
  ${EndIf}

  !if "${APP_ARCH}" == "arm64"
    ReadEnvStr $0 "PROCESSOR_ARCHITECTURE"
    ReadEnvStr $1 "PROCESSOR_ARCHITEW6432"
    ${If} $0 != "ARM64"
    ${AndIf} $1 != "ARM64"
      MessageBox MB_OK|MB_ICONSTOP "$(MsgNeedArm64)"
      Quit
    ${EndIf}
  !else
    ${IfNot} ${RunningX64}
      MessageBox MB_OK|MB_ICONSTOP "$(MsgNeedX64)"
      Quit
    ${EndIf}
  !endif

  ; InstallDirRegKey would have read the 32-bit registry view before .onInit
  ; could switch to 64-bit. Resolve the previous directory here instead; an
  ; explicit /D is applied before .onInit and therefore still wins.
  ${If} $INSTDIR == "$PROGRAMFILES64\FFChan"
    ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 != ""
      StrCpy $INSTDIR $0
    ${EndIf}
  ${EndIf}

  ; Language chooser (remembered in HKCU, skipped when silent).
  !insertmacro MUI_LANGDLL_DISPLAY

  ; Desktop shortcut is opt-in, matching the component description.
  SectionSetFlags ${SEC_DESKTOP} 0
FunctionEnd

; ---------------------------------------------------------------------------
; Uninstall
; ---------------------------------------------------------------------------
Section "Uninstall"
  SetShellVarContext all
  SetOutPath "$TEMP"

  ; Shortcuts (both language spellings of the uninstall shortcut).
  Delete "$SMPROGRAMS\FFChan\FFChan.lnk"
  Delete "$SMPROGRAMS\FFChan\$(UninstallShortcut).lnk"
  Delete "$SMPROGRAMS\FFChan\Uninstall FFChan.lnk"
  Delete "$SMPROGRAMS\FFChan\卸载 FFChan.lnk"
  RMDir "$SMPROGRAMS\FFChan"
  Delete "$DESKTOP\FFChan.lnk"

  ; Per-user Explorer integration written by FFChan's settings page. The
  ; CLSID/verb names are unique to FFChan, so removing them cannot affect
  ; another application; a still-installed portable copy re-registers itself
  ; the next time it starts.
  DeleteRegKey HKCU "Software\Classes\*\shell\FFChan"
  DeleteRegKey HKCU "Software\Classes\Directory\shell\FFChan"
  DeleteRegKey HKCU "Software\Classes\Directory\Background\shell\FFChan"
  DeleteRegKey HKCU "Software\Classes\*\shellex\ContextMenuHandlers\FFChan"
  DeleteRegKey HKCU "Software\Classes\Directory\shellex\ContextMenuHandlers\FFChan"
  DeleteRegKey HKCU "Software\Classes\Directory\Background\shellex\ContextMenuHandlers\FFChan"
  DeleteRegKey HKCU "Software\Classes\CLSID\${SHELL_CLSID}"
  DeleteRegKey HKCU "${SHELL_APP_KEY}"
  DeleteRegKey HKCU "Software\Classes\FFChan.OpenWith"
  DeleteRegKey HKCU "Software\Classes\Applications\${PRODUCT_EXE}"
  DeleteRegKey HKCU "Software\Classes\SystemFileAssociations\video\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKCU "Software\Classes\SystemFileAssociations\audio\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKCU "Software\Classes\SystemFileAssociations\image\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKCU "Software\Classes\SystemFileAssociations\text\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKCU "Software\FFChan\Capabilities"
  DeleteRegValue HKCU "Software\RegisteredApplications" "${PRODUCT_NAME}"
  DeleteRegKey HKLM "Software\Classes\FFChan.OpenWith"
  DeleteRegKey HKLM "Software\Classes\Applications\${PRODUCT_EXE}"
  DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\video\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\audio\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\image\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\text\OpenWithList\${PRODUCT_EXE}"
  DeleteRegKey HKLM "Software\FFChan\Capabilities"
  DeleteRegValue HKLM "Software\RegisteredApplications" "${PRODUCT_NAME}"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "FFChan"
  DeleteRegKey HKCU "${INSTALLER_LANG_KEY}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'

  ; Remove the Windows 11 sparse package and its trusted signing certificate.
  nsExec::Exec `powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "Get-AppxPackage -Name '${PRODUCT_SHELL_PACKAGE_NAME}' -ErrorAction SilentlyContinue | Remove-AppxPackage -ErrorAction SilentlyContinue"`
  Pop $0
  nsExec::Exec `"$SYSDIR\certutil.exe" -delstore TrustedPeople "FFChan"`
  Pop $0

  ; Application payload. User data (ffchan_config.yaml / ffchan_history.json)
  ; is deliberately left in place; RMDir below only removes an empty directory.
  Delete "$INSTDIR\${PRODUCT_EXE}"
  Delete "$INSTDIR\${PRODUCT_SHELL_DLL}"
  Delete "$INSTDIR\${PRODUCT_SHELL_MSIX}"
  Delete "$INSTDIR\${PRODUCT_SHELL_CER}"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\LICENSE.md"
  Delete "$INSTDIR\qt.conf"
  Delete "$INSTDIR\uninstall.exe"

  RMDir /r "$INSTDIR\qml"
  RMDir /r "$INSTDIR\platforms"
  RMDir /r "$INSTDIR\styles"
  RMDir /r "$INSTDIR\imageformats"
  RMDir /r "$INSTDIR\iconengines"
  RMDir /r "$INSTDIR\generic"
  RMDir /r "$INSTDIR\networkinformation"
  RMDir /r "$INSTDIR\tls"
  RMDir /r "$INSTDIR\multimedia"
  RMDir /r "$INSTDIR\sqldrivers"
  RMDir /r "$INSTDIR\texttospeech"
  RMDir /r "$INSTDIR\virtualkeyboard"
  RMDir /r "$INSTDIR\scenegraph"
  RMDir /r "$INSTDIR\qmltooling"
  RMDir /r "$INSTDIR\effects"
  RMDir /r "$INSTDIR\ffmpeg"
  RMDir "$INSTDIR"

  DeleteRegKey HKLM "${UNINSTALL_KEY}"
  DeleteRegKey HKLM "${APP_PATHS_KEY}"
SectionEnd
