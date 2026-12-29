cmake_minimum_required(VERSION 3.22)

project(UNITY_VOCAL_PRO VERSION 1.0.2)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

include(FetchContent)

# JUCE 9 y ARA SDK 2.3.0 (la version que pide JUCE 9 en docs/ARA.md).
# Para compilar sin descargar: -DFETCHCONTENT_SOURCE_DIR_JUCE=/ruta/JUCE
#                              -DFETCHCONTENT_SOURCE_DIR_ARA_SDK=/ruta/ARA_SDK
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    TRUE)

FetchContent_Declare(ARA_SDK
    GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
    GIT_TAG        releases/2.3.0
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES_RECURSE TRUE)

FetchContent_MakeAvailable(ARA_SDK)
FetchContent_MakeAvailable(JUCE)

juce_set_ara_sdk_path("${ara_sdk_SOURCE_DIR}")

juce_add_plugin(UnityVocalPro
    COMPANY_NAME                "Peace Audio Labs"
    COMPANY_WEBSITE             "https://github.com/nachopeace77"
    BUNDLE_ID                   com.peaceaudiolabs.unityvocalpro
    PLUGIN_MANUFACTURER_CODE    PeaL
    PLUGIN_CODE                 Uvp1
    FORMATS                     VST3 AU Standalone
    PRODUCT_NAME                "Unity Vocal Pro"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Dynamics
    AU_MAIN_TYPE                kAudioUnitType_Effect
    IS_ARA_EFFECT               TRUE
    ARA_TRANSFORMATION_FLAGS    kARAPlaybackTransformationNoChanges)

juce_add_binary_data(UnityVocalProData
    SOURCES
        Resources/unity-onda.png
        Resources/fonts/Barlow-Regular.ttf
        Resources/fonts/Barlow-SemiBold.ttf
        Resources/fonts/Barlow-Bold.ttf
        Resources/fonts/BarlowCondensed-SemiBold.ttf
        Resources/fonts/JetBrainsMono.ttf
        Resources/fonts/Allura-Regular.ttf
        Resources/fonts/Inter-Medium.ttf
        Resources/fonts/Inter-SemiBold.ttf)

target_sources(UnityVocalPro
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/gui/LookAndFeel3D.cpp
        Source/gui/Components.cpp
        Source/dsp/VocalAnalysis.cpp
        Source/ara/UVPDocumentController.cpp)

# Solo Mac: lee de AppKit cuanto del plugin se ve en la ventana del DAW (para que nunca quede cortado)
if(APPLE)
    target_sources(UnityVocalPro PRIVATE Source/gui/MacHostView.mm)
endif()

target_include_directories(UnityVocalPro PRIVATE Source)

target_compile_definitions(UnityVocalPro
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(UnityVocalPro
    PRIVATE
        UnityVocalProData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------- Instalador de Windows
# build/installer/UnityVocalPro-<version>-Windows-Installer.exe (VST3 + desinstalador, Inno Setup)
# Mismo metodo que Unity Flow: Inno Setup 7 portable desde NuGet (el estilo oscuro necesita 6.6+).
option(UVP_BUILD_INSTALLER "Crear el instalador de Windows" ON)
set(UVP_INSTALLER_DIR "${CMAKE_CURRENT_BINARY_DIR}/installer")
if(UVP_BUILD_INSTALLER AND WIN32 AND TARGET UnityVocalPro_VST3)
    if(NOT UVP_ISCC)
        set(_inno_pkg "${CMAKE_CURRENT_BINARY_DIR}/innosetup.nupkg")
        set(_inno_dir "${CMAKE_CURRENT_BINARY_DIR}/innosetup")
        if(NOT EXISTS "${_inno_dir}")
            message(STATUS "Descargando el compilador de Inno Setup")
            file(DOWNLOAD "https://www.nuget.org/api/v2/package/Tools.InnoSetup/7.1.0" "${_inno_pkg}"
                 TLS_VERIFY ON STATUS _inno_status)
            list(GET _inno_status 0 _inno_code)
            if(_inno_code EQUAL 0)
                file(ARCHIVE_EXTRACT INPUT "${_inno_pkg}" DESTINATION "${_inno_dir}")
            endif()
        endif()
        file(GLOB_RECURSE _iscc_found "${_inno_dir}/ISCC.exe")
        if(_iscc_found)
            list(GET _iscc_found 0 _iscc_first)
            set(UVP_ISCC "${_iscc_first}" CACHE FILEPATH "Compilador de Inno Setup" FORCE)
        endif()
    endif()
    if(UVP_ISCC)
        message(STATUS "El instalador de Windows se crea con ${UVP_ISCC}")
        add_custom_target(UnityVocalProInstaller ALL
            COMMAND "${UVP_ISCC}" /Q
                    "/DAppVersion=${PROJECT_VERSION}"
                    "/DSrcDir=${CMAKE_CURRENT_BINARY_DIR}/UnityVocalPro_artefacts/$<CONFIG>/VST3"
                    "/O${UVP_INSTALLER_DIR}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/UnityVocalPro.iss"
            COMMENT "Creando el instalador de Windows"
            VERBATIM)
        add_dependencies(UnityVocalProInstaller UnityVocalPro_VST3)
    else()
        message(WARNING "No se encontro Inno Setup: no se creara el instalador de Windows")
    endif()
endif()

# Pruebas del motor de analisis (sin interfaz). Se activan con -DUVP_BUILD_TESTS=ON
option(UVP_BUILD_TESTS "Compilar pruebas del motor DSP" OFF)
if(UVP_BUILD_TESTS)
    juce_add_console_app(UvpTests PRODUCT_NAME "UvpTests")
    target_sources(UvpTests PRIVATE Tests/DspTests.cpp Source/dsp/VocalAnalysis.cpp)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tests/DeepTest.local.cpp")
        juce_add_console_app(UvpDeep PRODUCT_NAME "UvpDeep")
        target_sources(UvpDeep PRIVATE Tests/DeepTest.local.cpp Source/dsp/VocalAnalysis.cpp)
        target_include_directories(UvpDeep PRIVATE Source)
        target_link_libraries(UvpDeep PRIVATE juce::juce_dsp juce::juce_audio_basics PUBLIC juce::juce_recommended_config_flags)
    endif()
    target_include_directories(UvpTests PRIVATE Source)
    target_compile_definitions(UvpTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(UvpTests PRIVATE juce::juce_dsp juce::juce_audio_basics
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# Captura de la interfaz con una voz de prueba (-DUVP_SNAPSHOT_TOOL=ON, no se compila en CI)
option(UVP_SNAPSHOT_TOOL "Herramienta de capturas de la interfaz" OFF)
if(UVP_SNAPSHOT_TOOL)
    juce_add_console_app(UvpSnapshot PRODUCT_NAME "UvpSnapshot")
    target_sources(UvpSnapshot PRIVATE Tools/Snapshot.cpp "${juce_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_ARA.cpp")
    target_include_directories(UvpSnapshot PRIVATE Source "${juce_SOURCE_DIR}/modules" "${ara_sdk_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/UnityVocalPro_artefacts/JuceLibraryCode" "${CMAKE_BINARY_DIR}/juce_binarydata_UnityVocalProData/JuceLibraryCode")
    target_link_libraries(UvpSnapshot PRIVATE UnityVocalPro)
    target_compile_definitions(UvpSnapshot PRIVATE $<TARGET_PROPERTY:UnityVocalPro,COMPILE_DEFINITIONS>)
endif()
