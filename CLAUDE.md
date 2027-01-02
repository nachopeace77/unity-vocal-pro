# unity-vocal-pro — contexto del proyecto (para Claude)

Léelo completo antes de cambiar código. Lo demás del proyecto está en el `README`.

## Quién
- Dueño: **Nacho Peace** (estudio de grabación). Compañía: **Peace Audio Labs** (Labs con s).
  Créditos en todos lados: **"Designed by Nacho Peace · Peace Audio Labs"**.
- Habla español. Le gustan las explicaciones claras y sencillas, que se le pregunte poco y se le muestre el resultado.
  Pide los cambios de uno en uno y al final se prueba todo junto.
- Prueba en **Windows** con **Fender Studio Pro** (también usa Studio One y FL Studio). Mac se compila aparte.

## Resumen
| | |
|---|---|
| **Repositorios** | `unity-vocal-pro` (público: código + instaladores) |
| **Versión actual** (ene-2027) | 1.0.2 |
| **Tecnología** | Plugin C++ con JUCE 9.0.7 + ARA SDK 2.3.0 (VST3 + ARA; AU en Mac). |
| **Compilar** | `cmake -S . -B build -DUVP_BUILD_TESTS=ON && cmake --build build --config Release`. Sin internet: `-DFETCHCONTENT_FULLY_DISCONNECTED=ON -DFETCHCONTENT_SOURCE_DIR_JUCE=<JUCE-9.0.7> -DFETCHCONTENT_SOURCE_DIR_ARA_SDK=<ARA_SDK-2.3.0>`. Mac se compila a mano. |
| **Publicar** | Releases del propio repo (`UnityVocalPro-Windows-Installer.exe`, `UnityVocalPro-macOS-Installer.pkg`). |
| **Pruebas** | Pasan todas las pruebas (`UvpTests`). |
| **Notas** | El README dice que falta la prueba en DAW real (Fender Studio Pro, Windows). Ramas `v1.0.1-prueba` y `v1.0.2-prueba` ya están en `main`. |

## Carpetas
```
.github/
.gitignore
CMakeLists.txt
README.md
Resources/
Source/
Tests/
Tools/
docs/
packaging/
```

## Reglas
- No subas contraseñas, tokens ni claves privadas: van en los secretos de GitHub Actions o de Cloudflare.
- **No cambies los nombres de los archivos de los instaladores** de las Releases: Peace Audio Hub (`catalog.json`) y los enlaces de descarga de la web los buscan por nombre exacto.
- Los programas buscan sus actualizaciones en `github.com/nachopeace77/...`: no cambies ese usuario ni los nombres de los repos sin avisar.
- Cuando el cambio sea solo de documentación, pon `[skip ci]` en el mensaje del commit para no recompilar ni publicar nada.
- Antes de decir que algo está listo, compílalo y corre sus pruebas.
