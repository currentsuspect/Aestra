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
;    update brought are not in Inno's list. Sounds stay: up to beta.2, Aestra put the recordings, bounces and first
;    export of a song that was never saved in there (RemoveAppFolder below). That is only safe because the folder is Aestra's alone: the folder page
;    is disabled, Setup refuses any other folder (a /DIR= on the command line, or one an older install remembered),
;    and the delete entries only apply when the folder is the default one ([Code] below). Projects, settings and licences live in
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

#if Ver < EncodeVer(6, 6, 0)
  #error This script needs Inno Setup 6.6.0 or later (dark wizard style).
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
; Each install writes the uninstall log afresh, so delete entries from an earlier beta (which removed {app}.new and
; {app}.old, and {app} with any sounds in it, unconditionally) don't carry over.
UninstallLogMode=overwrite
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
; Dark wizard in the website's grey; the orange and the mark are in the two pictures (installer/wizard, drawn by
; make_images.py), which Inno shows as drawn. Windows draws the buttons, boxes and progress bar itself.
WizardStyle=modern dark
DisableWelcomePage=no
WizardImageFile=wizard\banner-202x386.png,wizard\banner-269x515.png,wizard\banner-336x643.png,wizard\banner-403x772.png,wizard\banner-430x824.png
WizardSmallImageFile=wizard\corner-58.png,wizard\corner-77.png,wizard\corner-97.png,wizard\corner-116.png,wizard\corner-124.png
Compression=lzma2/max
SolidCompression=yes
LicenseFile={#SourceDir}\LICENSE

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
; A middle dot in place of the dash in the window title, as Aestra writes it.
SetupWindowTitle=Setup · %1
WelcomeLabel2=This will install [name/ver] on your computer. It installs just for you, so Windows won't ask for an administrator password.%n%nIt is recommended that you close all other applications before continuing.
FinishedLabel=Setup has finished installing [name] on your computer. You'll find it in the Start menu.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
// The uninstaller deletes the whole app folder (point 3 at the top), so that folder must be Aestra's own.
function DefaultAppDir(): String;
begin
  Result := ExpandConstant('{autopf}\{#AppName}');
end;

function IsDefaultAppDir(): Boolean;
begin
  Result := CompareText(RemoveBackslashUnlessRoot(ExpandConstant('{app}')), DefaultAppDir()) = 0;
end;

// AestraUpdater runs from a temporary copy (AestraLicense/src/UpdateInstall.cpp). After it swaps a new version in, it
// watches that version start and keeps {app}.old as the way back, so Setup and the uninstaller must not touch the app
// folders until it has finished.
function GetTickCount(): Cardinal; external 'GetTickCount@kernel32.dll stdcall';

// 0: no updater running. 1: one is running. 2: Windows would not say (WMI unavailable or failed).
function UpdaterState(): Integer;
var
  Locator, Service, Found: Variant;
begin
  Result := 2;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    // 128 = wbemConnectFlagUseMaxWait: give up on a WMI service that does not answer, instead of waiting for ever.
    Service := Locator.ConnectServer('.', 'root\CIMV2', '', '', '', '', 128);
    Found := Service.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = ''AestraUpdater.exe''');
    if Found.Count > 0 then Result := 1 else Result := 0;
  except
    Result := 2;
  end;
end;

function UpdaterRunning(): Boolean;
begin
  Result := UpdaterState() = 1;
end;

// Waits about two minutes, by the clock, for a running update to finish. The limit is checked between looks: a single
// WMI look that is slow to answer can run past it. False if the update is still running.
function WaitForUpdater(): Boolean;
var
  Start: Cardinal;
begin
  Result := True;
  Start := GetTickCount();
  while UpdaterRunning() do begin
    if GetTickCount() - Start > 120000 then begin
      Result := False;
      exit;
    end;
    Sleep(1000);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if CompareText(RemoveBackslashUnlessRoot(WizardDirValue()), DefaultAppDir()) <> 0 then
    Result := '{#AppName} installs only to ' + DefaultAppDir() + '. Run Setup again without /DIR.'
  else if not WaitForUpdater() then
    Result := '{#AppName} is still finishing an update. Run Setup again once {#AppName} has started.';
end;

function InitializeUninstall(): Boolean;
begin
  Result := WaitForUpdater();
  if not Result then
    SuppressibleMsgBox('{#AppName} is still finishing an update. Uninstall it again once {#AppName} has started.',
      mbInformation, MB_OK, IDOK);
end;

function IsSound(Name: String): Boolean;
var
  Ending: String;
begin
  Ending := Lowercase(ExtractFileExt(Name));
  Result := (Ending = '.wav') or (Ending = '.flac') or (Ending = '.mp3');
end;

// Deletes an app folder, all but the sounds in it: Recordings, Renders and exported songs are the user's, and songs
// still name them by this path. With none there, the folder goes too (RemoveDir only removes an empty one).
procedure RemoveAppFolder(Dir: String);
var
  Found: TFindRec;
  IsDir: Boolean;
begin
  if FindFirst(Dir + '\*', Found) then begin
    try
      repeat
        IsDir := (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0;
        if (Found.Name = '.') or (Found.Name = '..') then
          Continue;
        if IsDir and ((CompareText(Found.Name, 'Recordings') = 0) or (CompareText(Found.Name, 'Renders') = 0)) then
          RemoveDir(Dir + '\' + Found.Name)
        else if IsDir or not IsSound(Found.Name) then
          DelTree(Dir + '\' + Found.Name, IsDir, True, True);
      until not FindNext(Found);
    finally
      FindClose(Found);
    end;
  end;
  RemoveDir(Dir);
end;

// Looks again once the uninstall is confirmed, since an update can start while the confirmation is open. The update's
// own folders ({app}.new, {app}.old) are removed last, and only when Windows says no updater is running: the backup is
// the updater's way back, and a folder left behind costs only disk space.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    WaitForUpdater();
  if (CurUninstallStep = usPostUninstall) and IsDefaultAppDir() then begin
    RemoveAppFolder(ExpandConstant('{app}'));
    if UpdaterState() = 0 then begin
      DelTree(ExpandConstant('{app}') + '.new', True, True, True);
      RemoveAppFolder(ExpandConstant('{app}') + '.old');
    end;
  end;
end;
