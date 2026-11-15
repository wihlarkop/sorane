if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.20)
    project(sorane_device_input_fixture LANGUAGES C)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(device_input_parser_fixture
    device_input_parser_test.c
    ../../src/platform/device_input_parser.c
)
target_include_directories(device_input_parser_fixture PRIVATE ../../src/platform)

if(MSVC)
    target_compile_options(device_input_parser_fixture PRIVATE /W4 /WX)
else()
    target_compile_options(device_input_parser_fixture PRIVATE -Wall -Wextra -Werror)
endif()

enable_testing()
add_test(NAME device_input_parser_fixture COMMAND device_input_parser_fixture)
