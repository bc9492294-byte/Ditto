#define MyAppName               "Orbia"
#define MyAppVersion            GetFileVersion("..\Release64\Ditto.exe")
#define MyAppVerName            MyAppName + " " + MyAppVersion
#define MyAppPublisher          "Orbia (baseado no Ditto)"
#define MyAppSupportURL         "ditto-cp.sourceforge.net"
#define MyAppCopyrighEndYear    GetDateTimeString('yyyy','','')
#define MyOutputBaseFilename    "OrbiaSetup_" + GetEnv('VERSION_FILENAME')
 
[Setup]
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppVerName}

AppPublisher={# MyAppPublisher}

AppPublisherURL={#MyAppSupportURL}
AppSupportURL={#MyAppSupportURL}
AppUpdatesURL={#MyAppSupportURL}

WizardStyle=modern

UninstallDisplayIcon={app}\Orbia.exe
UninstallDisplayName={#MyAppName}

VersionInfoDescription={#MyAppName} installer
VersionInfoVersion={#MyAppVersion}
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}

AppCopyright={#MyAppPublisher} {#MyAppCopyrighEndYear}

OutputBaseFilename={#MyOutputBaseFilename}
ArchitecturesInstallIn64BitMode=x64compatible
ArchitecturesAllowed=x64compatible
DefaultDirName={pf}\{#MyAppName}
DefaultGroupName={#MyAppName}
;UsePreviousTasks=no
;DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=yes
DisableDirPage=yes
DisableFinishedPage=yes
ShowLanguageDialog=no
RestartApplications=yes
DisableReadyPage=yes
DirExistsWarning=no
UninstallLogMode=overwrite
ChangesAssociations=yes
CloseApplications=yes
MinVersion=6.1
SetupLogging=yes

[Languages]
Name: English; MessagesFile: compiler:Default.isl

;Inno Setup Official translations
Name: Czech;               MessagesFile: compiler:Languages\Czech.isl
Name: Danish;              MessagesFile: compiler:Languages\Danish.isl
Name: Dutch;               MessagesFile: compiler:Languages\Dutch.isl
Name: Finnish;             MessagesFile: compiler:Languages\Finnish.isl
Name: French;              MessagesFile: compiler:Languages\French.isl
Name: Deutsch;             MessagesFile: compiler:Languages\German.isl
Name: Hebrew;              MessagesFile: compiler:Languages\Hebrew.isl
Name: Italiano;            MessagesFile: compiler:Languages\Italian.isl
Name: Japanese;            MessagesFile: compiler:Languages\Japanese.isl
Name: Polski;              MessagesFile: compiler:Languages\Polish.isl
Name: Portuguese;          MessagesFile: compiler:Languages\Portuguese.isl
Name: Russian;             MessagesFile: compiler:Languages\Russian.isl
Name: Slovak;              MessagesFile: compiler:Languages\Slovak.isl
Name: Slovenian;           MessagesFile: compiler:Languages\Slovenian.isl
Name: Spanish;             MessagesFile: compiler:Languages\Spanish.isl
Name: Turkish;             MessagesFile: compiler:Languages\Turkish.isl
Name: Ukrainian;           MessagesFile: compiler:Languages\Ukrainian.isl

;Inno Setup Unofficial translations
Name: ChineseSimplified;   MessagesFile: ChineseSimplified.isl
Name: ChineseTraditional;  MessagesFile: ChineseTraditional.isl
Name: Croatian;            MessagesFile: Croatian.isl
Name: Greek;               MessagesFile: Greek.isl
Name: Hungarian;           MessagesFile: Hungarian.isl
Name: Korean;              MessagesFile: Korean.isl
Name: Romanian;            MessagesFile: Romanian.isl
Name: Swedish;             MessagesFile: Swedish.isl

[CustomMessages]
English.RunDittoOnStartup=Run Orbia on Windows startup
English.AddFirewallException=Add Windows Firewall exception for Ditto on port 23443
English.LaunchDitto=Launch Orbia
English.ViewHelp=View Help
English.ViewChangeHistory=View Change History
English.UninstallDitto=Uninstall Orbia
English.VCRuntimeInstallFailed=VCRuntime prerequisite install failed.

Italiano.RunDittoOnStartup=Esegui Orbia all'avvio di Windows
Italiano.AddFirewallException=Aggiungi eccezione a Windows Firewall per Ditto e la porta 23443
Italiano.LaunchDitto=Esegui Orbia
Italiano.ViewHelp=Visualizza guida in linea
Italiano.ViewChangeHistory=Visualizza cronologia versioni programma
Italiano.UninstallDitto=Disinstalla Orbia
Italiano.VCRuntimeInstallFailed=Installazione prerequisito VCRuntime non riuscita.

[Files]
Source: ..\Release64\Ditto.exe; DestDir: {app}; DestName: Orbia.exe; Flags: ignoreversion; AfterInstall: AddProgramToFirewall(ExpandConstant('{app}\Orbia.exe'), 'Orbia_FromInstaller_64');
Source: ..\Release64\ICU_Loader.dll; DestDir: {app}; Flags: ignoreversion
Source: ..\Release64\Addins\DittoUtil.dll; DestDir: {app}\Addins; Flags: ignoreversion

; "C:\Windows\sysnative" will be converted to "C:\Windows\System32"
; System32 stores a 64-bit DLL on x64 system
Source: C:\Windows\sysnative\vcruntime140.dll;  DestDir: {app}; Flags: ignoreversion
Source: C:\Windows\sysnative\vcruntime140_1.dll;  DestDir: {app}; Flags: ignoreversion 
Source: C:\Windows\sysnative\msvcp140.dll;  DestDir: {app}; Flags: ignoreversion
Source: C:\Windows\sysnative\mfc140u.dll;  DestDir: {app}; Flags: ignoreversion


Source: ..\Debug\Language\*; DestDir: {app}\Language; BeforeInstall: BeforeLanguageInstall()
Source: ..\Debug\Themes\*; DestDir: {app}\Themes

[Icons]
Name: {group}\Orbia; Filename: {app}\Orbia.exe
Name: {group}\{cm:UninstallDitto}; Filename: {uninstallexe}

[Run]
Filename: {app}\Orbia.exe; Flags: nowait
Filename: https://github.com/sabrogden/Ditto/wiki; Description: {cm:ViewHelp}; Flags: nowait postinstall skipifsilent shellexec unchecked
Filename: https://github.com/sabrogden/Ditto/releases; Description: {cm:ViewChangeHistory}; Flags: nowait postinstall skipifsilent shellexec unchecked

[Registry]
Root: HKCU; Subkey: Software\Ditto; Flags: dontcreatekey
Root: HKCU; Subkey: SOFTWARE\Microsoft\Windows\CurrentVersion\Run; ValueType: string; ValueName: Ditto; flags: uninsdeletevalue; ValueData: {app}\Orbia.exe

Root: HKCU; Subkey: Software\Ditto; ValueType: dword; ValueName: SetFocus_iexplore.exe; ValueData: 00000001

Root: HKCU; Subkey: Software\Ditto; ValueType: string; ValueName: LanguageFile; ValueData: "{code:AdjustedLanguage|{language}}"

Root: HKCU; Subkey: Software\Ditto\PasteStrings; ValueType: string; ValueName: gvim.exe; ValueData: """{{PLUS}gP"
Root: HKCU; Subkey: Software\Ditto\CopyStrings; ValueType: string; ValueName: gvim.exe; ValueData: """{{PLUS}y"
Root: HKCU; Subkey: Software\Ditto\CutStrings; ValueType: string; ValueName: gvim.exe; ValueData: """{{PLUS}x"

Root: HKCU; Subkey: Software\Ditto\PasteStrings; ValueType: string; ValueName: cmd.exe; OnlyBelowVersion: 10; ValueData: % {{Delay100}ep
Root: HKCU; Subkey: Software\Ditto\CopyStrings; ValueType: string; ValueName: cmd.exe; OnlyBelowVersion: 10; ValueData: % {{Delay100}ey

Root: HKCU; Subkey: Software\Ditto\PasteStrings; ValueName: cmd.exe; MinVersion: 10; Flags: deletevalue
Root: HKCU; Subkey: Software\Ditto\CopyStrings; ValueName: cmd.exe; MinVersion: 10; Flags: deletevalue

;associate .dto with Ditto
Root: HKCR; Subkey: .dto; ValueType: string; ValueName: ; ValueData: Ditto; Flags: uninsdeletevalue
Root: HKCR; Subkey: Ditto; ValueType: string; ValueName: ; ValueData: Ditto; Flags: uninsdeletekey
Root: HKCR; Subkey: Ditto\DefaultIcon; ValueType: string; ValueName: ; ValueData: {app}\Orbia.exe,0
Root: HKCR; Subkey: Ditto\shell\open\command; ValueType: string; ValueName: ; ValueData: """{app}\Orbia.exe"" ""%1"""


[Code]
procedure BeforeLanguageInstall();
var
  sDir: String;
begin
end;

function AdjustedLanguage(Param: String): String;  
begin
  Case Param of
    'ChineseSimplified' : Result := 'Chinese Simplified';
    'ChineseTraditional' : Result := 'Chinese Traditional';
  else
    Result := Param;
  end;
end;

procedure CleanupOldFiles();
var
  sDir: String;
  begin
    sDir := ExpandConstant('{app}');

    DeleteFile(sDir+'\mfc100u.dll')
    DeleteFile(sDir+'\mfcm100u.dll')
    DeleteFile(sDir+'\msvcp100.dll')
    DeleteFile(sDir+'\msvcr100.dll')

    DeleteFile(sDir+'\iculx55.dll')
    DeleteFile(sDir+'\icule55.dll')
    DeleteFile(sDir+'\icuuc55.dll')
    DeleteFile(sDir+'\icutu55.dll')
    DeleteFile(sDir+'\icuio55.dll')
    DeleteFile(sDir+'\icuin55.dll')
    DeleteFile(sDir+'\icudt55.dll')


    //moved to use the windows included dll
    DeleteFile(sDir+'\icuuc58.dll')
    DeleteFile(sDir+'\icuin58.dll')
    DeleteFile(sDir+'\icutu58.dll')
    DeleteFile(sDir+'\icuio58.dll')
    DeleteFile(sDir+'\icudt58.dll')

    DelTree(sDir+'\Help', TRUE, TRUE, TRUE)
end;


procedure RegisterForCrashDump(theApp : String);
var
   theExe : String;
begin
  theExe := theApp + '.exe';
  if IsWin64() then
    begin
      if RegValueExists(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpFolder') = false then
        RegWriteStringValue(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpFolder', ExpandConstant('{userappdata}') + '\Ditto\Dumps');
      if RegValueExists(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpType') = false then
        RegWriteDWordValue(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpType', 2);
      if RegValueExists(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpCount') = false then
        RegWriteDWordValue(HKLM64, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpCount', 3);
    end
  else
    begin
      if RegValueExists(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpFolder') = false then
        RegWriteStringValue(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpFolder', ExpandConstant('{userappdata}') + '\Ditto\Dumps');
      if RegValueExists(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpType') = false then
        RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpType', 2);
      if RegValueExists(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpCount') = false then
        RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\' + theExe, 'DumpCount', 3);
    end;
end;

function IsVC2017CRuntimeInstalled(): Boolean;
var
  Installed: Boolean;
  IsInstalled: Cardinal;
begin
  Installed := false
  IsInstalled := 0;

  if RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', IsInstalled) then
  begin
    if (IsInstalled = 1) then
    begin
      Installed := true;
    end;
  end;  

  //double check the HKLM64 key
  if (IsInstalled <> 1) and IsWin64() then 
  begin
    if RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', IsInstalled) then
    begin
      if (IsInstalled = 1) then
      begin
        Installed := true;
      end;
    end;  
  end;

  Result := Installed;
end;

procedure CheckForPreReqs();
var
  nReturnCode: Integer;
begin
 

end;

procedure RemoveOldDitto();
var
  R, i: Integer;
  Un, RegExe: String;
begin
  RegExe := ExpandConstant('{sys}\reg.exe');
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM Ditto.exe', '', SW_HIDE, ewWaitUntilTerminated, R);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM Orbia.exe', '', SW_HIDE, ewWaitUntilTerminated, R);
  Sleep(500);
  Un := ExpandConstant('{pf}\Ditto\unins000.exe');
  if FileExists(Un) then
  begin
    Exec(RegExe, 'copy HKCU\Software\Ditto HKCU\Software\OrbiaBackup /s /f', '', SW_HIDE, ewWaitUntilTerminated, R);
    Exec(Un, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, R);
    i := 0;
    while FileExists(Un) and (i < 60) do
    begin
      Sleep(500);
      i := i + 1;
    end;
    Sleep(1000);
    Exec(RegExe, 'copy HKCU\Software\OrbiaBackup HKCU\Software\Ditto /s /f', '', SW_HIDE, ewWaitUntilTerminated, R);
    Exec(RegExe, 'delete HKCU\Software\OrbiaBackup /f', '', SW_HIDE, ewWaitUntilTerminated, R);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ProgressPage: TOutputProgressWizardPage;
  ErrorCode : Integer;
  AbortNeeded: Boolean;
begin
  AbortNeeded := false;
  case CurStep of
    ssInstall:      
    begin
      RemoveOldDitto();
      CheckForPreReqs();
    end;

	  ssPostInstall:
  	begin            
    end;
	
    ssDone:
    begin
      RegisterForCrashDump('Ditto')
      CleanupOldFiles()
    end;

  end;
end;


function RuleExistsInFirewall(RuleName : String) : Boolean;
var
  ErrorCode : Integer;
begin
  Exec('>', 'netsh advfirewall firewall show rule name="' + RuleName + '"', '', SW_HIDE, ewWaitUntilTerminated, ErrorCode);
  if ErrorCode = 0 then
    Result := True
  else
    Result := False;
end;

procedure AddProgramToFirewall(ProgramName : String; RuleName : String);
var
  ErrorCode : Integer;
  Success : Boolean;
  WindowsVersion : TWindowsVersion;
begin
  if False then
    begin
    GetWindowsVersionEx(WindowsVersion);
    if (WindowsVersion.Major < 6) then
      begin
        Success := Exec('>', 'netsh firewall add allowedprogram "' + ProgramName + '" "' + RuleName + '" ENABLE ALL', '', SW_HIDE, ewWaitUntilTerminated, ErrorCode);
      end
    else
      begin
        if (not RuleExistsInFirewall(RuleName)) then
          begin
            Success := Exec('>', 'netsh advfirewall firewall add rule name="' + RuleName + '" dir=in action=allow protocol=TCP localport=23443 program="' + ProgramName + '" enable=yes', '', SW_HIDE, ewWaitUntilTerminated, ErrorCode);
            Success := Exec('>', 'netsh advfirewall firewall add rule name="' + RuleName + '" dir=out action=allow protocol=TCP localport=23443 program="' + ProgramName + '" enable=yes', '', SW_HIDE, ewWaitUntilTerminated, ErrorCode);
          end
      end;
     
    if not Success then
       Log('Error - Unable to add ' + RuleName + ' to List of Windows firewall exceptions. ErrorCode: ' + IntToStr(ErrorCode))
    else
       Log(RuleName + ' successfully added to list of Windows firewall exceptions. ErrorCode: ' + IntToStr(ErrorCode))
  end
end;

