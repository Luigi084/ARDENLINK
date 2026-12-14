; ARDENLINK - installeur Windows (Inno Setup 6). Luigi Laplace - GPLv3.
; ISCC /DAppVersion=0.5.0 /DStageDir=<dossier des fichiers> /DOutputDir=<sortie> ardenlink.iss
; Sert aussi aux mises a jour : l'appli le lance avec /SILENT /RELAUNCH.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\..\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\..\dist"
#endif

[Setup]
AppId={{9B2D4E71-3C5A-4F86-A1D2-7E64C0B5F318}
AppName=ARDENLINK
AppVersion={#AppVersion}
AppVerName=ARDENLINK {#AppVersion}
AppPublisher=Luigi Laplace
AppPublisherURL=https://github.com/Luigi084/ARDENLINK
AppSupportURL=https://github.com/Luigi084/ARDENLINK/issues
DefaultDirName={autopf}\ARDENLINK
DefaultGroupName=ARDENLINK
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=ARDENLINK-{#AppVersion}-setup
SetupIconFile=ardenlink.ico
UninstallDisplayIcon={app}\ardenlink.exe
UninstallDisplayName=ARDENLINK
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
CloseApplications=force
RestartApplications=no
LicenseFile={#StageDir}\LICENSE.txt
WizardStyle=modern
ShowLanguageDialog=no

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\ARDENLINK"; Filename: "{app}\ardenlink.exe"
Name: "{autodesktop}\ARDENLINK"; Filename: "{app}\ardenlink.exe"; Tasks: desktopicon

[Run]
; PC hébergé : le service de l'agent repart avec la nouvelle version (sans effet sinon)
Filename: "{sys}\sc.exe"; Parameters: "start ARDENLINK"; Flags: runhidden waituntilterminated
Filename: "{app}\ardenlink.exe"; Description: "{cm:LaunchProgram,ARDENLINK}"; Flags: nowait postinstall skipifsilent runasoriginaluser
; mise a jour silencieuse lancee par l'appli : on la relance a la fin
Filename: "{app}\ardenlink.exe"; Flags: nowait runasoriginaluser; Check: IsRelaunch

[UninstallRun]
; hébergement : le service de l'agent est retiré (le moteur reste installé, sans démarrage automatique)
Filename: "{sys}\sc.exe"; Parameters: "stop ARDENLINK"; Flags: runhidden; RunOnceId: "StopService"
Filename: "{sys}\sc.exe"; Parameters: "delete ARDENLINK"; Flags: runhidden; RunOnceId: "DeleteService"
Filename: "{sys}\sc.exe"; Parameters: "config ApolloService start= demand"; Flags: runhidden; RunOnceId: "EngineManual"
Filename: "{sys}\taskkill.exe"; Parameters: "/F /IM ardenlink.exe"; Flags: runhidden; RunOnceId: "StopApp"
Filename: "{sys}\taskkill.exe"; Parameters: "/F /IM ardenlink-stream.exe"; Flags: runhidden; RunOnceId: "StopStream"

[Registry]
; lancement automatique a l'ouverture de session (reglable dans l'appli) : retire a la desinstallation
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "ARDENLINK"; Flags: uninsdeletevalue dontcreatekey

[Code]
function IsRelaunch: Boolean;
var
  i: Integer;
begin
  Result := False;
  for i := 1 to ParamCount do
    if CompareText(ParamStr(i), '/RELAUNCH') = 0 then
      Result := True;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  rc: Integer;
begin
  { l'appli tourne dans la barre des taches : on la ferme avant de remplacer ses fichiers }
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM ardenlink.exe', '', SW_HIDE, ewWaitUntilTerminated, rc);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM ardenlink-stream.exe', '', SW_HIDE, ewWaitUntilTerminated, rc);
  { PC hébergé : le service de l'agent garde ardenlinkd.exe ouvert ; il est arrêté le temps de la copie }
  if Exec(ExpandConstant('{sys}\sc.exe'), 'stop ARDENLINK', '', SW_HIDE, ewWaitUntilTerminated, rc) and (rc = 0) then
    Sleep(3000);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM ardenlinkd.exe', '', SW_HIDE, ewWaitUntilTerminated, rc);
  Result := '';
end;
