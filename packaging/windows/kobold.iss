; Kobold for Windows: the installer, built with Inno Setup 6 (https://jrsoftware.org/isinfo.php).
;
; Build it with scripts\make-installer.ps1, which stages the files and passes the version and the
; folder of the staged files:
;   iscc /DAppVersion=0.1.0 /DStageDir=D:\kobold\build-installer\stage packaging\windows\kobold.iss
;
; The installation is per user by default (no administrator rights), in %LOCALAPPDATA%\Programs\Kobold,
; and it can be per machine from the dialog at the start. It downloads and installs what Kobold needs
; to convert books (kepubify, 7-Zip, KCC) with install-prerequisites.ps1. The uninstaller removes the
; program, its shortcuts and the tools it downloaded; the settings and the Komga key are kept unless
; the user asks to remove the backups too.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\build-installer\stage"
#endif

#define AppName "Kobold"
#define AppExe "kobold-ardoise.exe"

[Setup]
; Never change this identifier: it is how an update finds the version it replaces.
AppId={{B7C2E4F1-6A3D-4F08-9E15-2C7A1D5B8E30}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Kodara
AppPublisherURL=https://github.com/jstmichel/kobold
AppSupportURL=https://github.com/jstmichel/kobold/issues
AppUpdatesURL=https://github.com/jstmichel/kobold/releases
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\..\build-installer
OutputBaseFilename=Kobold-Setup-{#AppVersion}
SetupIconFile=..\..\data\icons\kobold.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; A running Kobold is closed before its files are replaced (and offered again at the end).
CloseApplications=yes
RestartApplications=no
LicenseFile=..\..\LICENSE

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
french.ToolsGroup=Outils de conversion
french.ToolsEpub=Télécharger kepubify (conversion des livres EPUB pour la Kobo)
french.ToolsComics=Installer 7-Zip et KCC (conversion des BD et des manga)
french.InstallingTools=Téléchargement et installation des outils de conversion…
french.RunKobold=Lancer Kobold
french.KeepBackupsTitle=Supprimer aussi les sauvegardes ?
french.KeepBackupsText=Kobold garde un dossier de sauvegardes des bases de vos Kobo (%1). Elles permettent de revenir en arrière après une modification.%n%nLes supprimer aussi ? Choisissez Non pour les garder.
english.ToolsGroup=Conversion tools
english.ToolsEpub=Download kepubify (converts EPUB books for the Kobo)
english.ToolsComics=Install 7-Zip and KCC (converts comics and manga)
english.InstallingTools=Downloading and installing the conversion tools…
english.RunKobold=Start Kobold
english.KeepBackupsTitle=Remove the backups too?
english.KeepBackupsText=Kobold keeps a folder of backups of your Kobo databases (%1). They allow going back after a change.%n%nRemove them too? Choose No to keep them.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "tools"; Description: "{cm:ToolsEpub}"; GroupDescription: "{cm:ToolsGroup}"
Name: "toolscomics"; Description: "{cm:ToolsComics}"; GroupDescription: "{cm:ToolsGroup}"

[Files]
; The application, its libraries and Qt, prepared by install-kobold.ps1 -StageOnly.
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; What downloads the tools; run again to repair a missing one.
Source: "..\..\scripts\install-prerequisites.ps1"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Comment: "Komga to Kobo"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

#ifndef NoLegacyCleanup
[Registry]
; The entry that install-kobold.ps1 made, replaced by this installer's own.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kobold"; ValueType: none; Flags: deletekey
#endif

[InstallDelete]
; The files of the former script-based installation, which this one replaces.
Type: files; Name: "{app}\uninstall-kobold.ps1"

[Run]
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\install-prerequisites.ps1"" -InstallDir ""{app}"""; StatusMsg: "{cm:InstallingTools}"; Flags: runhidden waituntilterminated; Tasks: tools and toolscomics
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\install-prerequisites.ps1"" -InstallDir ""{app}"" -NoComics"; StatusMsg: "{cm:InstallingTools}"; Flags: runhidden waituntilterminated; Tasks: tools and not toolscomics
Filename: "{app}\{#AppExe}"; Description: "{cm:RunKobold}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; The tools downloaded next to the program are not in the installation's list of files.
Type: filesandordirs; Name: "{app}"

[Code]
const
  BackupsFolder = '{userappdata}\kobold\backups';

// The settings and the Komga key stay when Kobold is removed; the backups of the Kobo databases are
// removed only when the user says so.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Folder: String;
begin
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent then
  begin
    Folder := ExpandConstant(BackupsFolder);
    if DirExists(Folder) then
      if MsgBox(FmtMessage(CustomMessage('KeepBackupsText'), [Folder]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(Folder, True, True, True);
  end;
end;
