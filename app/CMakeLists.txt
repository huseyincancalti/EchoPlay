cmake_minimum_required(VERSION 3.21)
project(EchoPlay VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 0.0.0-dev (a dev build) never runs the update check.
set(ECHOPLAY_VERSION "0.0.0-dev" CACHE STRING "Release version without the v; the release build sets it")

find_package(Qt6 6.9 REQUIRED COMPONENTS Quick Gui GuiPrivate Network Test ShaderTools)
qt_standard_project_setup(REQUIRES 6.7)
# Every program in the build folder's root, next to lang/ and theme.json (Qt already does this on Windows).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# libmpv as one target, `libmpv`. Windows: the dev package (include/mpv/*.h, libmpv.dll.a, libmpv-2.dll; tools/setup-dev.sh
# fetches it) plus upstream render_d3d11.h that it does not ship yet (third_party/mpv/README.md); render_d3d11.h
# includes "render.h" from its own folder. Linux and macOS: the system's libmpv through pkg-config.
add_library(libmpv INTERFACE)
if(WIN32)
    set(MPV_DIR "$ENV{MPV_DIR}") # not cached: an old build folder went on linking and shipping the libmpv before
    if(NOT EXISTS "${MPV_DIR}/include/mpv/render.h")
        message(FATAL_ERROR "libmpv not found in MPV_DIR='${MPV_DIR}'. Run tools/setup-dev.sh and source .out/devenv.sh.")
    endif()
    set(MPV_INCLUDE "${CMAKE_BINARY_DIR}/mpv-include")
    file(COPY "${MPV_DIR}/include/mpv" DESTINATION "${MPV_INCLUDE}")
    if(NOT EXISTS "${MPV_INCLUDE}/mpv/render_d3d11.h")
        file(COPY third_party/mpv/mpv/render_d3d11.h DESTINATION "${MPV_INCLUDE}/mpv")
    endif()
    target_include_directories(libmpv INTERFACE "${MPV_INCLUDE}")
    target_link_libraries(libmpv INTERFACE "${MPV_DIR}/libmpv.dll.a")
else()
    find_package(PkgConfig REQUIRED)
    # libmpv 2.3 = mpv 0.38: loadfile's index argument (ClipInfo, Thumbnailer, SilenceCheck, Main.qml)
    pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv>=2.3)
    target_link_libraries(libmpv INTERFACE PkgConfig::MPV)
endif()

# The player (QML module: Main.qml and every C++ type) as a static library, so the app and the end-to-end
# test (tests/tst_e2e.cpp) link the same player.
qt_add_library(echoplay_lib STATIC)
qt_add_qml_module(echoplay_lib
    URI EchoPlay
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/EchoPlay" # qmldir path must match the URI (qmllint, tooling)
    QML_FILES qml/Main.qml qml/Icons.js qml/Format.js qml/Icon.qml qml/Label.qml qml/FocusRing.qml qml/IconButton.qml
              qml/TextButton.qml qml/ToggleSwitch.qml qml/Segmented.qml qml/TrackSlider.qml qml/GlassBackdrop.qml
              qml/GlassPanel.qml qml/RoundedImage.qml qml/Popover.qml qml/PlayerUi.qml qml/TitleBar.qml qml/ControlBar.qml
              qml/SeekBar.qml qml/VolumeSlider.qml qml/VolumeFlash.qml qml/ArrowSweep.qml qml/MixerPopover.qml
              qml/StartScreen.qml qml/LoadingScreen.qml qml/EarlyTitleBar.qml qml/DashedFrame.qml qml/DropOverlay.qml qml/OpenDialogs.qml qml/Stepper.qml qml/HoverTip.qml qml/CleanChip.qml qml/ClipPreview.qml qml/GoalCard.qml
              qml/QuickSettings.qml qml/PicturePopover.qml qml/MediaInfoPanel.qml qml/ContextMenu.qml qml/SubtitlesPopover.qml qml/SettingRow.qml qml/Dropdown.qml qml/ColorPicker.qml
              qml/SettingsOverlay.qml qml/SettingsContent.qml qml/UpdateCard.qml qml/WhatsNewCard.qml qml/ErrorScreen.qml qml/UpdateNotice.qml
              qml/Toast.qml qml/ResumeCard.qml qml/EndScreen.qml qml/HintCard.qml qml/NoSoundCard.qml qml/PlaylistPanel.qml qml/CutScreen.qml qml/CutRender.qml qml/CheckMark.qml qml/ScrollMark.qml qml/TextSizeParts.qml qml/SizeStep.qml
    SOURCES src/MpvItem.h src/MpvItem.cpp src/SingleInstance.h src/SingleInstance.cpp
            src/I18n.h src/I18n.cpp src/Language.h src/Mp4TrackNames.h src/Mp4TrackNames.cpp src/Theme.h src/Theme.cpp src/TextSize.h src/TextSize.cpp src/AppState.h src/AppState.cpp
            src/UpdateCheck.h src/UpdateCheck.cpp src/Updater.h src/Updater.cpp src/SetupLock.h src/SetupLock.cpp
            src/ResumeStore.h src/ResumeStore.cpp
            src/Mixer.h src/Mixer.cpp src/SoundLevels.h src/SoundLevels.cpp src/MixerController.h src/MixerController.cpp
            src/PictureQuality.h src/PictureQuality.cpp src/Thumbnailer.h src/Thumbnailer.cpp
            src/SilenceCheck.h src/SilenceCheck.cpp src/PlayerSettings.h src/PlayerSettings.cpp
            src/Services.h src/Services.cpp src/WindowChrome.h src/WindowChrome.cpp src/MediaFiles.h src/MediaFiles.cpp
            src/ErrorReport.h src/ErrorReport.cpp src/ClipInfo.h src/ClipInfo.cpp src/CutSaver.h src/CutSaver.cpp
            src/CutMarks.h src/CutMarks.cpp src/ClipBin.h src/ClipBin.cpp src/SizeTrial.h src/SizeTrial.cpp src/FilmStrip.h src/FilmStrip.cpp src/SoundWave.h src/SoundWave.cpp
            src/TaskbarButtons.h src/TaskbarButtons.cpp
)
qt_add_shaders(echoplay_lib "shaders" PREFIX "/shaders" BASE "${CMAKE_CURRENT_SOURCE_DIR}/shaders" FILES shaders/glass.frag)
if(WIN32)
    target_link_libraries(echoplay_lib PRIVATE d3d11 dwmapi shell32 ole32 uuid)
endif()
qt_add_executable(echoplay src/main.cpp)
# EchoPlay.exe, as v1's: "Open with", Task Manager and the installer's registry entries use this name.
# WIN32_EXECUTABLE: a GUI-subsystem exe. Without it Windows opens a console window next to the player on every
# start. Redirected output (--smoke, the tools' logs) still works: the inherited handles stay.
set_target_properties(echoplay PROPERTIES OUTPUT_NAME EchoPlay WIN32_EXECUTABLE TRUE)
if(UNIX AND NOT APPLE) # Linux names programs in lower case; "EchoPlay" is also the QML module's folder in the build
    set_target_properties(echoplay PROPERTIES OUTPUT_NAME echoplay)
endif()
if(APPLE) # EchoPlay.app; a bare "EchoPlay" would clash with the QML module's folder (case-insensitive file system)
    set_target_properties(echoplay PROPERTIES MACOSX_BUNDLE TRUE
                          MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in")
endif()
if(WIN32)
    string(REGEX MATCH "^([0-9]+)[.]([0-9]+)[.]([0-9]+)" _ "${ECHOPLAY_VERSION}")
    set(ECHOPLAY_VERSION_RC "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
    set(ECHOPLAY_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../assets/logo.ico")
    set(ECHOPLAY_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/echoplay.manifest")
    configure_file(echoplay.rc.in echoplay.rc @ONLY)
    target_sources(echoplay PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/echoplay.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/echoplay.rc" PROPERTIES OBJECT_DEPENDS "${ECHOPLAY_MANIFEST}")
endif()

if(MINGW)
    target_link_options(echoplay PRIVATE $<$<CONFIG:Release>:-s>) # no symbol table: 15 -> 4 MB
endif()

# src/ for the generated QML type registration, which includes MpvItem.h by bare name.
target_include_directories(echoplay_lib PUBLIC src)
# Qt6::GuiPrivate: QRhi native handles (rhi/qrhi.h), to hand Qt's D3D11 device to libmpv.
target_link_libraries(echoplay_lib PUBLIC Qt6::Quick Qt6::GuiPrivate Qt6::Network libmpv)
target_compile_definitions(echoplay PRIVATE ECHOPLAY_VERSION="${ECHOPLAY_VERSION}")
target_link_libraries(echoplay PRIVATE echoplay_lib echoplay_libplugin) # main.cpp: Q_IMPORT_QML_PLUGIN(EchoPlayPlugin)

# libmpv, Qt and MinGW runtime DLLs + QML modules next to the exe, so the dev build starts from Explorer
# (double-click, or drop a video on it) without the dev PATH from .out/devenv.sh.
if(WIN32)
    add_custom_command(TARGET echoplay POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MPV_DIR}/libmpv-2.dll" "$<TARGET_FILE_DIR:echoplay>")
    if(EXISTS "${MPV_DIR}/echoplay_voice.dll") # tools/voice, beside libmpv in its zip. Without it "Remove noise" falls back to plain filters
        add_custom_command(TARGET echoplay POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MPV_DIR}/echoplay_voice.dll" "$<TARGET_FILE_DIR:echoplay>")
        install(FILES "${MPV_DIR}/echoplay_voice.dll" DESTINATION .)
    endif()
    add_custom_command(TARGET echoplay POST_BUILD
        COMMAND Qt6::windeployqt --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" --no-translations --verbose 0
                "$<TARGET_FILE:echoplay>")
endif()

# The shipped theme: embedded as :/theme/theme.json (the defaults), and copied next to the exe, where the
# same-named file overrides single tokens without a rebuild.
qt_add_resources(echoplay_lib theme PREFIX "/theme" BASE "${CMAKE_CURRENT_SOURCE_DIR}/theme" FILES theme/theme.json)
# Fonts: the bundled UI fonts and the icon font (tools/make-fonts.sh). Theme loads only the chosen one.
qt_add_resources(echoplay_lib fonts PREFIX "/fonts" BASE "${CMAKE_CURRENT_SOURCE_DIR}/fonts" FILES
                 fonts/Geist.ttf fonts/Manrope.ttf fonts/PlusJakartaSans.ttf fonts/Icons.ttf fonts/IconsFilled.ttf)
qt_add_resources(echoplay_lib images PREFIX "/images" BASE "${CMAKE_CURRENT_SOURCE_DIR}/images" FILES images/logo.png)
# lang/ and theme.json sit next to the exe; on macOS in EchoPlay.app/Contents/Resources (main.cpp), where a signed app
# keeps its data: Contents/MacOS is for code only.
if(APPLE)
    set(ECHOPLAY_DATA_DIR "$<TARGET_BUNDLE_CONTENT_DIR:echoplay>/Resources")
else()
    set(ECHOPLAY_DATA_DIR "$<TARGET_FILE_DIR:echoplay>")
endif()
add_custom_command(TARGET echoplay POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ECHOPLAY_DATA_DIR}" # macOS: Resources does not exist yet
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/theme/theme.json" "${ECHOPLAY_DATA_DIR}/theme.json")

# Language files are loaded from a folder next to the exe (new languages are dropped in there, no rebuild).
add_custom_command(TARGET echoplay POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/lang" "${ECHOPLAY_DATA_DIR}/lang")

# Packaging: `cmake --install <build> --prefix <stage>` lays out a self-contained app (exe, Qt and MinGW
# runtime, QML modules, libmpv, lang/, theme.json) for the installer (tools/package-v2.sh). Flat, like v1:
# EchoPlay.exe at the root, where the "Open with" registration points, and Qt's runtime next to it.
# Linux: bin/echoplay with lang/ and theme.json next to it, the AppDir that linuxdeploy completes (v2-packages.yml).
# macOS: the build's EchoPlay.app already holds everything of ours; macdeployqt adds Qt and libmpv (v2-packages.yml).
if(UNIX AND NOT APPLE)
    install(TARGETS echoplay RUNTIME DESTINATION bin)
    install(FILES theme/theme.json DESTINATION bin)
    install(DIRECTORY lang DESTINATION bin)
endif()
if(WIN32)
    install(TARGETS echoplay RUNTIME DESTINATION .)
    install(CODE "set(QT_DEPLOY_BIN_DIR .)") # read by the deploy script below; its default is bin/
    install(FILES "${MPV_DIR}/libmpv-2.dll" theme/theme.json DESTINATION .)
    install(DIRECTORY lang DESTINATION .)
    # --no-opengl-sw: Qt's 20 MB software OpenGL; EchoPlay renders through Direct3D 11 only.
    qt_generate_deploy_qml_app_script(TARGET echoplay OUTPUT_SCRIPT deploy_script NO_TRANSLATIONS
                                      NO_UNSUPPORTED_PLATFORM_ERROR DEPLOY_TOOL_OPTIONS --no-opengl-sw --skip-plugin-types qmltooling)
    install(SCRIPT "${deploy_script}")
    # Looks of Qt's own controls, ~15 MB. EchoPlay draws its own; QtQuick.Dialogs needs only Basic and Windows.
    install(CODE [[
        foreach(style Imagine Material Universal Fusion FluentWinUI3)
            file(GLOB dlls "${CMAKE_INSTALL_PREFIX}/Qt6QuickControls2${style}*.dll")
            file(REMOVE ${dlls})
            file(REMOVE_RECURSE "${CMAKE_INSTALL_PREFIX}/qml/QtQuick/Controls/${style}")
        endforeach()
    ]])
endif()

enable_testing()
add_test(NAME libmpv-smoke COMMAND echoplay --smoke)
add_subdirectory(tests)
