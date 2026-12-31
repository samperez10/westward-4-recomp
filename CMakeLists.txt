cmake_minimum_required(VERSION 3.22)
project(westward4_recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(WW_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated" CACHE PATH
    "Directory produced by tools/ww4_lift.py")
set(WW_ASSETS "" CACHE PATH "Retail Westward IV directory (host tests only)")

file(GLOB WW_LIFTED_SRCS "${WW_GEN_DIR}/exe/recomp_*.c")
list(SORT WW_LIFTED_SRCS)

if(NOT WW_LIFTED_SRCS)
    message(FATAL_ERROR
        "No lifted code in ${WW_GEN_DIR}/exe.\n"
        "Generate it first:\n"
        "  python3 tools/verify_assets.py --dir \"<retail dir>\"\n"
        "  python3 tools/ww4_lift.py \"<retail dir>/Westward_IV.exe\" -o generated --retail-dir \"<retail dir>\"")
endif()

set(WW_RUNTIME_SRCS
    runtime/ww4_dispatch.c
    runtime/ww4_modules.c
    runtime/ww4_vfs.c
    runtime/ww4_win32_core.c
    runtime/ww4_win32_ext.c
    runtime/ww4_gdi.c
    runtime/ww4_gl.c
    runtime/ww4_al.c
    runtime/ww4_simd.c
    runtime/ww4_hooks.c
)

# Lifted x86 is aliasing-hostile by construction; never relax -fno-strict-aliasing.
set(WW_OPT_LEVEL "-O3" CACHE STRING "Compiler optimization level for ww4_lifted and ww4_runtime")

set(WW_COMMON_CFLAGS
    ${WW_OPT_LEVEL}
    -fno-strict-aliasing
    -fomit-frame-pointer
    -fno-math-errno
    -fno-trapping-math
    -Wno-unused-variable
    -Wno-unused-label
    -Wno-unused-function
    -Wno-unused-but-set-variable
)

# Separate lifted translation units from runtime shims so runtime edits relink in seconds
add_library(ww4_runtime STATIC ${WW_RUNTIME_SRCS})
target_include_directories(ww4_runtime PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${WW_GEN_DIR}"
    "${WW_GEN_DIR}/exe")
target_compile_options(ww4_runtime PRIVATE ${WW_COMMON_CFLAGS})

add_library(ww4_lifted STATIC ${WW_LIFTED_SRCS})
target_include_directories(ww4_lifted PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/runtime"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${WW_GEN_DIR}"
    "${WW_GEN_DIR}/exe")
target_compile_options(ww4_lifted PRIVATE ${WW_COMMON_CFLAGS})
set_target_properties(ww4_lifted PROPERTIES LINK_INTERFACE_MULTIPLICITY 2)

add_library(ww4_core INTERFACE)
target_link_libraries(ww4_core INTERFACE "-Wl,--start-group" ww4_lifted ww4_runtime "-Wl,--end-group")

option(WW_BUILD_ANDROID_APK "Build Android JNI shared library" OFF)

if(WW_BUILD_ANDROID_APK OR CMAKE_ANDROID_NDK)
    target_compile_definitions(ww4_runtime PUBLIC WW_ANDROID_APP=1)
    target_compile_definitions(ww4_lifted  PUBLIC WW_ANDROID_APP=1)

    set(NOX11 ON CACHE BOOL "" FORCE)
    set(NOEGL ON CACHE BOOL "" FORCE)
    set(STATICLIB ON CACHE BOOL "" FORCE)
    set(NO_INIT_CONSTRUCTOR ON CACHE BOOL "" FORCE)
    set(GL4ES_COMPILE_FOR_USE_IN_SHARED_LIBRARY ON CACHE BOOL "" FORCE)
    set(USE_CLOCK ON CACHE BOOL "" FORCE)

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/gl4es/CMakeLists.txt")
        set(WW4_GL4ES_SRC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/gl4es")
        add_subdirectory("${WW4_GL4ES_SRC}" "${CMAKE_BINARY_DIR}/gl4es")
    else()
        include(FetchContent)
        FetchContent_Declare(gl4es
            GIT_REPOSITORY https://github.com/ptitSeb/gl4es.git
            GIT_TAG        v1.1.6
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(gl4es)
        set(WW4_GL4ES_SRC "${gl4es_SOURCE_DIR}")
    endif()

    target_include_directories(ww4_runtime PUBLIC "${WW4_GL4ES_SRC}/include")
    target_compile_options(GL PRIVATE -O3 -ffast-math -fno-math-errno -flto=thin)
    target_compile_options(ww4_runtime PRIVATE -flto=thin)
    target_compile_options(ww4_lifted  PRIVATE -flto=thin)

    add_library(westward4 SHARED android/app/src/main/cpp/android_main.c)
    target_include_directories(westward4 PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/runtime"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
        "${WW4_GL4ES_SRC}/include"
        "${WW_GEN_DIR}"
        "${WW_GEN_DIR}/exe")
    target_compile_options(westward4 PRIVATE ${WW_COMMON_CFLAGS} -flto=thin)
    target_link_options(westward4 PRIVATE -flto=thin)
    target_link_libraries(westward4 PRIVATE ww4_core GL EGL android log z m dl)
else()
    enable_testing()

    add_executable(ww4_shim_tests tests/shim_tests.c)
    target_link_libraries(ww4_shim_tests PRIVATE ww4_runtime z m dl pthread EGL GL)
    add_test(NAME ww4_shim_tests COMMAND ww4_shim_tests)

    add_executable(ww4_host tests/ww4_host.c)
    target_link_libraries(ww4_host PRIVATE ww4_core z m dl pthread EGL GL)
    target_link_options(ww4_host PRIVATE -rdynamic)

    if(WW_ASSETS)
        add_test(NAME ww4_boot_and_render
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_boot"
                             --verify-audio
                             --alarm 180
                             --frames 1100)

        add_test(NAME ww4_clean_exit
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_exit"
                             --clean-exit
                             --alarm 180
                             --frames 1800)

        add_test(NAME ww4_profile_and_gameplay
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_gameplay"
                             --profile-gameplay
                             --alarm 240
                             --frames 3000)

        add_test(NAME ww4_widescreen_toggle
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_wide"
                             --wide 1366
                             --alarm 240
                             --frames 3000)

        add_test(NAME ww4_post_gameplay_exit
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_post_exit"
                             --post-gameplay-exit
                             --alarm 240
                             --frames 3600)

        add_test(NAME ww4_sandbox_launch
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_sandbox"
                             --sandbox
                             --alarm 240
                             --frames 3000)

        add_test(NAME ww4_save_and_load
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_saveload"
                             --save-load
                             --alarm 300
                             --frames 4500)

        add_test(NAME ww4_quests_and_menus
            COMMAND ww4_host --assets "${WW_ASSETS}"
                             --image "${WW_GEN_DIR}/exe/image.bin"
                             --save "${CMAKE_BINARY_DIR}/test_saves_quests"
                             --quests-menus
                             --alarm 300
                             --frames 4000)
    endif()
endif()
