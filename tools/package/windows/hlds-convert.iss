; The hub's setup for Windows (Inno Setup 6), one for each processor:
;
;   ISCC /DSource=<folder> /DArch=x64|arm64|x86 /DVersion=v0.8.0 /DOut=<folder> hlds-convert.iss
;
; <folder> is the one the portable .zip is made of. It goes into the player's
; own programs, so that neither it nor an update asks for an administrator.
; The hub updates itself by running the next one with /SILENT and
; /hubupdate=yes (gui/Updater.cpp), which opens it again after.
#if !Defined(Source) || !Defined(Arch) || !Defined(Version) || !Defined(Out)
  #error Give Source, Arch, Version and Out
#endif
#if Arch == "x64"
  #define Processors "x64compatible"
#elif Arch == "arm64"
  #define Processors "arm64"
#elif Arch == "x86"
  #define Processors "x86compatible"
#else
  #error Arch is x64, arm64 or x86
#endif

[Setup]
; (Never changed: by it a new version finds the one it replaces.)
AppId={{6E0B7E0C-52D7-4C0B-9A53-0E6B0C8B6F1D}
AppName=Half-Life DS Hub
AppVersion={#Version}
AppVerName=Half-Life DS Hub {#Version}
AppPublisher=CrowbarDS
AppPublisherURL=https://crowbards.github.io/Half-Life-NDS-Port/
AppSupportURL=https://github.com/CrowbarDS/Half-Life-NDS-Port/issues
AppUpdatesURL=https://crowbards.github.io/Half-Life-NDS-Port/download.html
DefaultDirName={localappdata}\Programs\Half-Life DS
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed={#Processors}
#if Arch != "x86"
ArchitecturesInstallIn64BitMode={#Processors}
; (Qt 6's oldest Windows.)
MinVersion=10.0.17763
#endif
OutputDir={#Out}
OutputBaseFilename=hlds-convert-windows-{#Arch}-setup
SetupIconFile=hlds-convert.ico
UninstallDisplayIcon={app}\hlds-convert-gui.exe
UninstallDisplayName=Half-Life DS Hub
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
; An open hub is closed first, and opened again by [Run] alone.
CloseApplications=yes
RestartApplications=no

[Tasks]
Name: desktopicon; Description: "Put a shortcut on the &desktop"; Flags: unchecked

[InstallDelete]
; What the version before had and this one may not: its libraries, by kind.
; (Only over one of ours: a folder given by hand may hold anything.)
Type: files; Name: "{app}\*.dll"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\platforms"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\styles"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\imageformats"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\iconengines"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\generic"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\networkinformation"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\tls"; Check: IsUpgrade

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Half-Life DS Hub"; Filename: "{app}\hlds-convert-gui.exe"
Name: "{autodesktop}\Half-Life DS Hub"; Filename: "{app}\hlds-convert-gui.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\hlds-convert-gui.exe"; Description: "Open Half-Life DS Hub"; Flags: nowait postinstall skipifsilent
Filename: "{app}\hlds-convert-gui.exe"; Flags: nowait; Check: IsHubUpdate

[Code]
{ Started by the hub, to update itself. }
function IsHubUpdate: Boolean;
begin
  Result := ExpandConstant('{param:hubupdate|no}') = 'yes';
end;

function IsUpgrade: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\unins000.exe'));
end;

{ What the program made itself is the player's to keep: asked about, and kept
  when nobody is there to answer. The backups of saved games are in
  Documents, and are never touched, nor is any card. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Made: String;
begin
  if (CurUninstallStep <> usPostUninstall) or UninstallSilent then
    Exit;
  { (Where Qt puts its cache and settings: gui/main.cpp's names.) }
  Made := ExpandConstant('{localappdata}\hlds\hlds-convert');
  if DirExists(Made) then
    if MsgBox('Delete the converted files too?' + #13#10#13#10 +
              'They can take gigabytes. They only make a later installation faster: your SD card and the backups of your saved games are not touched.',
              mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      DelTree(Made, True, True, True);
      RemoveDir(ExpandConstant('{localappdata}\hlds'));
    end;
  if RegKeyExists(HKEY_CURRENT_USER, 'Software\hlds\hlds-convert') then
    if MsgBox('Delete the program''s settings too?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      RegDeleteKeyIncludingSubkeys(HKEY_CURRENT_USER, 'Software\hlds\hlds-convert');
      RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, 'Software\hlds');
    end;
end;
