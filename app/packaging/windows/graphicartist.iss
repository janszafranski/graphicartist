; Inno Setup 6 script for the Windows installer of just a... GRAPHICartist (JAN-978).
;
; Built by .github/workflows/windows.yml, which passes:
;   /DAppVersion=2.612-01        the VERSION file
;   /DDistDir=...\dist           graphicartist.exe after windeployqt
;   /DOutDir=...                 where the setup .exe goes
;
; Unsigned: Windows SmartScreen warns on first run ("More info" -> "Run anyway").
; Per-user by default so it installs without an administrator; the dialog
; offers all-users as well.

#define AppName "just a… GRAPHICartist"
#define AppExe "graphicartist.exe"

[Setup]
; A fixed GUID: it is how a newer installer finds and replaces an older one.
AppId={{5B0E7C1A-6D1F-4C8E-9A57-2F3D8E4B9C61}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=just a... collection of apps
AppPublisherURL=https://github.com/janszafranski/graphicartist
DefaultDirName={autopf}\graphicartist
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=graphicartist.ico
UninstallDisplayIcon={app}\{#AppExe}
OutputDir={#OutDir}
OutputBaseFilename=graphicartist-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assocjai"; Description: "Open .jai drawings with {#AppName}"; GroupDescription: "File types:"

[Files]
Source: "{#DistDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.jai\OpenWithProgids"; ValueType: string; ValueName: "graphicartist.jai"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assocjai
Root: HKA; Subkey: "Software\Classes\graphicartist.jai"; ValueType: string; ValueName: ""; ValueData: "{#AppName} drawing"; Flags: uninsdeletekey; Tasks: assocjai
Root: HKA; Subkey: "Software\Classes\graphicartist.jai\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assocjai
Root: HKA; Subkey: "Software\Classes\graphicartist.jai\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assocjai

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
