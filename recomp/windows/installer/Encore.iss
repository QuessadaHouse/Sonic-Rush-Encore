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
#define AppVersion "1.2.0"
#define DiscordURL "https://discord.gg/WtcTfzYFkU"
#define ProjectURL "https://github.com/QuessadaHouse/Sonic-Rush-Encore"
#define ReleasesURL "https://github.com/QuessadaHouse/Sonic-Rush-Encore/releases"
#define SupportURL "https://ko-fi.com/quessadahouse"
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
DisableDirPage=no
DisableWelcomePage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputPath}
OutputBaseFilename=SonicRushEncore-Setup-1.2.0
SetupIconFile={#SourceRoot}\assets\sonic-rush-encore.ico
UninstallDisplayIcon={app}\SonicRushEncore.ico
UninstallDisplayName=Sonic Rush Encore 1.2.0
VersionInfoVersion=1.2.0.0
VersionInfoCompany=Quessada House
VersionInfoDescription=Sonic Rush Encore Setup
VersionInfoProductName=Sonic Rush Encore
VersionInfoProductVersion=1.2.0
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
english.ProjectTitle=Welcome to Sonic Rush Encore
brazilianportuguese.ProjectTitle=Bem-vindo ao Sonic Rush Encore
english.ProjectSubtitle=Free, independent fan adaptation. No Discord account is required.
brazilianportuguese.ProjectSubtitle=Adaptação independente e gratuita de fãs. Não é preciso ter Discord.
english.ProjectDetails=First choose the installation folder, then your USA ROM. Japanese voices are optional. Close the game before updating.
brazilianportuguese.ProjectDetails=Escolha a pasta de instalação, depois sua ROM USA. As vozes em japonês são opcionais. Feche o jogo antes de atualizar.
english.DiscordButton=Join the Discord community
brazilianportuguese.DiscordButton=Entrar na comunidade do Discord
english.RomTitle=1 of 2 — Required USA ROM
brazilianportuguese.RomTitle=1 de 2 — ROM USA obrigatória
english.RomSubtitle=ROM not included. One original USA ROM enables all eight text options.
brazilianportuguese.RomSubtitle=ROM não inclusa. Uma ROM USA original permite as oito opções de texto.
english.RomPrompt=Choose Sonic Rush (USA), revision 0, 64 MiB (.nds). It enables all text options, including Brazilian Portuguese and English (Japanese Script). Leave blank only if a verified game.nds is already in the installation folder.
brazilianportuguese.RomPrompt=Escolha Sonic Rush (USA), revisão 0, 64 MiB (.nds). Essa ROM permite todas as opções de texto, inclusive PT-BR e inglês (script japonês). Deixe em branco somente se já houver game.nds verificado na pasta de instalação.
english.RomLabel=Original USA ROM (.nds):
brazilianportuguese.RomLabel=ROM USA original (.nds):
english.RomInvalid=This file is not the original supported USA revision 0 ROM (64 MiB). Select the correct .nds file; the Japan ROM belongs on the next page.
brazilianportuguese.RomInvalid=Este arquivo não é a ROM original USA revisão 0 compatível (64 MiB). Selecione o .nds correto; a ROM Japan vai na próxima etapa.
english.RomExisting=This folder already contains an incompatible or unreadable game.nds. Choose another installation folder. The existing ROM and save will not be overwritten.
brazilianportuguese.RomExisting=Esta pasta já possui um game.nds incompatível ou inacessível. Escolha outra pasta de instalação. A ROM e o save existentes não serão sobrescritos.
english.RomCopyFailed=Game preparation could not finish. Your existing ROM and saves were not overwritten. Close the game and try again, or open Encore to finish preparation.
brazilianportuguese.RomCopyFailed=Não foi possível preparar o jogo. Sua ROM e seus saves existentes não foram sobrescritos. Feche o jogo e tente novamente, ou abra o Encore para concluir a preparação.
english.JpTitle=2 of 2 — Japanese voices (optional)
brazilianportuguese.JpTitle=2 de 2 — Vozes japonesas (opcional)
english.JpSubtitle=Want Japanese voices? Add a separate original Japan ROM.
brazilianportuguese.JpSubtitle=Quer vozes em japonês? Adicione uma ROM Japan original separada.
english.JpPrompt=Select Sonic Rush (Japan) only to import Japanese voices. The USA ROM remains the base game. Text, including English (Japanese Script), is independent. Choose Skip to keep your current voice setting.
brazilianportuguese.JpPrompt=Selecione Sonic Rush (Japan) apenas para importar as vozes em japonês. A ROM USA continua como base. O texto, inclusive inglês (script japonês), é independente. Pule para manter sua configuração de voz atual.
english.JpSkip=Skip Japanese voices
brazilianportuguese.JpSkip=Pular vozes japonesas
english.JpLabel=Original Japan ROM (.nds), optional:
brazilianportuguese.JpLabel=ROM Japan original (.nds), opcional:
english.JpInvalid=This file is not the verified original Japan ROM. Choose the correct .nds file, or clear the field and Skip.
brazilianportuguese.JpInvalid=Este arquivo não é a ROM Japan original verificada. Escolha o .nds correto ou limpe o campo e pule.
english.JpRequiresUSA=Select the USA ROM on the previous page first, or use a folder that already contains a verified game.nds.
brazilianportuguese.JpRequiresUSA=Selecione primeiro a ROM USA na página anterior, ou use uma pasta com game.nds verificado.
english.JpImportFailed=Japanese voices could not be imported. Your game and saves remain intact. Use Import Japanese Voices in the Start menu to try later.
brazilianportuguese.JpImportFailed=Não foi possível importar as vozes em japonês. Seu jogo e seus saves continuam intactos. Use Importar vozes japonesas no menu Iniciar para tentar depois.
english.ModManager=Mod Manager
brazilianportuguese.ModManager=Gerenciador de mods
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
english.RomRequired=Choose your original USA ROM, or select a folder with a verified game.nds. The ROM is required for playing.
brazilianportuguese.RomRequired=Escolha sua ROM USA original ou uma pasta com game.nds verificado. A ROM é obrigatória para jogar.
english.FinishedPrepared=Ready to play!
brazilianportuguese.FinishedPrepared=Pronto para jogar!
english.FinishedPending=Encore is installed. Game preparation is incomplete; open Encore to finish.
brazilianportuguese.FinishedPending=Encore instalado. A preparação está pendente. Abra o Encore para concluir.
english.FinishedSupport=Support future updates (optional) — Ko-fi
brazilianportuguese.FinishedSupport=Apoiar atualizações futuras (opcional) — Ko-fi
english.OpenGitHub=Source code & downloads — GitHub
brazilianportuguese.OpenGitHub=Código-fonte e downloads — GitHub
english.OpenReleases=Direct releases and downloads
brazilianportuguese.OpenReleases=Versões e downloads diretos
english.OpenDiscord=Open the Discord community (optional)
brazilianportuguese.OpenDiscord=Abrir a comunidade no Discord (opcional)
english.CreditsShortcut=Credits and notices
brazilianportuguese.CreditsShortcut=Créditos e avisos
english.VoiceSelected=Japanese voices imported. Text still follows your language setting.
brazilianportuguese.VoiceSelected=Vozes japonesas importadas. O texto continua no idioma selecionado.

english.CdImport=Import CD Audio (optional, requires your FLAC folder and ffmpeg.exe)
brazilianportuguese.CdImport=Importar áudio do CD (opcional, requer sua pasta FLAC e ffmpeg.exe)

english.DetectPerf=Detect Best Settings (optional, silent benchmark)
brazilianportuguese.DetectPerf=Detectar melhores configurações (opcional, teste silencioso)

english.CdGuideTitle=3 of 3 - CD audio (optional)
brazilianportuguese.CdGuideTitle=3 de 3 - Áudio do CD (opcional)
english.CdGuideSubtitle=Keep the original DS soundtrack or import your own audio after installation.
brazilianportuguese.CdGuideSubtitle=Mantenha a trilha original do DS ou importe seu próprio áudio após instalar.
english.CdGuideInfo=FFmpeg is a free tool that converts your own FLAC audio into a format the game can play locally. No music or FFmpeg is included. Only supported tracks are replaced; other tracks stay original. On the final page, select Import CD Audio, choose the extracted folder containing your FLAC files, then select ffmpeg.exe inside FFmpeg's bin folder. You can also import later from the Start menu. This is entirely optional.
brazilianportuguese.CdGuideInfo=O FFmpeg é uma ferramenta gratuita que converte seu áudio FLAC para um formato que o jogo consegue reproduzir localmente. Nenhuma música nem o FFmpeg estão inclusos. Apenas as faixas compatíveis são substituídas; as demais permanecem originais. Na tela final, marque Importar áudio do CD, escolha a pasta extraída com seus arquivos FLAC e selecione ffmpeg.exe na pasta bin do FFmpeg. Também é possível importar depois pelo menu Iniciar. Tudo é opcional.
english.CdGuideDownload=Official FFmpeg download page
brazilianportuguese.CdGuideDownload=Página oficial para baixar o FFmpeg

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

Name: "{group}\{cm:ModManager}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--mods"; WorkingDir: "{app}"
Name: "{group}\{cm:UpdateSettings}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--update-settings"; WorkingDir: "{app}"
Name: "{group}\{cm:CreditsShortcut}"; Filename: "{sys}\notepad.exe"; Parameters: """{app}\NOTICE.md"""; WorkingDir: "{app}"
Name: "{group}\{cm:OpenGitHub}"; Filename: "{#ProjectURL}"
Name: "{group}\{cm:OpenDiscord}"; Filename: "{#DiscordURL}"
Name: "{group}\{cm:OpenReleases}"; Filename: "{#ReleasesURL}"
Name: "{group}\{cm:FinishedSupport}"; Filename: "{#SupportURL}"

Name: "{group}\{cm:CdImport}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--import-cd"; WorkingDir: "{app}"
Name: "{group}\{cm:DetectPerf}"; Filename: "{app}\SonicRushEncore.exe"; Parameters: "--detect-settings"; WorkingDir: "{app}"

[Run]
Filename: "{app}\SonicRushEncore.exe"; Parameters: "--detect-settings"; Description: "{cm:DetectPerf}"; Flags: postinstall skipifsilent unchecked; WorkingDir: "{app}"; Check: CanImportCd
Filename: "{app}\SonicRushEncore.exe"; Parameters: "--import-cd"; Description: "{cm:CdImport}"; Flags: postinstall skipifsilent unchecked; WorkingDir: "{app}"; Check: CanImportCd
Filename: "{app}\SonicRushEncore.exe"; Description: "{cm:Launch}"; Flags: postinstall nowait skipifsilent unchecked; WorkingDir: "{app}"
Filename: "{#ProjectURL}"; Description: "{cm:OpenGitHub}"; Flags: shellexec postinstall nowait skipifsilent unchecked
Filename: "{#DiscordURL}"; Description: "{cm:OpenDiscord}"; Flags: shellexec postinstall nowait skipifsilent unchecked
Filename: "{#SupportURL}"; Description: "{cm:FinishedSupport}"; Flags: shellexec postinstall nowait skipifsilent unchecked

[Code]
var
  ProjectPage: TWizardPage;
  RomPage: TInputFileWizardPage;
  JpPage: TInputFileWizardPage;
  CdGuide: TWizardPage;
  CdGuideText: TNewStaticText;
  CdGuideButton: TNewButton;
  Cover: TBitmapImage;
  Details: TNewStaticText;
  DiscordButton: TNewButton;
  BasePrepared: Boolean;

procedure OpenDiscord(Sender: TObject);
var Code: Integer;
begin
  if not ShellExec('open', '{#DiscordURL}', '', '', SW_SHOWNORMAL, ewNoWait, Code) then
    MsgBox('{#DiscordURL}', mbInformation, MB_OK);
end;

procedure OpenFFmpeg(Sender: TObject);
var Code: Integer;
begin
  if not ShellExec('open', 'https://ffmpeg.org/download.html#build-windows', '', '', SW_SHOWNORMAL, ewNoWait, Code) then
    MsgBox('https://ffmpeg.org/download.html#build-windows', mbInformation, MB_OK);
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
  if CurPageID = wpFinished then begin
    if BasePrepared then WizardForm.FinishedLabel.Caption := CustomMessage('FinishedPrepared')
    else WizardForm.FinishedLabel.Caption := CustomMessage('FinishedPending');
  end;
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
  CoverHeight := ProjectPage.SurfaceHeight - ScaleY(90);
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
  Details.Height := ScaleY(42);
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
  CdGuide := CreateCustomPage(JpPage.ID, CustomMessage('CdGuideTitle'), CustomMessage('CdGuideSubtitle'));
  CdGuideText := TNewStaticText.Create(CdGuide);
  CdGuideText.Parent := CdGuide.Surface;
  CdGuideText.Caption := CustomMessage('CdGuideInfo');
  CdGuideText.Left := 0;
  CdGuideText.Top := ScaleY(10);
  CdGuideText.Width := CdGuide.SurfaceWidth;
  CdGuideText.Height := ScaleY(130);
  CdGuideText.AutoSize := False;
  CdGuideText.WordWrap := True;
  CdGuideButton := TNewButton.Create(CdGuide);
  CdGuideButton.Parent := CdGuide.Surface;
  CdGuideButton.Caption := CustomMessage('CdGuideDownload');
  CdGuideButton.Left := 0;
  CdGuideButton.Top := CdGuideText.Top + CdGuideText.Height + ScaleY(12);
  CdGuideButton.Width := ScaleX(240);
  CdGuideButton.Height := ScaleY(25);
  CdGuideButton.OnClick := @OpenFFmpeg;
end;

function CanImportCd: Boolean;
begin
  Result := BasePrepared;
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
    Target := AddBackslash(WizardDirValue) + 'game.nds';
    if FileExists(Target) and not ValidRom(Target) then begin
      MsgBox(CustomMessage('RomExisting'), mbError, MB_OK);
      Result := False;
      Exit;
    end;
    if Trim(RomPage.Values[0]) = '' then begin
      if not ValidRom(Target) then begin
        MsgBox(CustomMessage('RomRequired'), mbError, MB_OK);
        Result := False;
      end;
      Exit;
    end;
    if not ValidRom(Trim(RomPage.Values[0])) then begin
      MsgBox(CustomMessage('RomInvalid'), mbError, MB_OK);
      Result := False;
      Exit;
    end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var Source, Target, Japan: String; Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  Source := Trim(RomPage.Values[0]);
  Target := ExpandConstant('{app}\game.nds');
  BasePrepared := False;
  { Existing valid ROM is preferred; the launcher validates again and performs
    its existing atomic no-clobber import and all local art/script generation. }
  if ValidRom(Target) then Source := Target;
  if (Source = '') or not ValidRom(Source) then begin
    if not WizardSilent then MsgBox(CustomMessage('RomCopyFailed'), mbInformation, MB_OK);
    Exit;
  end;
  if Exec(ExpandConstant('{app}\SonicRushEncore.exe'),
          '"' + Source + '" --setup-only --quiet', ExpandConstant('{app}'),
          SW_HIDE, ewWaitUntilTerminated, Code) then
    BasePrepared := (Code = 0) and ValidRom(Target);
  if not BasePrepared then begin
    if not WizardSilent then MsgBox(CustomMessage('RomCopyFailed'), mbInformation, MB_OK);
    Exit;
  end;
  Japan := Trim(JpPage.Values[0]);
  if Japan = '' then Exit; { preserve existing voice selection }
  if not ValidRom(Target) or not ValidJapanRom(Japan) then begin
    if not WizardSilent then MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
    Exit;
  end;
  if Exec(ExpandConstant('{app}\SonicRushEncore.exe'),
          '--import-jp-voices "' + Japan + '" --quiet --select-japanese', ExpandConstant('{app}'),
          SW_HIDE, ewWaitUntilTerminated, Code) then begin
    if (Code <> 0) or not FileExists(ExpandConstant('{app}\voice-jp.rjv')) then
      if not WizardSilent then MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
  end else
    if not WizardSilent then MsgBox(CustomMessage('JpImportFailed'), mbInformation, MB_OK);
end;