cmake_minimum_required(VERSION 3.20)
project(sorane_host LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
option(SORANE_REDUCED_MOTION "Use reduced-motion UI transitions" OFF)
include(FetchContent)

# Windows: build SDL2 locally with MSVC; no pkg-config, sudo, vcpkg or WSL required.
# Linux: use the existing system SDL2 package for fast native builds.
if(WIN32)
    set(SDL_SHARED OFF CACHE BOOL "Do not require SDL2.dll for the preview" FORCE)
    set(SDL_STATIC ON CACHE BOOL "Build SDL2 as a static library" FORCE)
    set(SDL_TEST OFF CACHE BOOL "Do not build SDL2 tests" FORCE)
    FetchContent_Declare(
        SDL2
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG 5d249570393f7a37e037abf22cd6012a4cc56a71 # SDL2 release-2.32.10
        GIT_SHALLOW FALSE
    )
    FetchContent_MakeAvailable(SDL2)
    set(SORANE_SDL_TARGET SDL2::SDL2)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
    set(SORANE_SDL_TARGET PkgConfig::SDL2)
endif()

# The same absolute configuration header is used by LVGL and the application.
add_compile_definitions(LV_CONF_PATH=${CMAKE_CURRENT_SOURCE_DIR}/config/lv_conf.h)
FetchContent_Declare(
    lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG 7f07a129e8d77f4984fff8e623fd5be18ff42e74 # LVGL 9.2.2
    GIT_SHALLOW FALSE
)
# Sorane needs the LVGL core + SDL backend, not upstream demo/example objects.
# Keep host builds small and avoid building unrelated optional ThorVG code.
set(LV_CONF_BUILD_DISABLE_EXAMPLES ON CACHE BOOL "Do not build LVGL examples" FORCE)
set(LV_CONF_BUILD_DISABLE_DEMOS ON CACHE BOOL "Do not build LVGL demos" FORCE)
set(LV_CONF_BUILD_DISABLE_THORVG_INTERNAL ON CACHE BOOL "Do not build the LVGL ThorVG helper" FORCE)
FetchContent_MakeAvailable(lvgl)

# LVGL 9.2.2 unconditionally advertises __declspec(dllimport) for its
# global font data to MSVC consumers, even when it builds a STATIC lvgl.lib.
# DLL import is wrong for a static consumer: MSVC searches for __imp_* and
# fails to link lv_font_montserrat_{16,20,24,32}. Keep the normal public
# LV_CONF_* definitions while stripping ONLY that import declaration from
# the static target's consumer interface. Never touch the fetched source.
if(MSVC AND NOT BUILD_SHARED_LIBS)
    get_target_property(_lvgl_public_definitions lvgl INTERFACE_COMPILE_DEFINITIONS)
    if(_lvgl_public_definitions)
        list(FILTER _lvgl_public_definitions EXCLUDE REGEX "^LV_ATTRIBUTE_EXTERN_DATA=")
        set_property(TARGET lvgl PROPERTY
            INTERFACE_COMPILE_DEFINITIONS "${_lvgl_public_definitions}")
    endif()
endif()

# LVGL's SDL backend is compiled into LVGL and requires SDL includes/linkage.
target_link_libraries(lvgl PUBLIC ${SORANE_SDL_TARGET})
set(SORANE_HOST_UI_SOURCES
    src/platform/host_sdl.c
    src/ui.c
    src/theme.c
    src/player.c
    src/player_mock.c
    src/demo_library.c
    src/screens/now_playing.c
    src/screens/library.c
    src/screens/queue.c
    src/screens/home.c
    src/screens/artwork_focus.c
    src/screens/library_extras.c
    src/demo_lyrics.c
    src/demo_collections.c
)
add_executable(sorane-preview src/main.c ${SORANE_HOST_UI_SOURCES})
target_link_libraries(sorane-preview PRIVATE lvgl ${SORANE_SDL_TARGET})
target_include_directories(sorane-preview PRIVATE src)
if(SORANE_REDUCED_MOTION)
    target_compile_definitions(sorane-preview PRIVATE SORANE_REDUCED_MOTION=1)
endif()

# The pure parser fixture is portable and is built on both host platforms.
enable_testing()
add_subdirectory(tools/device)
add_subdirectory(tools/library-gesture)
add_executable(sorane-host-visual tools/host-visual/host_visual.c ${SORANE_HOST_UI_SOURCES})
target_link_libraries(sorane-host-visual PRIVATE lvgl ${SORANE_SDL_TARGET})
target_include_directories(sorane-host-visual PRIVATE src)
if(SORANE_REDUCED_MOTION)
    target_compile_definitions(sorane-host-visual PRIVATE SORANE_REDUCED_MOTION=1)
endif()
add_test(NAME sorane-host-visual COMMAND sorane-host-visual)
set_tests_properties(sorane-host-visual PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

# Compile the Linux adapter against the native Linux host ABI as a source check.
# Cross builds are deliberately excluded until S3-TGT-01 supplies verified
# compiler/ELF evidence. This object target is not linked into the host app.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    add_library(sorane-device-source-check OBJECT
        src/platform/device_fb.c
        src/platform/device_input.c
        src/platform/device_input_parser.c
        src/platform/device_platform.c
    )
    target_link_libraries(sorane-device-source-check PRIVATE lvgl)
    target_include_directories(sorane-device-source-check PRIVATE src)
    target_compile_options(sorane-device-source-check PRIVATE
        -Wall -Wextra -Werror
    )
endif()
