; © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
;
; Aestra for Windows: the installer (Inno Setup 6).
;
; It installs the same folder testers have been unzipping (Aestra.exe, AestraPluginHost.exe, AestraUpdater.exe,
; AestraAssets, the DLLs and the app-local Visual C++ runtime), so the installer and the update package can never
; disagree about what Aestra is. .github/workflows/beta-installer.yml builds that folder and runs:
;
;   ISCC.exe /DAppVersion=0.8.3-rc.4 /DSourceDir=<folder> /DOutputDir=<dir> installer\installer.iss
;
; Three choices here exist because of how Aestra updates itself (AestraLicense/src/UpdateInstall.cpp):
;
; 1. Per-user, never Program Files. The in-app updater swaps the whole app folder for a new one (Aestra ->
;    Aestra.old, Aestra.new -> Aestra), so the folder's PARENT must be writable without asking for admin rights.
;    %LOCALAPPDATA%\Programs is; Program Files is not. PrivilegesRequired=lowest and no override.
; 2. The uninstaller lives outside the app folder (UninstallFilesDir). An in-app update replaces the folder with the
;    package's contents, which carry no unins000.exe; an uninstaller kept inside would vanish on the first update and
;    "Uninstall" in Windows Settings would fail from then on.
; 3. Uninstall removes the whole app folder (and any .new/.old left by an interrupted update), because files an
;    update brought are not in Inno's list. That is only safe because the folder is Aestra's alone: the folder page
;    is disabled, so nobody can point the install at Documents. Projects, settings and licences live in
;    %APPDATA% / %LOCALAPPDATA%, outside the app folder, and are never touched.

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\Aestra-windows-x64"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

#define AppName       "Aestra"
#define AppPublisher  "Aestra Studios"
#define AppURL        "https://www.aestra.studio"
#define AppExeName    "Aestra.exe"

[Setup]
; Never change AppId: it is how Windows knows a new installer upgrades the Aestra already there.
AppId={{741DF62A-EC4D-4D1B-9B55-47426D313B64}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}/download

PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=
DefaultDirName={autopf}\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
UninstallFilesDir={localappdata}\{#AppPublisher}\Uninstall\{#AppName}
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}

ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

; Closes a running Aestra (with the user's OK) before replacing it, so installing over it works.
CloseApplications=yes
RestartApplications=no

OutputDir={#OutputDir}
OutputBaseFilename=Aestra-{#AppVersion}-windows-x64-setup
SetupIconFile=..\Source\aestra.ico
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
LicenseFile={#SourceDir}\LICENSE

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
Type: filesandordirs; Name: "{app}.new"
Type: filesandordirs; Name: "{app}.old"
