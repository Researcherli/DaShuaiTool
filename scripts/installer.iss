; DaSTo 安装包脚本（Inno Setup 6）
; 由 scripts/release.ps1 调用，通过 /D 传入版本号与目录，不需要手改这里。

#ifndef MyAppVersion
  #define MyAppVersion "0.0.0"
#endif

#ifndef MyAppDir
  #define MyAppDir "..\out-release\Release"
#endif

#ifndef MyOutputDir
  #define MyOutputDir "..\dist"
#endif

#define MyAppName "DaSTo"
#define MyAppPublisher "Researcherli"
#define MyAppURL "https://github.com/Researcherli/DaShuaiTool"
#define MyAppExeName "DaSTo.exe"

[Setup]
AppId={{8F5C2A1E-3B7D-4F6A-9C2E-1D4B7A9F3E21}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}/releases
VersionInfoVersion={#MyAppVersion}
DefaultDirName={localappdata}\Programs\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; 用户级安装：不需要管理员权限，自动更新时也能直接覆盖文件
PrivilegesRequired=lowest
OutputDir={#MyOutputDir}
OutputBaseFilename=DaSTo-{#MyAppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
; 升级时自动关闭正在运行的程序
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#MyAppDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
