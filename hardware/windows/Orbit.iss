; Build with Inno Setup 7 via windows/build.py. Keep the AppId stable for upgrades.
[Setup]
AppId=ThreeFishStudios.OrbitStudio
AppName=Orbit Studio
AppVersion={#OrbitVersion}
AppPublisher=Bryan Assi
AppPublisherURL=https://github.com/tarz-one/orbit
AppSupportURL=https://github.com/tarz-one/orbit/issues
AppUpdatesURL=https://github.com/tarz-one/orbit/releases
SetupArchitecture=x64
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\Orbit Studio
DisableDirPage=yes
DisableProgramGroupPage=yes
UsePreviousAppDir=no
AppMutex=Local\OrbitStudio
CloseApplications=no
RestartApplications=no
UninstallDisplayIcon={app}\Orbit Studio.exe
SetupIconFile=Orbit.ico
WizardStyle=modern dynamic
WizardImageFile=Setup.png
WizardSmallImageFile=..\build\Orbit.png
OutputDir=..\build
OutputBaseFilename=Orbit-Studio-{#OrbitVersion}-Windows-x64-Setup
Compression=lzma2/normal
SolidCompression=yes
VersionInfoVersion={#OrbitVersion}.0
VersionInfoTextVersion={#OrbitVersion}.0
VersionInfoDescription=Orbit Studio Setup

[Files]
Source: "..\build\windows\Orbit Studio\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{userprograms}\Orbit Studio"; Filename: "{app}\Orbit Studio.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\Orbit Studio.exe"; Description: "Open Orbit Studio"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
