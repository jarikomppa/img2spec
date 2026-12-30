cmake_minimum_required(VERSION 3.7)
project(Img2Spec VERSION 5.9.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)
include_directories(${SDL2_INCLUDE_DIRS})
# Note: "src/platform" is intentionally NOT an include directory. It contains
# process.h, which would shadow the C runtime <process.h> pulled in by
# <thread> on MSVC and break _beginthreadex. Platform headers are included
# as "platform/...".
include_directories("src" "src/imgui" "src/parson" "src/stb")

set(SOURCES
        src/main.cpp
        src/platform/platform.cpp
        src/platform/platform.h
        src/platform/process.cpp
        src/platform/process.h
        src/core/cli.cpp
        src/core/cli.h
        src/core/convert.cpp
        src/core/convert.h
        src/video/video_decode.cpp
        src/video/video_decode.h
        src/video/frame_loader.cpp
        src/video/frame_loader.h

        src/imgui/imconfig.h
        src/imgui/imgui.cpp
        src/imgui/imgui.h
        src/imgui/imgui_draw.cpp
        src/imgui/imgui_tables.cpp
        src/imgui/imgui_widgets.cpp
        src/imgui/imgui_impl_sdl2.cpp
        src/imgui/imgui_impl_sdl2.h
        src/imgui/imgui_impl_opengl2.cpp
        src/imgui/imgui_impl_opengl2.h
        src/imgui/imgui_internal.h
        src/imgui/imstb_rectpack.h
        src/imgui/imstb_textedit.h
        src/imgui/imstb_truetype.h
        src/imgui/imgui_user.cpp
        src/imgui/imgui_user.h

        src/parson/parson.c
        src/parson/parson.h

        src/device.h
        src/modifier.h
        src/imgui_utils.h
        src/videopipeline.h
        src/keyframemanager.h
        src/exportmanager.h

        src/zxspectrumdevice.h
        src/zx3x64device.h
        src/zxhalftiledevice.h
        src/c64hiresdevice.h
        src/c64multicolordevice.h

        src/scaleposmodifier.h
        src/rgbmodifier.h
        src/yiqmodifier.h
        src/hsvmodifier.h
        src/noisemodifier.h
        src/blurmodifier.h
        src/edgemodifier.h
        src/quantizemodifier.h
        src/minmaxmodifier.h
        src/ordereddithermodifier.h
        src/errordiffusiondithermodifier.h
        src/monodithermodifier.h
        src/dither_bridge.h
        src/dither_gallery.h
        src/contrastmodifier.h
        src/superblackmodifier.h
        src/curvemodifier.h

        src/platform/common.h

        )

# Vendored libdither (C99/C11, MIT + kdtree/uthash attributions, see src/libdither/VENDOR.txt)
set(LIBDITHER_SOURCES
        src/libdither/libdither.c
        src/libdither/ditherimage.c
        src/libdither/random.c
        src/libdither/gamma.c
        src/libdither/queue.c
        src/libdither/dither_dbs.c
        src/libdither/dither_dotdiff.c
        src/libdither/dither_errordiff.c
        src/libdither/dither_kallebach.c
        src/libdither/dither_ordered.c
        src/libdither/dither_riemersma.c
        src/libdither/dither_threshold.c
        src/libdither/dither_varerrdiff.c
        src/libdither/dither_pattern.c
        src/libdither/dither_dotlippens.c
        src/libdither/dither_grid.c
        src/libdither/color_bytepalette.c
        src/libdither/color_floatcolor.c
        src/libdither/color_models.c
        src/libdither/color_quant_mediancut.c
        src/libdither/color_cachedpalette.c
        src/libdither/color_colorimage.c
        src/libdither/color_floatpalette.c
        src/libdither/color_bytecolor.c
        src/libdither/color_quant_wu.c
        src/libdither/color_quant_kdtree.c
        src/libdither/kdtree/kdtree.c
        src/libdither/tetrapal/tetrapal.c
        )
# MSVC compiles .c as legacy C by default and GCC 14+ defaults to C23;
# libdither needs C11/C17 (for-init decls, and tetrapal's bool typedef).
# (C_STANDARD is set on the target after add_executable, see below.)
set(SOURCES ${SOURCES} ${LIBDITHER_SOURCES})

if (WIN32)
    enable_language(RC)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/win_version.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/win_version.rc" @ONLY)
    set(SOURCES ${SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/win_version.rc")
endif ()

if (WIN32)
    set(SOURCES ${SOURCES}
            src/platform/win32.cpp
            src/platform/win32.h)
else ()
    set(SOURCES ${SOURCES}
            src/platform/nonwin32.cpp
            src/platform/nonwin32.h
            src/platform/noc_file_dialog.h)
    if (APPLE)
        add_definitions(-DNOC_FILE_DIALOG_OSX)
        find_library(APPKIT AppKit)
        set_source_files_properties(src/platform/nonwin32.cpp
                PROPERTIES LANGUAGE C COMPILE_FLAGS "-x objective-c")
    else ()
        add_definitions(-DNOC_FILE_DIALOG_GTK)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
        include_directories(${GTK3_INCLUDE_DIRS})
        link_directories(${GTK3_LIBRARY_DIRS})
        add_definitions(${GTK3_CFLAGS_OTHER})
    endif ()
endif ()

add_executable(img2spec_video WIN32 ${SOURCES})
target_compile_definitions(img2spec_video PRIVATE
        VERSION="${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
set_target_properties(img2spec_video PROPERTIES OUTPUT_NAME "img2spec_video")
# See LIBDITHER_SOURCES above: vendored C code requires C11.
set_target_properties(img2spec_video PROPERTIES C_STANDARD 11)
if (WIN32)
    target_link_libraries(img2spec_video -Wl,--whole-archive ${SDL2_MAIN_LIBRARY} -Wl,--no-whole-archive)
endif ()
target_link_libraries(img2spec_video ${SDL2_LIBRARIES} ${OPENGL_LIBRARIES} Threads::Threads)

if (WIN32)
    target_link_libraries(img2spec_video winmm imm32 version)
endif ()

if (GTK3_FOUND)
    target_link_libraries(img2spec_video ${GTK3_LIBRARIES})
endif ()

if (APPKIT)
    target_link_libraries(img2spec_video ${APPKIT})
endif ()

# Release packaging (M6): install binary (+ bundled SDL2 on Windows) and docs,
# then CPack archives per platform: ZIP on Windows/macOS, TGZ on Linux.
install(TARGETS img2spec_video
        RUNTIME DESTINATION .
        BUNDLE DESTINATION .)
if (WIN32)
    if (TARGET SDL2::SDL2)
        install(FILES $<TARGET_FILE:SDL2::SDL2> DESTINATION .)
    endif ()
    install(FILES "${CMAKE_BINARY_DIR}/$<CONFIG>/SDL2.dll" DESTINATION . OPTIONAL)
endif ()
install(FILES README.md README_ru.md CHANGELOG.md DESTINATION .)

set(CPACK_PACKAGE_NAME "img2spec_video")
set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(CPACK_PACKAGE_VENDOR "nodeus")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Image Spectrumizer / img2spec video fork")
if (WIN32)
    set(CPACK_GENERATOR "ZIP")
elseif (APPLE)
    set(CPACK_GENERATOR "ZIP")
else ()
    set(CPACK_GENERATOR "TGZ")
endif ()
include(CPack)

# Black-box compatibility tests (M0). Requires Python 3, no third-party packages.
include(CTest)
if (BUILD_TESTING)
    add_test(NAME history_selftest
            COMMAND $<TARGET_FILE:img2spec_video> --history-selftest)
    add_test(NAME preset_selftest
            COMMAND $<TARGET_FILE:img2spec_video> --preset-selftest)
    add_test(NAME cell_selftest
            COMMAND $<TARGET_FILE:img2spec_video> --cell-selftest)
    add_test(NAME autosave_selftest
            COMMAND $<TARGET_FILE:img2spec_video> --autosave-selftest)
    set_tests_properties(history_selftest preset_selftest cell_selftest autosave_selftest PROPERTIES TIMEOUT 60)
    if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.12")
        find_package(Python3 COMPONENTS Interpreter)
        set(TEST_PYTHON "${Python3_EXECUTABLE}")
    else ()
        find_package(PythonInterp 3)
        set(TEST_PYTHON "${PYTHON_EXECUTABLE}")
    endif ()
    if (TEST_PYTHON)
        add_test(NAME golden_pipe
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_golden.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME cli_export
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME keyframes_semantics
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_keyframes.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME dither_determinism
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dither_determinism.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME ui_smoke
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ui_smoke.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME batch_cli
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_batch.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        add_test(NAME video_export_e2e
                COMMAND "${TEST_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_video_export.py"
                        --exe "$<TARGET_FILE:img2spec_video>")
        set_tests_properties(ui_smoke PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        set_tests_properties(video_export_e2e PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        set_tests_properties(golden_pipe cli_export keyframes_semantics dither_determinism batch_cli PROPERTIES TIMEOUT 300)

        # FrameLoader unit test (uses ffmpeg if available; skip code 77 otherwise)
        add_executable(frame_loader_test
                tests/test_frame_loader.cpp
                src/video/frame_loader.cpp
                src/video/video_decode.cpp
                src/platform/process.cpp
                src/platform/platform.cpp)
        target_include_directories(frame_loader_test PRIVATE src)
        target_link_libraries(frame_loader_test Threads::Threads)
        add_test(NAME frame_loader
                COMMAND frame_loader_test "${CMAKE_CURRENT_BINARY_DIR}/frame_loader_test_input.avi")
        set_tests_properties(frame_loader PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    else ()
        message(WARNING "Python 3 interpreter not found; CTest compatibility tests are disabled")
    endif ()
endif ()
