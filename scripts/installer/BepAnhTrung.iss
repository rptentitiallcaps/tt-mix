; Inno Setup 6 script for Bep Anh Trung Suite (Bep Anh Trung 1 + Bep Anh Trung 2)
; Compile with: iscc scripts\installer\BepAnhTrung.iss

#define MyAppName "Bep Anh Trung Suite"
#define MyAppVersion "1.2.0"
#define MyAppPublisher "tai thung studio"

[Setup]
AppId={{7B4F3A9E-2A8D-4E56-9C1B-8F7E3D2C1B0A}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\Bep Anh Trung
DefaultGroupName=Bep Anh Trung
OutputDir=..\..\dist-installer
OutputBaseFilename=BepAnhTrung_Setup_Win64
Compression=lzma2/ultra64
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Tao shortcut tren Desktop cho ban Standalone"; GroupDescription: "Shortcuts:"

[Files]
; VST3 Plugins -> Common Files\VST3
Source: "..\..\build\TTMix_artefacts\Release\VST3\Bep Anh Trung.vst3\*"; DestDir: "{commoncf64}\VST3\Bep Anh Trung.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\build\BepAnhTrung2_artefacts\Release\VST3\Bep Anh Trung 2.vst3\*"; DestDir: "{commoncf64}\VST3\Bep Anh Trung 2.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

; Standalone Apps -> Program Files\Bep Anh Trung
Source: "..\..\build\TTMix_artefacts\Release\Standalone\Bep Anh Trung.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\build\BepAnhTrung2_artefacts\Release\Standalone\Bep Anh Trung 2.exe"; DestDir: "{app}"; Flags: ignoreversion

; MCP server cho Claude Desktop -> Program Files\Bep Anh Trung\BepAnhTrungMCP.exe
Source: "..\..\build\BepAnhTrungMCP_artefacts\Release\BepAnhTrungMCP.exe"; DestDir: "{app}"; Flags: ignoreversion

; DAW Companion Scripts & Docs
Source: "..\daw\*"; DestDir: "{app}\daw-scripts"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\docs\CAI-DAT.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\HUONG-DAN.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Bep Anh Trung (Mix)"; Filename: "{app}\Bep Anh Trung.exe"
Name: "{group}\Bep Anh Trung 2 (Sampler)"; Filename: "{app}\Bep Anh Trung 2.exe"
Name: "{group}\Thu muc Script DAW"; Filename: "{app}\daw-scripts"
Name: "{autodesktop}\Bep Anh Trung"; Filename: "{app}\Bep Anh Trung.exe"; Tasks: desktopicon
Name: "{autodesktop}\Bep Anh Trung 2"; Filename: "{app}\Bep Anh Trung 2.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Bep Anh Trung.exe"; Description: "Mo Bep Anh Trung (Standalone)"; Flags: nowait postinstall skipifsilent
