cmake_minimum_required(VERSION 3.20)
project(GamePlayer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static runtime: the Viewer ships as one plain executable, no redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/permissive-> /utf-8)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

# quirc (ISC): QR code recognition for the Q key. Vendored v1.2, unchanged.
add_library(quirc STATIC
    third_party/quirc/quirc.c
    third_party/quirc/decode.c
    third_party/quirc/identify.c
    third_party/quirc/version_db.c
)
target_include_directories(quirc PUBLIC third_party/quirc)
target_compile_definitions(quirc PRIVATE _CRT_SECURE_NO_WARNINGS)

# Pure logic: no window, device or GPU. Everything here is unit-tested.
add_library(gameplayer_core STATIC
    src/core/picture_fit.cpp
    src/core/monitor_choice.cpp
    src/core/cursor_idle.cpp
    src/core/stay_awake.cpp
    src/core/capture_choice.cpp
    src/core/colour.cpp
    src/core/frame.cpp
    src/core/processor.cpp
    src/core/unique_frames.cpp
    src/core/sound_ring.cpp
    src/core/drift_correction.cpp
    src/core/resampler.cpp
    src/core/pcm.cpp
    src/core/sound_playout.cpp
    src/core/video_area_state.cpp
    src/core/video_area_text.cpp
    src/core/luma_summary.cpp
    src/core/audio_controls.cpp
    src/core/shown_texts.cpp
    src/core/frame_schedule.cpp
    src/core/target_schedule.cpp
    src/core/vsync_clock.cpp
    src/core/ladder_depth.cpp
    src/core/target_rate.cpp
    src/core/window_shape.cpp
    src/core/menu_model.cpp
    src/core/settings_file.cpp
    src/core/qr_scan.cpp
)
target_include_directories(gameplayer_core PUBLIC src)
target_link_libraries(gameplayer_core PRIVATE quirc)

# The Viewer. Executable name must stay "GamePlayer" (Lossless Scaling profile).
add_executable(GamePlayer WIN32
    src/app/main.cpp
    src/platform/fullscreen.cpp
    src/platform/keep_awake.cpp
    src/platform/single_instance.cpp
    src/platform/log.cpp
    src/platform/mf_source.cpp
    src/platform/presenter.cpp
    src/platform/amf_generator.cpp
    src/platform/gpu_priority.cpp
    src/platform/amf_upscaler.cpp
    src/platform/frame_generator.cpp
    src/platform/sound.cpp
    src/platform/feed_keeper.cpp
    src/platform/text_overlay.cpp
    src/platform/feedback.cpp
    src/platform/menu_bar.cpp
    src/platform/settings_store.cpp
    src/platform/target_rate_box.cpp
)
target_include_directories(GamePlayer SYSTEM PRIVATE third_party/amf)
target_link_libraries(GamePlayer PRIVATE gameplayer_core
    d3d11 dxgi d3dcompiler mfplat mf mfreadwrite mfuuid ole32 user32 gdi32 shell32 avrt d2d1 dwrite uuid)

enable_testing()
add_executable(gameplayer_tests
    tests/test_main.cpp
    tests/picture_fit_test.cpp
    tests/monitor_choice_test.cpp
    tests/cursor_idle_test.cpp
    tests/stay_awake_test.cpp
    tests/capture_choice_test.cpp
    tests/colour_test.cpp
    tests/latest_slot_test.cpp
    tests/frame_test.cpp
    tests/processor_test.cpp
    tests/unique_frames_test.cpp
    tests/sound_ring_test.cpp
    tests/drift_correction_test.cpp
    tests/resampler_test.cpp
    tests/pcm_test.cpp
    tests/sound_playout_test.cpp
    tests/video_area_state_test.cpp
    tests/video_area_text_test.cpp
    tests/luma_summary_test.cpp
    tests/audio_controls_test.cpp
    tests/shown_texts_test.cpp
    tests/frame_schedule_test.cpp
    tests/target_schedule_test.cpp
    tests/vsync_clock_test.cpp
    tests/ladder_depth_test.cpp
    tests/target_rate_test.cpp
    tests/window_shape_test.cpp
    tests/menu_model_test.cpp
    tests/settings_file_test.cpp
    tests/night_mode_test.cpp
    tests/qr_scan_test.cpp
)
target_include_directories(gameplayer_tests PRIVATE third_party/doctest)
target_link_libraries(gameplayer_tests PRIVATE gameplayer_core)
add_test(NAME unit COMMAND gameplayer_tests)
