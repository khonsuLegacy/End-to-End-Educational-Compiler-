# =============================================================================
#  backend/CMakeLists.txt
#
#  Target graph, and the dependency rule it enforces:
#
#      educ_core        the compiler itself. Depends on NOTHING but the C++
#                       standard library -- no JSON, no HTTP. This is what makes
#                       every phase unit-testable in isolation.
#          |
#          +-- educ_serialize   educ_core + nlohmann/json. Every to_json lives
#          |        |           here, so the phases stay format-agnostic.
#          |        +-- educc          command-line driver
#          |        +-- educ_server    Crow REST API
#          |
#          +-- unit tests (one binary per phase)
#
#  THIRD-PARTY DEPENDENCIES
#  Crow and Asio are header-only, but Crow's own CMakeLists.txt runs
#  find_package(Asio), which fails on a machine that has no system Asio. The
#  SOURCE_SUBDIR trick below points FetchContent at a directory that contains no
#  CMakeLists.txt, so the sources are downloaded but add_subdirectory() is never
#  called; the headers are then wired up by hand as INTERFACE targets. This is
#  the configuration documented in docs/architecture.md, and it behaves the same
#  on MSVC, MinGW, GCC and Clang.
# =============================================================================

include(FetchContent)

# -----------------------------------------------------------------------------
#  nlohmann/json
# -----------------------------------------------------------------------------
# v3.12.0 rather than v3.11.3: the older release declares
# cmake_minimum_required(VERSION 3.1...3.14), and CMake 4.x dropped support for
# a minimum below 3.5. v3.12.0 declares 3.5...4.0, so it stays valid on both
# CMake 3 and CMake 4. The library API is unchanged.
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# -----------------------------------------------------------------------------
#  Built-in examples -> generated C++ source
# -----------------------------------------------------------------------------
set(EDUC_EXAMPLES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/examples)
set(EDUC_EXAMPLES_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated/examples_generated.cpp)
file(GLOB EDUC_EXAMPLE_FILES CONFIGURE_DEPENDS "${EDUC_EXAMPLES_DIR}/*.edu")

add_custom_command(
    OUTPUT ${EDUC_EXAMPLES_GENERATED}
    COMMAND ${CMAKE_COMMAND}
            -DEXAMPLES_DIR=${EDUC_EXAMPLES_DIR}
            -DOUTPUT_FILE=${EDUC_EXAMPLES_GENERATED}
            -P ${CMAKE_SOURCE_DIR}/cmake/embed_examples.cmake
    DEPENDS ${EDUC_EXAMPLE_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed_examples.cmake
    COMMENT "Embedding backend/examples/*.edu into the binary"
    VERBATIM)

# -----------------------------------------------------------------------------
#  educ_core -- the compiler engine (no JSON, no HTTP)
# -----------------------------------------------------------------------------
add_library(educ_core STATIC
    src/common.cpp
    src/token.cpp
    src/lexer.cpp
    src/ast.cpp
    src/parser.cpp
    src/symbol_table.cpp
    src/semantic.cpp
    src/tac.cpp
    src/irgen.cpp
    src/cfg.cpp
    src/runtime.cpp
    src/interpreter.cpp
    src/optimizer.cpp
    src/codegen.cpp
    src/vm.cpp
    src/pipeline.cpp
    src/examples.cpp
    ${EDUC_EXAMPLES_GENERATED}
)

target_include_directories(educ_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(educ_core PRIVATE educ_warnings)
target_link_libraries(educ_core PUBLIC educ_sanitizers)

# -----------------------------------------------------------------------------
#  educ_serialize -- the only place that knows about JSON
# -----------------------------------------------------------------------------
add_library(educ_serialize STATIC src/serialize.cpp)
target_link_libraries(educ_serialize
    PUBLIC educ_core nlohmann_json::nlohmann_json
    PRIVATE educ_warnings)

# -----------------------------------------------------------------------------
#  educc -- command-line driver
# -----------------------------------------------------------------------------
add_executable(educc tools/educc.cpp)
target_link_libraries(educc PRIVATE educ_serialize educ_warnings)

# -----------------------------------------------------------------------------
#  Crow + Asio (+ optional SQLite) and the REST server
# -----------------------------------------------------------------------------
if(EDUC_BUILD_SERVER)
    FetchContent_Declare(asio
        GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
        GIT_TAG        asio-1-30-2
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  no-cmake-here)      # see the note at the top of this file
    FetchContent_MakeAvailable(asio)

    FetchContent_Declare(crow
        GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
        GIT_TAG        v1.3.5
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  no-cmake-here)
    FetchContent_MakeAvailable(crow)

    find_package(Threads REQUIRED)

    add_library(educ_http INTERFACE)
    target_include_directories(educ_http SYSTEM INTERFACE
        ${asio_SOURCE_DIR}/asio/include
        ${crow_SOURCE_DIR}/include)
    target_compile_definitions(educ_http INTERFACE ASIO_STANDALONE)
    target_link_libraries(educ_http INTERFACE Threads::Threads)

    if(WIN32)
        # Asio needs a Windows version floor and the Winsock libraries.
        target_compile_definitions(educ_http INTERFACE
            _WIN32_WINNT=0x0601
            WIN32_LEAN_AND_MEAN
            NOMINMAX)
        target_link_libraries(educ_http INTERFACE ws2_32 mswsock)
    endif()

    if(EDUC_ENABLE_SQLITE)
        FetchContent_Declare(sqlite3
            GIT_REPOSITORY https://github.com/rhuijben/sqlite-amalgamation.git
            GIT_TAG        3.55.0
            GIT_SHALLOW    TRUE
            SOURCE_SUBDIR  no-cmake-here)
        FetchContent_MakeAvailable(sqlite3)

        # Built as its own target WITHOUT the project's warning flags: this is
        # third-party C and it is not our place to be pedantic about it.
        add_library(educ_sqlite STATIC ${sqlite3_SOURCE_DIR}/sqlite3.c)
        target_include_directories(educ_sqlite SYSTEM PUBLIC ${sqlite3_SOURCE_DIR})
        target_compile_definitions(educ_sqlite PUBLIC
            SQLITE_OMIT_LOAD_EXTENSION=1
            SQLITE_THREADSAFE=1)
        if(NOT WIN32)
            target_link_libraries(educ_sqlite PUBLIC ${CMAKE_DL_LIBS})
        endif()
        if(MSVC)
            target_compile_options(educ_sqlite PRIVATE /W0)
        else()
            target_compile_options(educ_sqlite PRIVATE -w)
        endif()
    endif()

    add_library(educ_webapp STATIC server/history.cpp server/routes.cpp)
    target_include_directories(educ_webapp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/server)
    target_link_libraries(educ_webapp
        PUBLIC educ_serialize educ_http
        PRIVATE educ_warnings)
    if(EDUC_ENABLE_SQLITE)
        target_link_libraries(educ_webapp PUBLIC educ_sqlite)
        target_compile_definitions(educ_webapp PUBLIC EDUC_HAVE_SQLITE=1)
    endif()
    # Where the built frontend lives, so Crow can serve it when it exists.
    target_compile_definitions(educ_webapp PUBLIC
        EDUC_FRONTEND_DIR="${CMAKE_SOURCE_DIR}/frontend/dist")

    add_executable(educ_server server/main.cpp)
    target_link_libraries(educ_server PRIVATE educ_webapp educ_warnings)
endif()

# -----------------------------------------------------------------------------
#  Tests
# -----------------------------------------------------------------------------
if(EDUC_BUILD_TESTS)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.2
        GIT_SHALLOW    TRUE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)   # match the project's CRT on MSVC
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    include(GoogleTest)

    # One binary per phase: failures are easy to locate and ctest runs them in
    # parallel.
    set(EDUC_TEST_TARGETS
        test_lexer
        test_parser
        test_semantic
        test_ir
        test_optimizer
        test_codegen
        test_pipeline
        test_serialize
        test_robustness
    )

    foreach(_t IN LISTS EDUC_TEST_TARGETS)
        add_executable(${_t} tests/${_t}.cpp)
        target_link_libraries(${_t} PRIVATE educ_serialize GTest::gtest_main educ_warnings)
        target_include_directories(${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        gtest_discover_tests(${_t}
            DISCOVERY_TIMEOUT 60
            PROPERTIES TIMEOUT 300)
    endforeach()

    # The integration test starts the real Crow server on a free port in a
    # background thread and talks to it over a real socket.
    if(EDUC_BUILD_SERVER)
        # test_server provides its own main() so it can install a global test
        # environment that starts and stops the server, hence gtest, not
        # gtest_main.
        add_executable(test_server tests/test_server.cpp)
        target_link_libraries(test_server
            PRIVATE educ_webapp GTest::gtest educ_warnings)
        target_include_directories(test_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        # Registered as ONE ctest test rather than discovered case by case.
        # Each discovered case would be its own process, so the server would be
        # started and stopped ~25 times and two of those processes could race
        # for the same port. RUN_SERIAL keeps it away from the other suites.
        add_test(NAME ServerIntegration COMMAND test_server)
        set_tests_properties(ServerIntegration PROPERTIES
            TIMEOUT 300
            RUN_SERIAL TRUE
            LABELS integration)
    endif()
endif()
