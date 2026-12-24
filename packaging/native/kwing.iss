; SPDX-License-Identifier: BSD-2-Clause
#ifndef Stage
  #error Stage must be specified
#endif
#ifndef AppVersion
  #error AppVersion must be specified
#endif
[Setup]
AppId={{5011B1E2-A62A-4B47-B37D-45A6422A6100}
AppName=kwiNG
AppVersion={#AppVersion}
AppPublisher=SnapeTech
DefaultDirName={localappdata}\Programs\kwiNG
DefaultGroupName=kwiNG
PrivilegesRequired=lowest
UninstallDisplayIcon={app}\bin\kwing.exe
OutputBaseFilename=kwiNG-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#ifdef RequireSigning
SignTool=kwing
SignedUninstaller=yes
#endif
[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion
[Icons]
Name: "{group}\kwiNG"; Filename: "{app}\bin\kwing.exe"
[Run]
Filename: "{app}\bin\kwing.exe"; Description: "Launch kwiNG"; Flags: nowait postinstall skipifsilent
