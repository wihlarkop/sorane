cmake_minimum_required(VERSION 3.20)
project(sorane_host LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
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
FetchContent_MakeAvailable(lvgl)

# LVGL's SDL backend is compiled into LVGL and requires SDL includes/linkage.
target_link_libraries(lvgl PUBLIC ${SORANE_SDL_TARGET})
add_executable(sorane-preview src/main.c src/ui.c)
target_link_libraries(sorane-preview PRIVATE lvgl ${SORANE_SDL_TARGET})
target_include_directories(sorane-preview PRIVATE src)
