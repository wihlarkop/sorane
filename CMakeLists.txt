cmake_minimum_required(VERSION 3.20)
project(sorane_host LANGUAGES C)

# Pin upstream source by immutable commit. Do not vendor/copy a community UI.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
include(FetchContent)

# LVGL's internal config loader consumes this exact absolute header path.
add_compile_definitions(LV_CONF_PATH=${CMAKE_CURRENT_SOURCE_DIR}/config/lv_conf.h)
FetchContent_Declare(
    lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG 7f07a129e8d77f4984fff8e623fd5be18ff42e74
    GIT_SHALLOW FALSE
)
FetchContent_MakeAvailable(lvgl)

# The SDL driver is compiled into LVGL, so it needs the dependency too.
target_link_libraries(lvgl PUBLIC PkgConfig::SDL2)
add_executable(sorane-preview src/main.c src/ui.c)
target_link_libraries(sorane-preview PRIVATE lvgl PkgConfig::SDL2)
target_include_directories(sorane-preview PRIVATE src)
