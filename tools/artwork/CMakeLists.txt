cmake_minimum_required(VERSION 3.16)
project(sorane_artwork_fixture C)

enable_testing()
add_executable(artwork_fixture
    "${CMAKE_CURRENT_LIST_DIR}/../../src/artwork/fallback.c"
    "${CMAKE_CURRENT_LIST_DIR}/artwork_fixture.c")
target_include_directories(artwork_fixture PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../src/artwork")
target_compile_features(artwork_fixture PRIVATE c_std_11)
if(MSVC)
    target_compile_options(artwork_fixture PRIVATE /W4 /WX)
else()
    target_compile_options(artwork_fixture PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

option(SORANE_ARTWORK_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)
if(SORANE_ARTWORK_SANITIZERS)
    if(MSVC)
        target_compile_options(artwork_fixture PRIVATE /fsanitize=address)
    else()
        target_compile_options(artwork_fixture PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(artwork_fixture PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME artwork_fixture COMMAND artwork_fixture)
