cmake_minimum_required(VERSION 3.25)

# Read before project() so the version travels with the package rather than
# being spelled twice. CONFIGURE_DEPENDS is not available here, so the file is
# added to CMAKE_CONFIGURE_DEPENDS below: without it a warm build tree keeps
# shipping the version it was configured with.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LIBTMUX_VERSION_TEXT)
string(STRIP "${LIBTMUX_VERSION_TEXT}" LIBTMUX_VERSION_TEXT)
set_property(
  DIRECTORY
  APPEND
  PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

# `project(VERSION)` takes digits and dots and nothing else, so a semantic
# version carrying a prerelease tag cannot be handed to it whole. The file
# stays the one place the version is written; this splits it, and the full
# string is what the library reports and what a human sees.
set(LIBTMUX_VERSION_FULL "${LIBTMUX_VERSION_TEXT}")
if(NOT LIBTMUX_VERSION_TEXT MATCHES "^([0-9]+(\\.[0-9]+)*)")
  message(FATAL_ERROR "VERSION does not begin with a number: ${LIBTMUX_VERSION_TEXT}")
endif()
set(LIBTMUX_VERSION_NUMERIC "${CMAKE_MATCH_1}")

project(
  libtmux_cxx
  VERSION "${LIBTMUX_VERSION_NUMERIC}"
  DESCRIPTION "A typed C++ interface to tmux"
  HOMEPAGE_URL "https://github.com/libtmux/libtmux-cxx"
  LANGUAGES CXX)

option(LIBTMUX_BUILD_TESTS "Build libtmux C++ tests" ${PROJECT_IS_TOP_LEVEL})
option(LIBTMUX_BUILD_EXECUTION_TESTS "Build the optional stdexec adapter tests" OFF)
if(LIBTMUX_BUILD_EXECUTION_TESTS AND (NOT LIBTMUX_BUILD_TESTS OR WIN32))
  message(FATAL_ERROR "Execution adapter tests require POSIX LIBTMUX_BUILD_TESTS")
endif()
# Off by default: a build that would reach the network says so and stops,
# rather than silently downloading. Covers the test frameworks and the
# MCP server's JSON parser and the MCP switcher's TOML validator; the library
# itself has no dependencies.
option(LIBTMUX_FETCH_DEPS "Download missing dependencies" OFF)
option(LIBTMUX_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF)
option(LIBTMUX_ENABLE_THREAD_SANITIZER "Enable TSan" OFF)
option(LIBTMUX_ENABLE_CLANG_TIDY "Run clang-tidy" OFF)
option(LIBTMUX_WARNINGS_AS_ERRORS "Treat first-party warnings as errors" OFF)
# Off by default when embedded: a project that adds this one with
# add_subdirectory should not have this package's headers and CMake config
# appear in its own install prefix.
option(LIBTMUX_INSTALL "Generate install rules" ${PROJECT_IS_TOP_LEVEL})
option(LIBTMUX_BUILD_BENCHMARKS "Build the benchmark suite (apps/matrix, benchmarks/)"
       OFF)
# Off, including with tests on, so that what the suite exercises is what a
# consumer links. Fault injection reaches error paths a caller cannot provoke —
# a thread that will not start, an allocation that fails mid-publication — and
# pays for it with process-wide mutable state and entry points that have no
# business in a shipped archive. One lane turns it on and runs the tests that
# need it; every other lane, and every release, builds without it. A test
# asserts the archive is clean whenever it is off.
option(LIBTMUX_ENABLE_FAULT_INJECTION
       "Compile the test-only fault-injection seams into the library" OFF)
option(LIBTMUX_BUILD_EXAMPLES "Build and run the examples"
       ${PROJECT_IS_TOP_LEVEL})
# `libtmux::testing` — the private-tmux-server fixture, installed alongside
# the library so a consumer's own suite can use it instead of reinventing it.
# On with tests or examples on POSIX; separately switchable so an install can
# ship it without building either, or omit it from a distribution package.
if(NOT WIN32 AND (LIBTMUX_BUILD_TESTS OR LIBTMUX_BUILD_EXAMPLES))
  set(LIBTMUX_TESTING_LIBRARY_DEFAULT ON)
else()
  set(LIBTMUX_TESTING_LIBRARY_DEFAULT OFF)
endif()
option(LIBTMUX_BUILD_TESTING_LIBRARY "Build and install libtmux::testing"
       ${LIBTMUX_TESTING_LIBRARY_DEFAULT})
# Off by default: the fuzzer runtime this toolchain ships is built against a
# different standard library from the one the presets select, so the fuzzers
# get their own configuration rather than constraining every other build.
option(LIBTMUX_BUILD_FUZZERS "Build the parser fuzzers" OFF)
# The MCP server is a program, not part of the library, and it is the one
# thing here that needs a JSON parser. Off, because a top-level build of a
# library should not acquire a dependency for a program the builder did not
# ask for — it followed the tests, which follow being top level, so a plain
# `cmake -S . -B build` wanted nlohmann/json and the documented default said
# otherwise. The presets and CI turn it on explicitly.
option(LIBTMUX_BUILD_MCP_SERVER "Build the MCP server program" OFF)
option(LIBTMUX_BUILD_WORKSPACE_CLI "Build the workspace manager program" OFF)
option(LIBTMUX_ENABLE_COVERAGE "Instrument for coverage" OFF)
set(LIBTMUX_CXX_STANDARD "23" CACHE STRING "C++ package standard: 20 or 23")
set_property(CACHE LIBTMUX_CXX_STANDARD PROPERTY STRINGS 20 23)

if(WIN32 AND LIBTMUX_BUILD_WORKSPACE_CLI)
  message(FATAL_ERROR "The workspace CLI currently requires POSIX tmux")
endif()

if(WIN32 AND LIBTMUX_BUILD_TESTING_LIBRARY)
  message(FATAL_ERROR "libtmux::testing requires the POSIX tmux fixture")
endif()
if(WIN32 AND LIBTMUX_BUILD_FUZZERS)
  message(FATAL_ERROR "LIBTMUX_BUILD_FUZZERS is not supported on Windows")
endif()
# A shared build needs every symbol a consumer links to be exported, and the
# Windows preview has no export annotations at all — it would produce a DLL
# with an empty import library and fail at link rather than at configure.
# Refusing here says so while the builder can still act on it.
if(BUILD_SHARED_LIBS AND WIN32)
  message(
    FATAL_ERROR
      "BUILD_SHARED_LIBS is not supported on Windows: the psmux preview "
      "carries no symbol export annotations, so the DLL would export nothing.")
endif()
if(WIN32 AND (LIBTMUX_ENABLE_SANITIZERS OR LIBTMUX_ENABLE_THREAD_SANITIZER OR
              LIBTMUX_ENABLE_COVERAGE))
  message(
    FATAL_ERROR
      "LIBTMUX_ENABLE_SANITIZERS, LIBTMUX_ENABLE_THREAD_SANITIZER, and "
      "LIBTMUX_ENABLE_COVERAGE are not supported on Windows")
endif()
if(LIBTMUX_ENABLE_SANITIZERS AND LIBTMUX_ENABLE_THREAD_SANITIZER)
  message(FATAL_ERROR "ASan/UBSan and TSan require separate build trees")
endif()

include(cmake/ProjectOptions.cmake)

# Before the first add_subdirectory, not inside the branches that need it.
# CTest writes a registration file per directory only for directories added
# after testing is enabled, while the parent's file lists every subdirectory
# regardless — so enabling it later leaves the generated tree referencing a
# file that was never written, and anything walking that tree stops there.
if(LIBTMUX_BUILD_TESTS OR LIBTMUX_BUILD_EXAMPLES OR LIBTMUX_BUILD_FUZZERS)
  enable_testing()
  # Every test runs with no tmux server selected and a private TMUX_TMPDIR; see
  # the file for why that is ctest's environment and not a property per test.
  if(NOT WIN32)
    include(cmake/LibtmuxTestSandbox.cmake)
    libtmux_test_sandbox()
  endif()
endif()

add_subdirectory(src)

# After `src`, which defines the library it links, and before `tests`, which
# links it in turn.
if(NOT WIN32 AND LIBTMUX_BUILD_TESTING_LIBRARY)
  add_subdirectory(src/testing)
  if(LIBTMUX_BUILD_BENCHMARKS)
    add_subdirectory(apps/matrix)
    add_subdirectory(benchmarks)
  endif()
endif()

if(NOT WIN32 AND (LIBTMUX_BUILD_TESTS OR LIBTMUX_BUILD_EXAMPLES) AND
   NOT TARGET libtmux::testing)
  message(
    FATAL_ERROR
      "LIBTMUX_BUILD_TESTS and LIBTMUX_BUILD_EXAMPLES both need "
      "LIBTMUX_BUILD_TESTING_LIBRARY: the suite and every example take their "
      "private tmux server from the fixture the package ships")
endif()

if((LIBTMUX_BUILD_TESTS AND NOT WIN32) OR LIBTMUX_BUILD_WORKSPACE_CLI)
  if(LIBTMUX_BUILD_TESTS AND NOT WIN32)
    include(cmake/GoogleTest.cmake)
    libtmux_resolve_googletest()
    libtmux_add_test_main()
  endif()
  add_subdirectory(examples/workspace)
endif()

if(LIBTMUX_BUILD_WORKSPACE_CLI)
  add_subdirectory(apps/workspace)
endif()

if(LIBTMUX_BUILD_TESTS)
  if(WIN32)
    add_subdirectory(tests/windows)
  else()
    add_subdirectory(tests)
  endif()
endif()

if(LIBTMUX_BUILD_MCP_SERVER OR (NOT WIN32 AND LIBTMUX_BUILD_TESTS))
  add_subdirectory(apps/mcp)
endif()

if(PROJECT_IS_TOP_LEVEL AND LIBTMUX_BUILD_TESTS AND NOT WIN32)
  add_subdirectory(tools/mcp)
endif()

if(LIBTMUX_BUILD_EXAMPLES)
  if(WIN32)
    add_subdirectory(examples/windows)
  else()
    add_subdirectory(examples)
  endif()
endif()

if(NOT WIN32 AND LIBTMUX_BUILD_FUZZERS)
  add_subdirectory(tests/fuzz)
endif()
