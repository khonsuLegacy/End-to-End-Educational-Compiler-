# =============================================================================
#  End-to-End Educational Compiler -- top-level build
#
#  Layout
#    backend/   C++17 compiler engine, Crow REST server, tests
#    frontend/  React + Vite GUI (built with npm, not CMake)
#
#  Common invocations
#    cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
#    ctest --test-dir build --output-on-failure
#    cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DEDUC_ENABLE_SANITIZERS=ON
# =============================================================================
cmake_minimum_required(VERSION 3.19)

project(educational-compiler
        VERSION 1.0.0
        DESCRIPTION "End-to-End Educational Compiler for the EduLang teaching language"
        LANGUAGES CXX C)   # C is needed only for the SQLite amalgamation

# --- language level ----------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)          # -std=c++17, never -std=gnu++17

# --- options -----------------------------------------------------------------
option(EDUC_BUILD_TESTS      "Build the unit and integration test suite" ON)
option(EDUC_BUILD_SERVER     "Build the Crow REST server (fetches Crow + Asio)" ON)
option(EDUC_ENABLE_SANITIZERS "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(EDUC_ENABLE_SQLITE    "Enable the SQLite-backed compile history endpoint" ON)
option(EDUC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# --- output locations --------------------------------------------------------
# Everything lands in build/bin so scripts/run-dev.sh can find the server
# without knowing which generator was used.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(cfg IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} ${CMAKE_BINARY_DIR}/bin)
endforeach()

# Default to Release for single-config generators so a student who just runs
# `cmake -B build` does not silently get an unoptimised, assertion-heavy build.
get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _is_multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

# =============================================================================
#  educ_warnings -- one interface target carrying the project's warning policy
#  so every target opts in the same way. See docs/architecture.md.
# =============================================================================
add_library(educ_warnings INTERFACE)

if(MSVC)
  target_compile_options(educ_warnings INTERFACE
      /W4             # closest MSVC equivalent of -Wall -Wextra
      /permissive-    # strict standard conformance (MSVC's -Wpedantic)
      /utf-8          # the sources are UTF-8
      /bigobj         # Crow's templates produce very large object files
      /wd4459         # "declaration hides global" -- fires inside Asio headers
  )
  target_compile_definitions(educ_warnings INTERFACE
      _CRT_SECURE_NO_WARNINGS
      NOMINMAX
      WIN32_LEAN_AND_MEAN
  )
  if(EDUC_WARNINGS_AS_ERRORS)
    target_compile_options(educ_warnings INTERFACE /WX)
  endif()
else()
  target_compile_options(educ_warnings INTERFACE
      -Wall -Wextra -Wpedantic
      -Wshadow
      -Wnon-virtual-dtor
      -Wold-style-cast
      -Wcast-align
      -Wunused
      -Woverloaded-virtual
      -Wconversion
      -Wsign-conversion
      -Wdouble-promotion
      -Wformat=2
  )
  if(EDUC_WARNINGS_AS_ERRORS)
    target_compile_options(educ_warnings INTERFACE -Werror)
  endif()
endif()

# --- stack size on Windows ---------------------------------------------------
# A recursive-descent parser recurses once per nesting level, and the test
# suite deliberately feeds it thousands of levels. Windows defaults a thread to
# a 1 MB stack where Linux gives 8 MB, so the same input that is merely
# rejected on Linux overflows the stack on Windows. The parser has its own
# depth limit, but matching Linux's headroom removes the whole class of
# difference between the platforms.
if(MSVC)
  target_link_options(educ_warnings INTERFACE /STACK:8388608)
endif()

# MinGW additionally needs big object files for Crow's deeply templated code.
if(MINGW)
  target_compile_options(educ_warnings INTERFACE -Wa,-mbig-obj)
  target_link_options(educ_warnings INTERFACE -Wl,--stack,8388608)
endif()

# =============================================================================
#  educ_sanitizers -- opt-in ASan/UBSan, used by the debug test configuration
# =============================================================================
add_library(educ_sanitizers INTERFACE)
if(EDUC_ENABLE_SANITIZERS)
  if(MSVC)
    target_compile_options(educ_sanitizers INTERFACE /fsanitize=address)
    message(STATUS "Sanitizers: AddressSanitizer (MSVC; UBSan is not available)")
  else()
    target_compile_options(educ_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(educ_sanitizers INTERFACE -fsanitize=address,undefined)
    message(STATUS "Sanitizers: AddressSanitizer + UndefinedBehaviorSanitizer")
  endif()
endif()

if(EDUC_BUILD_TESTS)
  enable_testing()
endif()

add_subdirectory(backend)

# --- summary -----------------------------------------------------------------
message(STATUS "")
message(STATUS "=== educational-compiler ${PROJECT_VERSION} ===")
message(STATUS "  compiler       : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  build type     : ${CMAKE_BUILD_TYPE}")
message(STATUS "  tests          : ${EDUC_BUILD_TESTS}")
message(STATUS "  server (Crow)  : ${EDUC_BUILD_SERVER}")
message(STATUS "  sqlite history : ${EDUC_ENABLE_SQLITE}")
message(STATUS "  sanitizers     : ${EDUC_ENABLE_SANITIZERS}")
message(STATUS "")
