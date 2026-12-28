; Unity Vocal Pro - Peace Audio Labs
; Instalador de Windows (Inno Setup), mismo estilo que Unity Flow: asistente negro grafito.
; Lo genera CMake en Windows:
;   ISCC /DAppVersion=0.1.8 /DSrcDir=<...\UnityVocalPro_artefacts\Release\VST3> /O<salida> UnityVocalPro.iss
; Instala "Unity Vocal Pro.vst3" en C:\Program Files\Common Files\VST3 y registra un desinstalador.

#ifndef AppVersion
  #define AppVersion "0.1.8"
#endif
#ifndef SrcDir
  #define SrcDir "..\..\build\UnityVocalPro_artefacts\Release\VST3"
#endif
#define Art AddBackslash(SourcePath) + "..\artwork\"
#define Bundle "Unity Vocal Pro.vst3"

[Setup]
AppId={{C97D5A2A-AA55-5563-8449-FD5646FD2D15}
AppName=Unity Vocal Pro
AppVersion={#AppVersion}
AppVerName=Unity Vocal Pro {#AppVersion}
AppPublisher=Peace Audio Labs
AppCopyright=Copyright (c) Peace Audio Labs
VersionInfoVersion={#AppVersion}
VersionInfoCompany=Peace Audio Labs
VersionInfoDescription=Unity Vocal Pro installer
; El desinstalador vive aqui; el plugin va a la carpeta VST3 estandar.
DefaultDirName={commonpf64}\Peace Audio Labs\Unity Vocal Pro
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
MinVersion=10.0
; Asistente oscuro con los colores de la linea Unity (negro grafito, azul y menta)
WizardStyle=modern dark
WizardBackColor=#0b0e13
Compression=lzma2
SolidCompression=yes
OutputBaseFilename=UnityVocalPro-{#AppVersion}-Windows-Installer
UninstallDisplayName=Unity Vocal Pro {#AppVersion} (VST3 + ARA)
ShowLanguageDialog=no
LanguageDetectionMethod=uilanguage
; Pide cerrar el DAW si esta usando el plugin
CloseApplications=yes
RestartApplications=no
; Arte del instalador (packaging/artwork), si existe
#if FileExists(Art + "win_wizard_164.bmp")
; un tamano por escala de pantalla (100/125/150/175/200 %); la imagen llena todo el panel
WizardImageFile={#Art}win_wizard_164.bmp,{#Art}win_wizard_205.bmp,{#Art}win_wizard_246.bmp,{#Art}win_wizard_287.bmp,{#Art}win_wizard_328.bmp
WizardImageStretch=yes
WizardImageBackColor=#0b0e13
#endif
#if FileExists(Art + "win_small_55.bmp")
WizardSmallImageFile={#Art}win_small_55.bmp,{#Art}win_small_69.bmp,{#Art}win_small_83.bmp,{#Art}win_small_96.bmp,{#Art}win_small_110.bmp
#endif
#if FileExists(Art + "UnityVocalPro.ico")
SetupIconFile={#Art}UnityVocalPro.ico
UninstallDisplayIcon={app}\unins000.exe
#endif

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
spanish.WelcomeLabel2=Este asistente instalará Unity Vocal Pro {#AppVersion} (VST3 + ARA) de Peace Audio Labs.%n%nNivelador de voces por ganancia pura: sin compresión y sin limitación. Silencios suaves, limpieza de sala y control de S.%n%nEl plugin se copiará en:%nC:\Program Files\Common Files\VST3%n%nSi ya tenías una versión anterior, se reemplazará automáticamente.%n%nCierra tu DAW antes de continuar.
english.WelcomeLabel2=This wizard will install Unity Vocal Pro {#AppVersion} (VST3 + ARA) by Peace Audio Labs.%n%nPure-gain vocal leveler: no compression, no limiting. Soft silences, room-noise cleanup and sibilance control.%n%nThe plug-in will be copied to:%nC:\Program Files\Common Files\VST3%n%nAny previous version will be replaced automatically.%n%nPlease close your DAW before continuing.
spanish.FinishedLabel=Unity Vocal Pro está instalado.%n%nAbre tu DAW, vuelve a escanear los plugins si hace falta y búscalo en Peace Audio Labs > Unity Vocal Pro.%n%nEn Fender Studio Pro ábrelo como extensión ARA en la pista de voz.
english.FinishedLabel=Unity Vocal Pro is installed.%n%nOpen your DAW, rescan plug-ins if needed and look for Peace Audio Labs > Unity Vocal Pro.%n%nIn Fender Studio Pro open it as an ARA extension on the vocal track.

[InstallDelete]
; Borra la copia anterior para que no queden archivos viejos dentro del paquete
Type: filesandordirs; Name: "{commoncf64}\VST3\{#Bundle}"

[Files]
Source: "{#SrcDir}\{#Bundle}\*"; DestDir: "{commoncf64}\VST3\{#Bundle}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\{#Bundle}"
