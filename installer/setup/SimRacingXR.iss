; SimRacingXR's installer (milestone M16; SR-12, IF-10, AT-10). Owner: openxr-integration-dev.
; Built with Inno Setup 6.3 or later from the rig bundle, as CI does:
;   ISCC.exe /DBundle=<folder of simracingxr-rig> /O<output folder> installer\setup\SimRacingXR.iss
;
; For the current Windows account, no admin rights. The program goes to
; %LOCALAPPDATA%\Programs\SimRacingXR. The settings and logs in %LOCALAPPDATA%\SimRacingXR
; are the person's own: nothing here reads, changes or removes them.
; srxr.exe does the OpenXR registration, so that the layer's name and variables stay in
; the manifest alone. The installer isn't signed yet, so Windows warns about it.

#ifndef Bundle
  #error Give the rig bundle's folder: /DBundle=<folder>
#endif
#ifndef AppVersion
  #define AppVersion "0.16.0"
#endif

[Setup]
; Never change the AppId: Windows and the next version know the program by it.
AppId={{6C0E0E0B-3B0B-4C55-9F3B-5B7C1B0B7A16}
AppName=SimRacingXR
AppVersion={#AppVersion}
AppVerName=SimRacingXR {#AppVersion}
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
DefaultDirName={autopf}\SimRacingXR
DisableProgramGroupPage=yes
DefaultGroupName=SimRacingXR
UninstallDisplayIcon={app}\SimRacingXR_Launcher.exe
OutputBaseFilename=SimRacingXR-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
; InUse below asks the person to close what runs; nothing is closed for them.
CloseApplications=no

[Files]
Source: "{#Bundle}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\SimRacingXR"; Filename: "{app}\SimRacingXR_Launcher.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\SimRacingXR_Launcher.exe"; Description: "Start SimRacingXR"; Flags: nowait postinstall skipifsilent unchecked

[Code]
// A file that runs or is loaded can't be opened for writing.
function Busy(const Name: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if not FileExists(Name) then
    Exit;
  try
    Stream := TFileStream.Create(Name, $0012);  // read and write, shared with nobody
    Stream.Free;
  except
    Result := True;
  end;
end;

function InUse(): String;
begin
  Result := '';
  if Busy(ExpandConstant('{app}\layer\SimRacingXR_Layer.dll')) then
    Result := 'A game is using SimRacingXR. Close the game, then try again.'
  else if Busy(ExpandConstant('{app}\SimRacingXR_Launcher.exe')) then
    Result := 'SimRacingXR is running. Close its window, then try again.'
  else if Busy(ExpandConstant('{app}\bench\SimRacingXR.exe')) then
    Result := 'The bench app is running. Close it, then try again.';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := InUse();
end;

function Srxr(const Command: String): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{app}\srxr.exe'), Command, '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and not Srxr('register') then
    SuppressibleMsgBox('SimRacingXR is installed, but its OpenXR layer could not be registered. Start SimRacingXR and click Register layer.',
      mbError, MB_OK, IDOK);
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Installed: Cardinal;
begin
  if CurPageID <> wpFinished then
    Exit;
  if not RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\X64', 'Installed', Installed) or (Installed <> 1) then
    WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10#13#10 +
      'The bench app also needs the Microsoft Visual C++ Redistributable (x64), which is not on this PC. Games work without it.';
end;

function InitializeUninstall(): Boolean;
var
  Problem: String;
begin
  Problem := InUse();
  Result := Problem = '';
  if not Result then
    SuppressibleMsgBox(Problem, mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    if not Srxr('unregister') then
      SuppressibleMsgBox('The OpenXR layer could not be unregistered. OpenXR skips an entry whose file is gone, so games still start.',
        mbError, MB_OK, IDOK);
  end
  else if CurUninstallStep = usPostUninstall then
    SuppressibleMsgBox('SimRacingXR is removed. Your rigs, masks and logs are kept in' + #13#10 +
      ExpandConstant('{localappdata}\SimRacingXR') + #13#10 + 'Delete that folder if you do not want them any more.',
      mbInformation, MB_OK, IDOK);
end;
