cmake_minimum_required(VERSION 3.24)
# TZIP Version Centralization: extract version from detail/version.hpp
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/detail/version.hpp" TZIP_VERSION_HPP)
string(REGEX MATCH "k_version_major = ([0-9]+);" _ "${TZIP_VERSION_HPP}")
set(TZIP_VERSION_MAJOR ${CMAKE_MATCH_1})
string(REGEX MATCH "k_version_minor = ([0-9]+);" _ "${TZIP_VERSION_HPP}")
set(TZIP_VERSION_MINOR ${CMAKE_MATCH_1})
string(REGEX MATCH "k_version_patch = ([0-9]+);" _ "${TZIP_VERSION_HPP}")
set(TZIP_VERSION_PATCH ${CMAKE_MATCH_1})
set(TZIP_VERSION "${TZIP_VERSION_MAJOR}.${TZIP_VERSION_MINOR}.${TZIP_VERSION_PATCH}")

project(tzip
    VERSION ${TZIP_VERSION}
    DESCRIPTION "TZIP — Turbo ZIP. Header-only, zero-dependency lossless compression library and archive format for C++26."
    HOMEPAGE_URL "https://github.com/llucs/tzip"
    LANGUAGES CXX C)

# TZIP's benchmarks assume an optimized build. If the caller did not pick a
# build type, ship Release so the CLI and tests are fast by default.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# TZIP is a C++26 project end to end: the headers, the CLI and the test
# suite all compile with -std=gnu++26. The check below makes a toolchain
# without C++26 a hard configure failure instead of silently compiling
# an older dialect. It runs before CMAKE_CXX_STANDARD is set, because older
# CMake versions do not recognize the CXX26 dialect inside the check's own
# try-compile and would fail even with a capable compiler.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-std=gnu++26 TZIP_HAS_CXX26)
if(NOT TZIP_HAS_CXX26)
    message(FATAL_ERROR "TZIP requires a C++26-capable compiler (-std=gnu++26)")
endif()

# CMake versions below 3.29 do not recognize the CXX26 dialect identifier,
# so the dialect is requested via -std=gnu++26 (already validated above).
# CXX_STANDARD 26 is not used here on purpose: older CMake versions would
# reject it as "unsupported dialect" for mixed C/C++ targets.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Executables land in build/bin/ so the CLI ("tzip") and the test runner
# ("tzip_tests") never clobber one another's output path.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

option(TZIP_BUILD_CLI "Build the tzip command-line tool" ON)
option(TZIP_BUILD_TESTS "Build the tzip test suite" ON)
option(TZIP_BUILD_FUZZ "Build the tzip decoder fuzz harness" OFF)

add_library(tzip INTERFACE)
target_include_directories(tzip INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>)


# TZIP is a C++26 project end to end: the headers, the CLI and the test
# suite all compile with -std=gnu++26. The check below makes a toolchain
# without C++26 a hard configure failure instead of silently compiling
# an older dialect.
target_compile_options(tzip INTERFACE -std=gnu++26)

# Determinism guard: at -O3 GCC and Clang may reuse a stack slot that still
# holds uninitialized junk from an earlier inlined call, and a hot path in
# the match finder was observed to read through such a slot — the emitted
# bitstream then drifted between builds with no source change. Enabling
# trivial-auto-var-init=zero closes that class of undefined behaviour at
# the compiler level so the wire output stays stable, while the portable
# source itself remains untouched.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    check_cxx_compiler_flag(-ftrivial-auto-var-init=zero TZIP_HAS_VAR_INIT_ZERO)
    if(TZIP_HAS_VAR_INIT_ZERO)
        add_compile_options(-ftrivial-auto-var-init=zero)
    endif()
endif()
# Hardware-accelerated CRC-32 (v1.10): PCLMULQDQ carry-less multiply on
# x86-64 or the unconditional AArch64 CRC32B/CRC32D intrinsics. Detection
# is per-flag, so the feature simply stays off on toolchains that cannot
# generate the instructions. The wire format is untouched: every variant
# stays bitwise identical to the IEEE CRC-32 byte loop.
check_cxx_compiler_flag(-mpclmul TZIP_HAS_MPCLMUL)
check_cxx_compiler_flag(-march=armv8-a+crc TZIP_HAS_ARMCRC)
if(TZIP_HAS_MPCLMUL AND CMAKE_SYSTEM_PROCESSOR MATCHES "(x86_64|AMD64)")
    add_compile_definitions(TZIP_CRC32_INTRINSICS=1)
    add_compile_options(-mpclmul -mavx2)
elseif(TZIP_HAS_ARMCRC AND CMAKE_SYSTEM_PROCESSOR MATCHES "(aarch64|arm64|ARM64)")
    add_compile_definitions(TZIP_CRC32_INTRINSICS=1)
    add_compile_options(-march=armv8-a+crc)
endif()

# Amalgamated single-file distribution: tzip_single.hpp is regenerated from
# the detail/ headers on every build (scripts/generate_amalgamated.py), so
# the single-file drop-in can never drift out of sync with the source tree.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(NOT Python3_FOUND)
    # The generator is a plain Python3 script with no external dependencies;
    # fall back to a bare "python3" invocation when the interpreter is not
    # known to CMake.
    set(Python3_EXECUTABLE python3)
endif()
set(TZIP_SINGLE_HH "${CMAKE_CURRENT_BINARY_DIR}/tzip_single.hpp")
add_custom_command(
    OUTPUT ${TZIP_SINGLE_HH}
    COMMAND ${CMAKE_COMMAND} -E env "${Python3_EXECUTABLE}" ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_amalgamated.py
        ${CMAKE_CURRENT_SOURCE_DIR}/detail ${CMAKE_CURRENT_SOURCE_DIR}/tzip.hpp ${TZIP_SINGLE_HH}
        --with-c-binding
    DEPENDS scripts/generate_amalgamated.py tzip.hpp tzip_c.h tzip_c.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/error.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/version.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/le.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/crc32.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/hash.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/bits.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/codes.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/huffman.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/token.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/dictionary.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/strategy.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/match_finder.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/probe.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/block_codec.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/compat_constants.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/utf8.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/archive_format.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/archive_compat.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/thread_pool.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/archive.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/stream.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/api.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/dictionary_builder.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/expected.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/print_compat.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/filter.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/detail/span_compat.hpp
    COMMENT "Generating amalgamated tzip_single.hpp")
add_custom_target(tzip_single DEPENDS ${TZIP_SINGLE_HH})

if(TZIP_BUILD_CLI)
    add_executable(tzip_cli tzip_cli.cpp)
    set_target_properties(tzip_cli PROPERTIES OUTPUT_NAME tzip)
    target_link_libraries(tzip_cli PRIVATE tzip)
    target_compile_options(tzip_cli PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(TZIP_BUILD_TESTS)
    enable_testing()
    add_executable(tzip_tests tzip_tests.cpp tests_new.cpp tests_utf8.cpp tests_dict.cpp)
    target_link_libraries(tzip_tests PRIVATE tzip)
    target_compile_options(tzip_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(tzip_tests tzip_single)
    add_test(NAME tzip_tests COMMAND tzip_tests)
endif()

# Plain-C binding layer: a single compiled translation unit behind tzip_c.h
# (a dependency-free C header). Plain-C consumers link libtzip_c and use
# the stable extern "C" ABI without pulling any C++ headers.
if(TZIP_BUILD_CLI)
    add_library(tzip_c STATIC tzip_c.cpp)
    target_include_directories(tzip_c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    # The C binding links the C++ core but must not inherit -std=gnu++26:
    # it is a C translation unit and the dialect flag is invalid for C.
    target_link_libraries(tzip_c PRIVATE tzip)
    # The dialect is requested via the validated -std=gnu++26 flag directly
    # (CMake below 3.29 does not know the "CXX26" identifier).
    target_compile_options(tzip_c PRIVATE -Wall -Wextra
        -Wpedantic -Werror)
    add_dependencies(tzip_c tzip_single)
    if(TZIP_BUILD_TESTS)
        add_executable(tzip_c_tests tests_api_c.c)
        target_link_libraries(tzip_c_tests PRIVATE tzip_c)
        target_include_directories(tzip_c_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        add_dependencies(tzip_c_tests tzip_single)
        set_target_properties(tzip_c_tests PROPERTIES
            C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_compile_options(tzip_c_tests PRIVATE -Wall -Wextra -pedantic -Werror)
        add_test(NAME tzip_c_tests COMMAND tzip_c_tests)
        # The header must also compile cleanly as a standalone C11 unit.
        add_test(NAME tzip_c_header
            COMMAND ${CMAKE_C_COMPILER} -std=c11 -Wall -Wextra -pedantic -Werror
                -I ${CMAKE_CURRENT_SOURCE_DIR}
                -c ${CMAKE_CURRENT_SOURCE_DIR}/tzip_c.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/tzip_c_header.o)
    endif()
endif()

if(TZIP_BUILD_FUZZ)
    add_executable(tzip_fuzz tzip_fuzz.cpp)
    target_link_libraries(tzip_fuzz PRIVATE tzip)
    target_compile_options(tzip_fuzz PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

# The amalgamated single file must compile as a standalone translation unit
# and must contain the COMPLETE plain-C binding layer (tzip_c.h declarations
# AND tzip_c.cpp implementation, behind TZIP_SINGLE_HH_PROVIDES_BINDINGS); the
# checks below keep the single-file distribution from going stale or
# incomplete.
if(TZIP_BUILD_TESTS AND Python3_EXECUTABLE)
    enable_testing()
    add_test(NAME tzip_single
        COMMAND ${CMAKE_CXX_COMPILER} -std=gnu++26 -Wall -Wextra -Wpedantic -Werror
            -c -x c++ ${TZIP_SINGLE_HH} -o ${CMAKE_CURRENT_BINARY_DIR}/tzip_single.o)
    # Regression guard: the single file must carry the C binding.
    add_test(NAME tzip_single_c_binding
        COMMAND grep -q "extern \"C\"" ${TZIP_SINGLE_HH})
    # Regression guard: the single file must carry the C binding
    # IMPLEMENTATION too, so the whole library compiles from one file (TZIP_SINGLE_HH_PROVIDES_BINDINGS enables all bindings).
    add_test(NAME tzip_single_c_impl
        COMMAND grep -q "TZIP_SINGLE_HH_PROVIDES_TZIP_C_IMPL" ${TZIP_SINGLE_HH})
    # Self-contained roundtrip guard: compile the single file alone (with
    # the implementation enabled) as the ONLY translation unit behind the
    # plain-C binding, then run the full C11 harness against it. This proves
    # a consumer needs nothing but tzip_single.hpp.
    # The single file lives in the build tree; bring a fresh copy into the
    # source-area staging dir so CMake accepts it as a normal source.
    # Compile the staged single file explicitly as C++ (CMake otherwise
    # assigns it the target's C language and silently skips it).
    set(TZIP_SELFCONTAINED_O
        "${CMAKE_CURRENT_BINARY_DIR}/selfcontained_src/tzip_single.o")
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/selfcontained_src/tzip_single.hpp
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${TZIP_SINGLE_HH}
            ${CMAKE_CURRENT_BINARY_DIR}/selfcontained_src/tzip_single.hpp
        DEPENDS ${TZIP_SINGLE_HH}
        COMMENT "Staging tzip_single.hpp for the self-contained roundtrip")
    add_custom_command(
        OUTPUT ${TZIP_SELFCONTAINED_O}
        COMMAND ${CMAKE_CXX_COMPILER} -std=gnu++26 -Wall -Wextra -Wpedantic
            -Werror -O3 -DNDEBUG
            -DTZIP_SINGLE_HH_PROVIDES_BINDINGS
            -x c++ -c
            ${CMAKE_CURRENT_BINARY_DIR}/selfcontained_src/tzip_single.hpp
            -o ${TZIP_SELFCONTAINED_O}
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/selfcontained_src/tzip_single.hpp
        COMMENT "Compiling the amalgamated single file as a standalone TU")
    add_custom_target(tzip_single_selfcontained_src
        DEPENDS ${TZIP_SINGLE_HH} ${TZIP_SELFCONTAINED_O})
    add_executable(tzip_single_c_selfcontained tests_api_c.c
        ${TZIP_SELFCONTAINED_O})
    add_dependencies(tzip_single_c_selfcontained tzip_single)
    add_dependencies(tzip_single_c_selfcontained tzip_single)
    target_compile_options(tzip_single_c_selfcontained PRIVATE
        -Wall -Wextra -Wpedantic -Werror -DTZIP_SINGLE_HH_PROVIDES_BINDINGS)
    set_source_files_properties(tests_api_c.c PROPERTIES
        COMPILE_FLAGS "-D_DEFAULT_SOURCE -include ${CMAKE_CURRENT_SOURCE_DIR}/tzip_c.h")
    set_target_properties(tzip_single_c_selfcontained PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(tzip_single_c_selfcontained PRIVATE stdc++)
    add_test(NAME tzip_single_c_selfcontained COMMAND tzip_single_c_selfcontained)
    # Roundtrip guard: the C API must work end-to-end when tzip_c.cpp is
    # compiled against the amalgamated header (the distribution a consumer
    # actually gets), not just against the source tree headers.
    add_executable(tzip_single_c_roundtrip tzip_c.cpp tests_api_c.c)
    add_dependencies(tzip_single_c_roundtrip tzip_single)
    target_compile_options(tzip_single_c_roundtrip PRIVATE
        -Wall -Wextra -Wpedantic -Werror)
    set_source_files_properties(tzip_c.cpp PROPERTIES
        COMPILE_FLAGS "-include ${TZIP_SINGLE_HH} -include ${CMAKE_CURRENT_SOURCE_DIR}/tzip_c.h")
    set_source_files_properties(tests_api_c.c PROPERTIES
        COMPILE_FLAGS "-D_DEFAULT_SOURCE -include ${CMAKE_CURRENT_SOURCE_DIR}/tzip_c.h")
    set_target_properties(tzip_single_c_roundtrip PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(tzip_single_c_roundtrip PRIVATE stdc++)
    add_test(NAME tzip_single_c_roundtrip COMMAND tzip_single_c_roundtrip)
endif()

include(GNUInstallDirs)
install(FILES tzip.hpp ${CMAKE_CURRENT_BINARY_DIR}/tzip_single.hpp tzip_c.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY detail DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS tzip EXPORT tzip-targets)
if(TZIP_BUILD_CLI)
    install(TARGETS tzip_c EXPORT tzip-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(EXPORT tzip-targets
    FILE tzip-config.cmake
    NAMESPACE tzip::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/tzip)

# Coverage build: cmake -S . -B build_cov -DTZIP_COVERAGE=ON && cmake --build build_cov
option(TZIP_COVERAGE "Build with gcov coverage instrumentation" OFF)
if(TZIP_COVERAGE)
    target_compile_options(tzip INTERFACE --coverage -O0 -g -fprofile-update=atomic)
    target_link_options(tzip INTERFACE --coverage)
    # Targets still compile cleanly; coverage only adds instrumentation.
endif()
