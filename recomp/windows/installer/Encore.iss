; Sonic Rush Encore - per-user Windows installation wizard.
; No ROM, commercial soundtrack or saved game is embedded.
; Compile with tools/build_setup.py using a reviewed launcher and its SHA-256.
#ifndef SourceRoot
  #error SourceRoot must be supplied
#endif
#ifndef LauncherPath
  #error LauncherPath must be supplied
#endif
#ifndef OutputPath
  #error OutputPath must be supplied
#endif
#define AppName "Sonic Rush Encore"
#define AppVersion "1.1.1"
#define DiscordURL "https://discord.gg/WtcTfzYFkU"
#define ProjectURL "https://github.com/QuessadaHouse/Sonic-Rush-Encore"
#define RomSHA "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
#define JapanSHA "90cb9fac515a53228c3e771262c73df0f94a818861eed06fbd29d06916c41e1c"

[Setup]
AppId={{BA43C803-70B8-46D8-AB02-5ED0F8E9F80A}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Quessada House
AppPublisherURL={#ProjectURL}
AppSupportURL={#DiscordURL}
AppUpdatesURL={#ProjectURL}
DefaultDirName={localappdata}\Programs\Quessada House\Sonic Rush Encore
DefaultGroupName=Sonic Rush Encore
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputPath}
OutputBaseFilename=SonicRushEncore-Setup-1.1.1
SetupIconFile={#SourceRoot}\assets\sonic-rush-encore.ico
UninstallDisplayIcon={app}\SonicRushEncore.ico
UninstallDisplayName=Sonic Rush Encore 1.1.1
VersionInfoVersion=1.1.1.0
VersionInfoCompany=Quessada House
VersionInfoDescription=Sonic Rush Encore Setup
VersionInfoProductName=Sonic Rush Encore
VersionInfoProductVersion=1.1.1
VersionInfoCopyright=Wesley Quessada / Quessada House; original game and Rescreened credits retained.
WizardStyle=modern
WizardSizePercent=120
WizardImageFile={#SourceRoot}\assets\encore-wizard-sidebar.png
WizardSmallImageFile={#SourceRoot}\assets\sonic-rush-encore-icon.png
Compression=lzma2
SolidCompression=no
CloseApplications=no
RestartApplications=no
UsePreviousAppDir=yes
Uninstallable=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
english.ProjectTitle=Meet Sonic Rush Encore
brazilianportuguese.ProjectTitle=Conheça Sonic Rush Encore
english.ProjectSubtitle=An independent free fan project by Quessada House, based on Rescreened.
brazilianportuguese.ProjectSubtitle=Projeto de fãs independente e gratuito da Quessada House, baseado no Rescreened.
english.ProjectDetails=Seven text languages, adaptive camera, controller Special Stages, optional CD music and Japanese voice import from your own cartridges.
brazilianportuguese.ProjectDetails=Sete idiomas de texto, câmera adaptativa, Special Stages no controle, trilha em CD e importação opcional das vozes japonesas a partir de suas ROMs.
english.DiscordButton=Join the Discord community
brazilianportuguese.DiscordButton=Entrar na comunidade do Discord
english.RomTitle=Your Sonic Rush cartridge
brazilianportuguese.RomTitle=Sua ROM original de Sonic Rush
english.RomSubtitle=The game is not included with Encore.
brazilianportuguese.RomSubtitle=O jogo original não está incluso no Encore.
english.RomPrompt=Supported: Sonic Rush (USA), revision 0, 64 MiB. Choose your own unmodified .nds dump below, or leave blank to choose on the first launch. The original file and any existing saves are preserved.
brazilianportuguese.RomPrompt=Compatível: Sonic Rush (USA), revisão 0, 64 MiB. Selecione seu próprio dump .nds original abaixo ou deixe em branco para selecionar na primeira execução. Seu arquivo original e saves existentes serão preservados.
english.RomLabel=Optional local ROM:
brazilianportuguese.RomLabel=ROM local opcional:
english.RomInvalid=This is not the required Sonic Rush (USA) revision 0 ROM. Please choose a verified original dump or leave the field blank.
brazilianportuguese.RomInvalid=Esta não é a ROM Sonic Rush (USA) revisão 0 necessária. Selecione seu dump original verificado ou deixe o campo em branco.
english.RomExisting=The destination already contains game.nds with a different hash. Choose another installation folder or leave ROM selection blank. No existing file will be overwritten.
brazilianportuguese.RomExisting=A pasta de destino já contém game.nds com outro hash. Escolha outra pasta ou deixe a seleção de ROM em branco. Nenhum arquivo existente será sobrescrito.
english.RomCopyFailed=ROM copy failed. Encore was installed; select your unchanged original cartridge on the first launch.
brazilianportuguese.RomCopyFailed=Não foi possível copiar a ROM. O Encore foi instalado; selecione seu dump original na primeira execução.
english.JpTitle=Optional Japanese voices
brazilianportuguese.JpTitle=Vozes japonesas opcionais
english.JpSubtitle=Choose your own Japanese cartridge only if you want Japanese audio.
brazilianportuguese.JpSubtitle=Selecione sua ROM japonesa apenas se quiser o áudio em japonês.
english.JpPrompt=The USA cartridge is still required to play. Add your verified Sonic Rush (Japan) ROM to import its original voices, separately from the text language. Leave blank and choose Skip Japanese voices to keep your current settings.
brazilianportuguese.JpPrompt=A ROM USA continua necessária para jogar. Selecione seu dump original Sonic Rush (Japan) para importar as vozes originais, independentemente do idioma do texto. Deixe em branco e escolha Pular vozes japonesas para manter a configuração atual.
english.JpSkip=Skip Japanese voices
brazilianportuguese.JpSkip=Pular vozes japonesas
english.JpLabel=Optional Japanese ROM:
brazilianportuguese.JpLabel=ROM japonesa opcional:
english.JpInvalid=This is not the verified original Sonic Rush (Japan) ROM.
brazilianportuguese.JpInvalid=Esta não é a ROM original Sonic Rush (Japan) verificada.
english.JpRequiresUSA=Select the USA ROM on the previous page first, or use a folder that already contains a verified game.nds.
brazilianportuguese.JpRequiresUSA=Selecione primeiro a ROM USA na página anterior, ou use uma pasta com game.nds verificado.
english.JpImportFailed=Japanese voice import could not be completed. Your game and saves remain intact. You can import the voices later from the Start menu.
brazilianportuguese.JpImportFailed=Não foi possível importar as vozes japonesas. Seu jogo e saves permanecem intactos. Você poderá importar as vozes pelo menu Iniciar depois.
english.UpdateSettings=Update Notifications
brazilianportuguese.UpdateSettings=Avisos de atualização
english.ImportJapanese=Import Japanese Voices
brazilianportuguese.ImportJapanese=Importar vozes japonesas
english.DesktopIcon=Create a desktop shortcut
brazilianportuguese.DesktopIcon=Criar atalho na área de trabalho
english.DesktopGroup=Additional shortcuts:
brazilianportuguese.DesktopGroup=Atalhos adicionais:
english.Launch=Launch Sonic Rush Encore
brazilianportuguese.Launch=Iniciar Sonic Rush Encore

[Tasks]
Name: "desktopicon"; Description: "{cm:DesktopIcon}"; GroupDescription: "{cm:DesktopGroup}"; Flags: unchecked

[Files]
Source: "{#LauncherPath}"; DestDir: "{app}"; DestName: "SonicRushEncore.exe"; Flags: ignoreversion
Source: "{#SourceRoot}\assets\sonic-rush-encore.ico"; DestDir: "{app}"; DestName: "SonicRushEncore.ico"; Flags: ignoreversion
Source: "{#SourceRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\NOTICE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\SECURITY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\assets\encore-cover.png"; Flags: dontcopy

[Icons]
Name: "{group}\Sonic Rush Encore"; Filename: "{app}\SonicRushEncore.exe"; WorkingDir: "{app}"; IconFilename: "{app}\SonicRushEncore.ico"
Name: "{userdesktop}\Sonic Rush Encore"; Filename: "{app}\SonicRushEncore.exe"; WorkingDir: "{app}"; IconFilename: "{app}\SonicRushEncore.ico"; Tasks: desktopicon

Name: "{group}\{cm:ImportJapanese}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--import-jp-voices"; WorkingDir: "{app}"

Name: "{group}\{cm:UpdateSettings}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--update-settings"; WorkingDir: "{app}"

[Run]
Filename: "{app}\SonicRushEncore.exe"; Description: "{cm:Launch}"; Flags: postinstall nowait skipifsilent unchecked; WorkingDir: "{app}"

[Code]
var
  ProjectPage: TWizardPage;
  RomPage: TInputFileWizardPage;
  JpPage: TInputFileWizardPage;
  Cover: TBitmapImage;
  Details: TNewStaticText;
  DiscordButton: TNewButton;

procedure OpenDiscord(Sender: TObject);
var Code: Integer;
begin
  if not ShellExec('open', '{#DiscordURL}', '', '', SW_SHOWNORMAL, ewNoWait, Code) then
    MsgBox('{#DiscordURL}', mbInformation, MB_OK);
end;

procedure JpChoiceChanged(Sender: TObject);
begin
  if WizardForm.CurPageID <> JpPage.ID then Exit;
  if Trim(JpPage.Values[0]) = '' then
    WizardForm.NextButton.Caption := CustomMessage('JpSkip')
  else
    WizardForm.NextButton.Caption := SetupMessage(msgButtonNext);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = JpPage.ID then JpChoiceChanged(nil);
end;

procedure InitializeWizard;
var CoverHeight: Integer;
begin
  ProjectPage := CreateCustomPage(wpWelcome, CustomMessage('ProjectTitle'), CustomMessage('ProjectSubtitle'));
  ExtractTemporaryFile('encore-cover.png');
  Cover := TBitmapImage.Create(ProjectPage);
  Cover.Parent := ProjectPage.Surface;
  Cover.PngImage.LoadFromFile(ExpandConstant('{tmp}\encore-cover.png'));
  Cover.Left := 0;
  Cover.Top := 0;
  CoverHeight := ProjectPage.SurfaceHeight - ScaleY(72);
  Cover.Width := (CoverHeight * 16) div 9;
  if Cover.Width > ProjectPage.SurfaceWidth then Cover.Width := ProjectPage.SurfaceWidth;
  Cover.Height := (Cover.Width * 9) div 16;
  Cover.Left := (ProjectPage.SurfaceWidth - Cover.Width) div 2;
  Cover.Stretch := True;
  Details := TNewStaticText.Create(ProjectPage);
  Details.Parent := ProjectPage.Surface;
  Details.Caption := CustomMessage('ProjectDetails');
  Details.Left := 0;
  Details.Top := Cover.Height + ScaleY(8);
  Details.Width := ProjectPage.SurfaceWidth;
  Details.Height := ScaleY(28);
  Details.AutoSize := False;
  Details.WordWrap := True;
  DiscordButton := TNewButton.Create(ProjectPage);
  DiscordButton.Parent := ProjectPage.Surface;
  DiscordButton.Caption := CustomMessage('DiscordButton');
  DiscordButton.Left := 0;
  DiscordButton.Top := Details.Top + Details.Height + ScaleY(5);
  DiscordButton.Width := ScaleX(190);
  DiscordButton.Height := ScaleY(25);
  DiscordButton.OnClick := @OpenDiscord;
  RomPage := CreateInputFilePage(wpSelectDir, CustomMessage('RomTitle'), CustomMessage('RomSubtitle'), CustomMessage('RomPrompt'));
  RomPage.Add(CustomMessage('RomLabel'), 'Nintendo DS ROM (*.nds)|*.nds', '.nds');
  JpPage := CreateInputFilePage(RomPage.ID, CustomMessage('JpTitle'), CustomMessage('JpSubtitle'), CustomMessage('JpPrompt'));
  JpPage.Add(CustomMessage('JpLabel'), 'Nintendo DS ROM (*.nds)|*.nds', '.nds');
  JpPage.Edits[0].OnChange := @JpChoiceChanged;
end;

function ValidRom(const FileName: String): Boolean;
begin
  Result := False;
  if FileExists(FileName) then begin
    try
      Result := Lowercase(GetSHA256OfFile(FileName)) = '{#RomSHA}';
    except
      Result := False;
    end;
  end;
end;

function ValidJapanRom(const FileName: String): Boolean;
begin
  Result := False;
  if FileExists(FileName) then begin
    try
      Result := Lowercase(GetSHA256OfFile(FileName)) = '{#JapanSHA}';
    except
      Result := False;
    end;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var Target: String;
begin
  Result := True;
  if CurPageID = JpPage.ID then begin
    if Trim(JpPage.Values[0]) = '' then Exit;
    if not ValidJapanRom(JpPage.Values[0]) then begin
      MsgBox(CustomMessage('JpInvalid'), mbError, MB_OK);
      Result := False;
      Exit;
    end;
    if not ValidRom(Trim(RomPage.Values[0])) and
       not ValidRom(AddBackslash(WizardDirValue) + 'game.nds') then begin
      MsgBox(CustomMessage('JpRequiresUSA'), mbError, MB_OK);
      Result := False;
      Exit;
    end;
  end;
  if CurPageID = RomPage.ID then begin
    if Trim(RomPage.Values[0]) = '' then Exit;
    if not ValidRom(RomPage.Values[0]) then begin
      MsgBox(CustomMessage('RomInvalid'), mbError, MB_OK);
      Result := False;
      Exit;
    end;
    Target := AddBackslash(WizardDirValue) + 'game.nds';
    if FileExists(Target) and not ValidRom(Target) then begin
      MsgBox(CustomMessage('RomExisting'), mbError, MB_OK);
      Result := False;
    end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var Source, Target, Japan: String; Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  Source := Trim(RomPage.Values[0]);
  Target := ExpandConstant('{app}\game.nds');
  if (Source <> '') and not FileExists(Target) then begin
    if not ValidRom(Source) or not FileCopy(Source, Target, True) or not ValidRom(Target) then
      MsgBox(CustomMessage('RomCopyFailed'), mbInformation, MB_OK);
  end;
  Japan := Trim(JpPage.Values[0]);
  if Japan = '' then Exit; { preserve existing voice selection }
  if not ValidRom(Target) or not ValidJapanRom(Japan) then begin
    MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
    Exit;
  end;
  if Exec(ExpandConstant('{app}\SonicRushEncore.exe'),
          '--import-jp-voices "' + Japan + '" --quiet', ExpandConstant('{app}'),
          SW_HIDE, ewWaitUntilTerminated, Code) then begin
    if (Code = 0) and FileExists(ExpandConstant('{app}\voice-jp.rjv')) then begin
      if not SaveStringToFile(ExpandConstant('{app}\voice.cfg'), 'ja' + #13#10, False) then
        MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
    end else
      MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
  end else
    MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
end;