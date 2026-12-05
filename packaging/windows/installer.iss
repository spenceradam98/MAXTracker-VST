; Inno Setup script: MAX Tracker for Windows (VST3 plugin + standalone app). Built by .github/workflows/build.yml:
;   ISCC.exe /DAppVersion=1.0.0 packaging\windows\installer.iss     (from the repository root, after the build)
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

[Setup]
AppId={{8C2E5B71-3F4A-4E9D-A6B2-71D09C3E5F14}
AppName=MAX Tracker
AppVersion={#AppVersion}
AppPublisher=MAX Audio
DefaultDirName={commonpf64}\MAX Audio\MAX Tracker
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=MAX-Tracker-{#AppVersion}-Windows-Setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
Compression=lzma2/max
SolidCompression=yes
UninstallDisplayName=MAX Tracker {#AppVersion}
WizardStyle=modern
MinVersion=10.0

[Files]
; the plugin bundle -> C:\Program Files\Common Files\VST3\MAX Tracker.vst3 (where Reaper and every DAW look)
Source: "..\..\build\MAXTracker_artefacts\Release\VST3\MAX Tracker.vst3\*"; DestDir: "{commoncf64}\VST3\MAX Tracker.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
; the tracker on its own
Source: "..\..\build\MAXTracker_artefacts\Release\Standalone\MAX Tracker.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "README.txt"; DestDir: "{app}"; Flags: isreadme

[Icons]
Name: "{commonprograms}\MAX Tracker"; Filename: "{app}\MAX Tracker.exe"

[Messages]
FinishedLabel=MAX Tracker is installed: the VST3 in Common Files\VST3, and the MAX Tracker app in the Start menu. In Reaper: Options > Preferences > Plug-ins > VST > Re-scan.
