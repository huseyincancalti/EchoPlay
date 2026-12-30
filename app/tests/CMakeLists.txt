# Qt Test unit tests for the app's C++ classes that need no libmpv and no window. One executable per class.
# echoplay_test(<name> <app sources...>): builds tst_<name>.cpp with those sources and registers it in ctest.
function(echoplay_test name)
    # Plain console executable: qt_add_executable would make a Windows GUI app and run a QML import scan.
    # Qt Test prints nothing to a redirected stdout here (Qt 6.10 MinGW): what failed stands in <build>/tests/<name>.txt.
    add_executable(tst_${name} tst_${name}.cpp ${ARGN})
    target_include_directories(tst_${name} PRIVATE ../src)
    target_link_libraries(tst_${name} PRIVATE Qt6::Test Qt6::Qml Qt6::Gui)
    add_test(NAME ${name} COMMAND tst_${name} -o ${name}.txt,txt)
endfunction()
echoplay_test(mixer ../src/Mixer.h ../src/Mixer.cpp)
echoplay_test(appstate ../src/AppState.h ../src/AppState.cpp ../src/Mixer.h ../src/Mixer.cpp)
echoplay_test(mixercontroller ../src/SoundLevels.cpp ../src/MixerController.h ../src/MixerController.cpp ../src/Mixer.h ../src/Mixer.cpp
              ../src/AppState.h ../src/AppState.cpp)
echoplay_test(picturequality ../src/PictureQuality.h ../src/PictureQuality.cpp ../src/AppState.h
              ../src/AppState.cpp ../src/Mixer.h ../src/Mixer.cpp)
echoplay_test(mp4tracknames ../src/Mp4TrackNames.h ../src/Mp4TrackNames.cpp)
echoplay_test(singleinstance ../src/SingleInstance.h ../src/SingleInstance.cpp)
target_link_libraries(tst_singleinstance PRIVATE Qt6::Network)
echoplay_test(i18n ../src/I18n.h ../src/I18n.cpp)
target_compile_definitions(tst_i18n PRIVATE ECHOPLAY_LANG_DIR="${CMAKE_SOURCE_DIR}/lang")
echoplay_test(theme ../src/Theme.h ../src/Theme.cpp ../src/AppState.h ../src/AppState.cpp ../src/Mixer.h ../src/Mixer.cpp)
target_compile_definitions(tst_theme PRIVATE ECHOPLAY_THEME_JSON="${CMAKE_SOURCE_DIR}/theme/theme.json")
echoplay_test(updatecheck ../src/UpdateCheck.h ../src/UpdateCheck.cpp ../src/AppState.h ../src/AppState.cpp ../src/Mixer.h ../src/Mixer.cpp)
target_link_libraries(tst_updatecheck PRIVATE Qt6::Network)
echoplay_test(updater ../src/Updater.h ../src/Updater.cpp)
target_link_libraries(tst_updater PRIVATE Qt6::Network)
echoplay_test(setuplock ../src/SetupLock.h ../src/SetupLock.cpp)
add_executable(setup_on_close setup_on_close.cpp ../src/SetupLock.h ../src/SetupLock.cpp)
target_include_directories(setup_on_close PRIVATE ../src)
target_link_libraries(setup_on_close PRIVATE Qt6::Core)
echoplay_test(resumestore ../src/ResumeStore.h ../src/ResumeStore.cpp)
echoplay_test(clipbin ../src/ClipBin.h ../src/ClipBin.cpp)
echoplay_test(cutmarks ../src/CutMarks.h ../src/CutMarks.cpp ../src/ResumeStore.h ../src/ResumeStore.cpp)
echoplay_test(mediafiles ../src/MediaFiles.h ../src/MediaFiles.cpp)
target_compile_definitions(tst_mediafiles PRIVATE ECHOPLAY_INSTALLER_ISS="${CMAKE_SOURCE_DIR}/../installer/windows/v2/EchoPlay.iss")
echoplay_test(errorreport ../src/ErrorReport.h ../src/ErrorReport.cpp)
echoplay_test(playersettings ../src/PlayerSettings.h ../src/PlayerSettings.cpp ../src/AppState.h ../src/AppState.cpp
              ../src/Mixer.h ../src/Mixer.cpp)

# Thumbnailer runs a hidden libmpv player (no window) on a clip ffmpeg makes first: a flat gray picture
# that gets brighter every second, a keyframe every 2 s, so a picture tells which second it shows.
find_program(FFMPEG ffmpeg REQUIRED)
set(THUMB_CLIP "${CMAKE_CURRENT_BINARY_DIR}/thumbnailer-clip.mp4")
add_test(NAME thumbnailer-clip COMMAND "${FFMPEG}" -y -v error -f lavfi
         -i "color=c=black:s=640x360:r=30:d=40,format=yuv420p,geq=lum='16+5*floor(T)':cb=128:cr=128"
         -c:v libx264 -preset ultrafast -qp 0 -g 60 "${THUMB_CLIP}")
set_tests_properties(thumbnailer-clip PROPERTIES FIXTURES_SETUP thumbnailer-clip)
# ClipInfo reads two 10 s clips ffmpeg makes first, a keyframe every 0.4 s: black for the first 0.4 s, then
# gray, so a picture taken at the start (not at 10 %) is black. One has two audio tracks, one has only video.
# (A keyframe seek may land one keyframe before the time asked for, so the keyframes are dense.)
set(CLIPINFO_TWO "${CMAKE_CURRENT_BINARY_DIR}/clipinfo-two.mp4")
set(CLIPINFO_VIDEO "${CMAKE_CURRENT_BINARY_DIR}/clipinfo-video.mp4")
set(CLIPINFO_AUDIO "${CMAKE_CURRENT_BINARY_DIR}/clipinfo-audio.m4a")
add_test(NAME clipinfo-clips COMMAND "${FFMPEG}" -y -v error -f lavfi
         -i "color=c=black:s=640x360:r=30:d=10,format=yuv420p,geq=lum='if(lt(T,0.4),16,150)':cb=128:cr=128"
         -f lavfi -i sine=frequency=440:duration=10 -f lavfi -i sine=frequency=880:duration=10
         -map 0:v -map 1:a -map 2:a -c:v libx264 -preset ultrafast -g 12 -c:a aac "${CLIPINFO_TWO}"
         -map 0:v -c:v libx264 -preset ultrafast -g 12 "${CLIPINFO_VIDEO}"
         -map 1:a -c:a aac "${CLIPINFO_AUDIO}")
set_tests_properties(clipinfo-clips PROPERTIES FIXTURES_SETUP clipinfo-clips)
# HdrTone needs FFmpeg's zscale (zimg). Homebrew's FFmpeg, which Homebrew's libmpv uses too, has none (macOS CI,
# 2026-11-17): there the HDR clip cannot be made and the HDR cases skip, with the reason in the log. Such a libmpv still
# gives a picture: the tone-mapping filter fails to build and mpv keeps the plain scale (measured on Windows with the
# filter's name broken: "No such filter", "Creating filter 'lavfi' failed", then the preview as before).
execute_process(COMMAND "${FFMPEG}" -hide_banner -filters OUTPUT_VARIABLE FFMPEG_FILTERS ERROR_QUIET)
string(FIND "${FFMPEG_FILTERS}" " zscale " ZSCALE_AT)
set(HDR_TESTS "")
if(ZSCALE_AT GREATER -1)
    # An HDR10 clip (PQ, BT.2020, 10-bit) of flat SDR red: without tone mapping the hidden players' picture came out dull
    # brown (118,69,45), with it red (214,0,3) (HdrTone.h).
    set(HDR_CLIP "${CMAKE_CURRENT_BINARY_DIR}/hdr-red.mp4")
    add_test(NAME hdr-clip COMMAND "${FFMPEG}" -y -v error -f lavfi -i color=c=red:s=640x360:r=30:d=4
             -vf "format=gbrpf32le,zscale=tin=709:pin=709:t=linear:p=709,zscale=tin=linear:pin=709:p=2020:t=smpte2084:npl=100:m=2020_ncl:r=limited,format=yuv420p10le"
             -c:v libx264 -preset ultrafast -g 30 -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc "${HDR_CLIP}")
    set_tests_properties(hdr-clip PROPERTIES FIXTURES_SETUP hdr-clip)
    set(HDR_TESTS hdr-clip)
endif()
echoplay_test(clipinfo ../src/ClipInfo.h ../src/ClipInfo.cpp)
target_link_libraries(tst_clipinfo PRIVATE Qt6::Quick libmpv)
target_compile_definitions(tst_clipinfo PRIVATE ECHOPLAY_CLIPINFO_TWO="${CLIPINFO_TWO}"
                           ECHOPLAY_CLIPINFO_VIDEO="${CLIPINFO_VIDEO}" ECHOPLAY_CLIPINFO_AUDIO="${CLIPINFO_AUDIO}")
set_tests_properties(clipinfo PROPERTIES FIXTURES_REQUIRED "clipinfo-clips;${HDR_TESTS}")

# CutSaver saves parts of a clip the test makes; ffprobe and ffmpeg read the result back.
find_program(FFPROBE ffprobe REQUIRED)
echoplay_test(cutsaver ../src/CutSaver.h ../src/CutSaver.cpp ../src/Mp4TrackNames.h ../src/Mp4TrackNames.cpp ../src/Mixer.h ../src/Mixer.cpp ../src/Language.h )
target_link_libraries(tst_cutsaver PRIVATE Qt6::Quick libmpv)
target_compile_definitions(tst_cutsaver PRIVATE ECHOPLAY_FFPROBE="${FFPROBE}" ECHOPLAY_FFMPEG="${FFMPEG}")

echoplay_test(thumbnailer ../src/Thumbnailer.h ../src/Thumbnailer.cpp)
target_link_libraries(tst_thumbnailer PRIVATE Qt6::Quick libmpv)
target_compile_definitions(tst_thumbnailer PRIVATE ECHOPLAY_THUMB_CLIP="${THUMB_CLIP}")
set_tests_properties(thumbnailer PROPERTIES FIXTURES_REQUIRED "thumbnailer-clip;${HDR_TESTS}")
if(HDR_TESTS)
    target_compile_definitions(tst_clipinfo PRIVATE ECHOPLAY_HDR_CLIP="${HDR_CLIP}")
    target_compile_definitions(tst_thumbnailer PRIVATE ECHOPLAY_HDR_CLIP="${HDR_CLIP}")
endif()

# SilenceCheck on four audio tracks: a tone, digital silence, a quiet tone (-58 dBFS), silence then a tone.
set(SILENCE_CLIP "${CMAKE_CURRENT_BINARY_DIR}/silencecheck-clip.mp4")
add_test(NAME silencecheck-clip COMMAND "${FFMPEG}" -y -v error -f lavfi -i sine=frequency=440:duration=20
         -f lavfi -i anullsrc=r=48000:cl=stereo -f lavfi -i "sine=frequency=880:duration=20,volume=-40dB"
         -f lavfi -i "sine=frequency=1000:duration=20,volume='if(lt(t,15),0,1)':eval=frame"
         -t 20 -map 0 -map 1 -map 2 -map 3 -c:a aac "${SILENCE_CLIP}")
set_tests_properties(silencecheck-clip PROPERTIES FIXTURES_SETUP silencecheck-clip)
echoplay_test(silencecheck ../src/SilenceCheck.h ../src/SilenceCheck.cpp)
target_link_libraries(tst_silencecheck PRIVATE libmpv)
target_compile_definitions(tst_silencecheck PRIVATE ECHOPLAY_SILENCE_CLIP="${SILENCE_CLIP}")
set_tests_properties(silencecheck PROPERTIES FIXTURES_REQUIRED silencecheck-clip)

echoplay_test(cutstrips ../src/FilmStrip.h ../src/FilmStrip.cpp ../src/SoundWave.h ../src/SoundWave.cpp ../src/Thumbnailer.h ../src/Thumbnailer.cpp)
target_link_libraries(tst_cutstrips PRIVATE Qt6::Quick libmpv)
target_compile_definitions(tst_cutstrips PRIVATE ECHOPLAY_THUMB_CLIP="${THUMB_CLIP}" ECHOPLAY_SILENCE_CLIP="${SILENCE_CLIP}")
set_tests_properties(cutstrips PROPERTIES FIXTURES_REQUIRED "thumbnailer-clip;silencecheck-clip")

# End-to-end: the real player window on a two-track clip, driven by synthetic keys and clicks. It opens a
# window, so it is labeled e2e: tools/e2e.sh runs it, tools/check.sh (headless) leaves it out.
qt_add_executable(tst_e2e tst_e2e.cpp)
set_target_properties(tst_e2e PROPERTIES WIN32_EXECUTABLE OFF)
target_link_libraries(tst_e2e PRIVATE echoplay_lib echoplay_libplugin Qt6::Test Qt6::Network)
if(WIN32) # EchoPlay.exe's resources, its manifest above all: the test window gets snap layouts the same way
    target_sources(tst_e2e PRIVATE "${CMAKE_BINARY_DIR}/echoplay.rc")
    target_link_libraries(tst_e2e PRIVATE dwmapi ole32 oleaut32) # realWindowInput: Windows' flyouts, UI Automation
endif()
add_test(NAME e2e COMMAND tst_e2e)
set_tests_properties(e2e PROPERTIES LABELS e2e)

# Thumbnailer latency bench: a console tool on a real video, run by tools/thumbs-bench.sh, not by ctest. Windows only
# (it reads the process's memory through psapi).
if(WIN32)
    add_executable(bench_thumbnailer bench_thumbnailer.cpp ../src/Thumbnailer.h ../src/Thumbnailer.cpp)
    target_include_directories(bench_thumbnailer PRIVATE ../src)
    target_link_libraries(bench_thumbnailer PRIVATE Qt6::Test Qt6::Qml Qt6::Quick libmpv psapi)
endif()
