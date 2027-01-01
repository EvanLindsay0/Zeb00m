; Makes Zeb00m-Setup.exe. Needs Inno Setup 6.6 or later:
;   iscc /DAppVersion=0.2.0 /DAppFolder=..\dist\Zeb00m /DIcon=path\to\icon.ico installer\Zeb00m.iss

#ifndef AppVersion
  #error Pass /DAppVersion
#endif

[Setup]
; Windows recognises an older copy by this id, so never change it.
AppId={{6B0F5C1E-3D0A-4E53-9C55-2E6B00A0D7A1}
AppName=Zeb00m
AppVersion={#AppVersion}
AppVerName=Zeb00m {#AppVersion}
AppPublisher=Zeb00m
AppPublisherURL=https://github.com/EvanLindsay0/Zeb00m
VersionInfoVersion={#AppVersion}
; Installs for the current user only, so Windows doesn't ask for an administrator.
PrivilegesRequired=lowest
DefaultDirName={autopf}\Zeb00m
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; The app holds this while it is open. Setup then asks for it to be closed, so no unsaved work is lost.
AppMutex=Zeb00mIsOpen
CloseApplications=no
ChangesAssociations=yes
SetupIconFile={#Icon}
UninstallDisplayIcon={app}\Zeb00m.exe
UninstallDisplayName=Zeb00m
WizardStyle=modern dynamic
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=Zeb00m-Setup

[Tasks]
Name: desktopicon; Description: "Add a shortcut to the desktop"

[Files]
Source: "{#AppFolder}\*"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Zeb00m"; Filename: "{app}\Zeb00m.exe"
Name: "{autodesktop}\Zeb00m"; Filename: "{app}\Zeb00m.exe"; Tasks: desktopicon

[Registry]
; Double-clicking a project opens it.
Root: HKA; Subkey: "Software\Classes\.zeb"; ValueType: string; ValueData: "Zeb00m.Project"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\Zeb00m.Project"; ValueType: string; ValueData: "Zeb00m project"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Zeb00m.Project\DefaultIcon"; ValueType: string; ValueData: "{app}\Zeb00m.exe,0"
Root: HKA; Subkey: "Software\Classes\Zeb00m.Project\shell\open\command"; ValueType: string; ValueData: """{app}\Zeb00m.exe"" ""%1"""

[Run]
Filename: "{app}\Zeb00m.exe"; Description: "Open Zeb00m"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; The separation tool is large, and the app sets it up again if it's ever needed.
; Songs, projects and settings are left alone.
Type: filesandordirs; Name: "{localappdata}\Zeb00m\separation"
Type: dirifempty; Name: "{localappdata}\Zeb00m"
