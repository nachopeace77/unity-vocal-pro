# Unity Vocal Pro

**Línea Unity · Peace Audio Labs · Designed by Nacho Peace**

Nivelador de voces por **ganancia pura**: sin compresión y sin limitación. Deja toda la voz pareja
para que entre igual a cualquier compresor que pongas después.

> Estado: motor de audio + interfaz premium 3D listos. Falta la prueba en DAW real (Fender Studio Pro, Windows).
> Mac se compila a mano cuando Windows este probado al 100% (Actions -> Build -> Run workflow -> "mac").

<img src="docs/icono.png" width="140" align="right">

![Unity Vocal Pro](docs/interfaz.png)

## Qué hace

| Sección | Qué hace |
|---|---|
| **Nivel** | Dos pasos, solo ganancia: **ganancia de base** (lleva la voz al Objetivo, o la deja igual con **AUTO GAIN** + Salida) y **emparejado continuo** (ventanas cortas bajan los gritos y suben lo débil: Cantidad, Velocidad, Picos). Techo de picos que solo baja la ganancia. Medición RMS estilo bx_meter (sin +3 dB). |
| **Silencios y ruido** | Baja los silencios unos dB (por defecto −10) con fundidos largos y margen de protección, sin cortes duros. **Limpieza de sala** tipo NS con la huella del ruido aprendida en los silencios. |
| **Sibilancias** | Estilo splitS: detección por brillo **calibrada sola** con cada voz (Bright/Dark para ajustar), Tone/Noise, Crossfade. Faders **Resto** y **S** (hasta −60 dB) con botón **S** (solo) debajo de cada uno. |

## Modos

- **ARA** (Fender Studio Pro, Cubase, Logic, Reaper, Pro Tools…): ve la pista completa, la analiza en segundo plano y la reproduce procesada con **latencia cero**.
- **Transfer** (DAW sin ARA): activa *Transfer: escuchar pista*, dale Play a toda la voz, desactívalo y el plugin analiza. Luego reproduce desde la toma capturada con latencia cero.
- **Live** (tiempo real): *Mezcla* = mira 300 ms adelante (el DAW compensa la latencia). *Grabación* = unos 8 ms, para monitorear.

## Descargar las compilaciones

Cada vez que se sube código, GitHub compila solo:
**Actions → Build → última ejecución → Artifacts** (`UnityVocalPro-Windows`, `UnityVocalPro-macOS`).

- Windows: copia `Unity Vocal Pro.vst3` a `C:\Program Files\Common Files\VST3`.
- macOS: `Unity Vocal Pro.vst3` a `~/Library/Audio/Plug-Ins/VST3` y `Unity Vocal Pro.component` a `~/Library/Audio/Plug-Ins/Components`.
  Sin firma de Apple Developer, macOS puede pedir permiso la primera vez (Ajustes → Privacidad y seguridad).

## Compilar en tu computadora

Requisitos: CMake 3.22+, y Visual Studio 2022 (Windows) o Xcode (Mac). JUCE 9 y el ARA SDK 2.3.0 se descargan solos.

```
cmake -S . -B build
cmake --build build --config Release --target UnityVocalPro_VST3
```

Pruebas del motor: `cmake -S . -B build -DUVP_BUILD_TESTS=ON` y ejecutar `UvpTests`.

## Estructura

```
Source/
  Parameters.h            todos los parámetros (los mismos del diseño)
  PluginProcessor.*       modos ARA / Transfer / Live, latencia, estado
  PluginEditor.*          interfaz premium (1280x840, escalable)
  gui/                    estilo 3D, perillas, faders, medidores, editor de onda
  dsp/BxRms.h             medidor RMS estilo bx_meter (0.45 s, sin +3 dB)
  dsp/VocalAnalysis.*     análisis de la pista: frases, referencia, silencios, S, huella de ruido
  dsp/NoiseReducer.h      limpieza de sala (resta espectral)
  dsp/SourceRenderer.h    reproducción offline con latencia cero (ARA y Transfer)
  dsp/LiveProcessor.h     modo Live en tiempo real
  ara/                    integración ARA
Tests/DspTests.cpp        pruebas automáticas del motor
Tools/Snapshot.cpp        captura de la interfaz con una voz de prueba
Resources/                logo y fuentes (licencia OFL)
```

## Licencias

Construido con [JUCE](https://juce.com) (AGPLv3 o licencia comercial). Mientras el repositorio sea
público y abierto, la AGPLv3 lo cubre. **Para vender el plugin con código cerrado hace falta una
licencia comercial de JUCE.** ARA SDK © Celemony (Apache 2.0). Fuentes Barlow, Inter, JetBrains Mono y Allura bajo SIL Open Font License (ver `Resources/fonts`).
