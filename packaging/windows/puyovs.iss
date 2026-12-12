; Per-user installer for PuyoVS (the maintained fork). Built by packaging/windows/package-windows.ps1:
;   ISCC /DAppVersion=<x.y.z> /DStageDir=<staged folder> /O<output folder> puyovs.iss
;
; No admin rights: installs to %LOCALAPPDATA%\Programs\PuyoVS (the same default as CMake), which
; only this user can write, so no other account can replace PuyoVS.exe or its DLLs.

#ifndef AppVersion
  #error Pass /DAppVersion=<version>
#endif
#ifndef StageDir
  #error Pass /DStageDir=<staged folder>
#endif

[Setup]
AppId={{8C161602-F521-46A0-A3A2-4D30E523DC7C}
AppName=PuyoVS
AppVersion={#AppVersion}
AppPublisher=logm1lo
AppPublisherURL=https://github.com/logm1lo/puyovs
AppSupportURL=https://github.com/logm1lo/puyovs/issues
DefaultDirName={userpf}\PuyoVS
DefaultGroupName=PuyoVS
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\..\LICENSE.md
SetupIconFile=..\..\Client\redpuyo.ico
UninstallDisplayIcon={app}\PuyoVS.exe
OutputBaseFilename=PuyoVS-{#AppVersion}-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\PuyoVS"; Filename: "{app}\PuyoVS.exe"
Name: "{userdesktop}\PuyoVS"; Filename: "{app}\PuyoVS.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\PuyoVS.exe"; Description: "{cm:LaunchProgram,PuyoVS}"; Flags: nowait postinstall skipifsilent
; After a silent update started by the game (Client/updater.cpp passes /UPDATEDBYGAME=1), start
; the game again. Other silent installs (scripts, winget) don't start it.
Filename: "{app}\PuyoVS.exe"; Flags: nowait skipifnotsilent; Check: UpdatedByGame

[Code]
function UpdatedByGame: Boolean;
begin
  Result := ExpandConstant('{param:UPDATEDBYGAME|0}') = '1';
end;
