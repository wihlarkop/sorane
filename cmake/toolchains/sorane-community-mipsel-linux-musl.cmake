# Sorane's explicit community-reported profile; not verified against stock DISC.
# Activation is opt-in via SORANE_MIPS_TOOLCHAIN_ROOT. This file never locates
# arbitrary host compilers or a firmware/sysroot.
if(NOT DEFINED ENV{SORANE_MIPS_TOOLCHAIN_ROOT} OR
   "$ENV{SORANE_MIPS_TOOLCHAIN_ROOT}" STREQUAL "")
    message(FATAL_ERROR
        "Set SORANE_MIPS_TOOLCHAIN_ROOT to an independently reviewed, "
        "lawfully obtained mipsel-linux-musl toolchain. Target compatibility "
        "remains UNKNOWN until ELF evidence is independently reviewed.")
endif()

file(TO_CMAKE_PATH "$ENV{SORANE_MIPS_TOOLCHAIN_ROOT}" _sorane_toolchain_root)
set(_sorane_prefix "${_sorane_toolchain_root}/bin/mipsel-linux-musl-")
foreach(_tool gcc ar ranlib strip)
    if(NOT EXISTS "${_sorane_prefix}${_tool}")
        message(FATAL_ERROR "Missing required tool: ${_sorane_prefix}${_tool}")
    endif()
endforeach()

execute_process(
    COMMAND "${_sorane_prefix}gcc" --version
    RESULT_VARIABLE _sorane_version_result
    OUTPUT_VARIABLE _sorane_version_output
    ERROR_VARIABLE _sorane_version_error
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _sorane_version_result EQUAL 0 OR
   NOT "${_sorane_version_output}" MATCHES "11\\.2\\.0")
    message(FATAL_ERROR
        "Expected the reported GCC 11.2.0 community profile; compiler self-report was: "
        "${_sorane_version_output}${_sorane_version_error}")
endif()

execute_process(
    COMMAND "${_sorane_prefix}gcc" -dumpmachine
    RESULT_VARIABLE _sorane_triple_result
    OUTPUT_VARIABLE _sorane_triple
    ERROR_VARIABLE _sorane_triple_error
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _sorane_triple_result EQUAL 0 OR
   NOT _sorane_triple STREQUAL "mipsel-linux-musl")
    message(FATAL_ERROR
        "Expected compiler triple mipsel-linux-musl; got '${_sorane_triple}'. "
        "${_sorane_triple_error}")
endif()

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR mips)
set(CMAKE_C_COMPILER "${_sorane_prefix}gcc")
set(CMAKE_AR "${_sorane_prefix}ar")
set(CMAKE_RANLIB "${_sorane_prefix}ranlib")
set(CMAKE_STRIP "${_sorane_prefix}strip")
set(CMAKE_C_COMPILER_TARGET mipsel-linux-musl)
set(CMAKE_C_FLAGS_INIT
    "-march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -static")

# Deliberately do not set CMAKE_SYSROOT. The community build uses musl; no stock
# firmware sysroot was obtained or shown necessary for the static probe.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
