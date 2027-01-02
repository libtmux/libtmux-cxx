add_executable(build_smoke build_smoke_test.cpp)
target_link_libraries(
  build_smoke PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
add_test(NAME build_smoke COMMAND build_smoke)
set_tests_properties(build_smoke PROPERTIES LABELS "contract")

if(LIBTMUX_BUILD_EXECUTION_TESTS)
  include("${PROJECT_SOURCE_DIR}/cmake/Stdexec.cmake")
  libtmux_resolve_stdexec()
  add_executable(libtmux_execution_test execution_test.cpp)
  if(LIBTMUX_ENABLE_FAULT_INJECTION)
    target_include_directories(libtmux_execution_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  endif()
  target_link_libraries(
    libtmux_execution_test PRIVATE libtmux_test_main libtmux_build_options
                                   libtmux::libtmux libtmux::testing STDEXEC::stdexec)
  add_test(NAME libtmux.execution COMMAND libtmux_execution_test)
  set_tests_properties(libtmux.execution PROPERTIES LABELS "real-tmux;execution" TIMEOUT 30)
endif()

# What is left of this suite's own scaffolding once the reusable part has been
# extracted: `libtmux::testing` carries the fixture, and this carries the
# handful of headers that are only meaningful inside this repository —
# descriptor accounting and `/proc` platform guards.
#
# An INTERFACE target now, not a static library. It compiles nothing; it says
# "the exported fixture, plus this directory on the include path", which is
# exactly what every test here needs and nothing a consumer would want.
add_library(libtmux_test_support INTERFACE)
target_include_directories(
  libtmux_test_support INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(
  libtmux_test_support INTERFACE libtmux::testing GTest::gtest)

add_executable(fake_tmux support/fake_tmux.cpp)
target_link_libraries(fake_tmux PRIVATE libtmux_build_options)

# The program the tests copy ahead of the real tmux, or pass as the tmux to run,
# to record a call, answer a probe or make a command fail. Each copy reads its
# settings from a file beside it; see support/tmux_standin.cpp. No shell script
# stands in for tmux.
find_package(Threads REQUIRED)
add_executable(libtmux_tmux_standin support/tmux_standin.cpp)
target_link_libraries(
  libtmux_tmux_standin PRIVATE libtmux_build_options Threads::Threads)

add_executable(
  scoped_tmux_server_test
  scoped_tmux_server_test.cpp
  scoped_tmux_server_failure_test.cpp
  support/process_test.cpp)
target_compile_definitions(
  scoped_tmux_server_test
  PRIVATE LIBTMUX_FAKE_TMUX_PATH="$<TARGET_FILE:fake_tmux>")
# The fixture's own tests reach past its public header into the process
# supervision it is built on — the pidfd reaping, the interposed syscalls
# below. That is a privilege of living in this repository, not part of what
# `libtmux::testing` promises anyone else.
target_include_directories(
  scoped_tmux_server_test PRIVATE "${PROJECT_SOURCE_DIR}/src/testing")
target_link_libraries(
  scoped_tmux_server_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux_test_support
          ${CMAKE_DL_LIBS})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(
    scoped_tmux_server_test
    PRIVATE
      "-Wl,--wrap=read"
      "-Wl,--wrap=syscall"
      "-Wl,--wrap=waitpid"
      "-Wl,--wrap=waitid")
endif()
add_dependencies(scoped_tmux_server_test fake_tmux)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  set_property(
    SOURCE
      scoped_tmux_server_test.cpp
      scoped_tmux_server_failure_test.cpp
      support/process_test.cpp
    APPEND
    PROPERTY COMPILE_OPTIONS -Wno-missing-field-initializers)
endif()

# Discover at test time rather than build time. `gtest_discover_tests` defaults
# to running each test binary during the build to enumerate its cases, which
# makes the build depend on those binaries being runnable right then — and on a
# loaded runner one of them produced an empty listing and failed the build with
# a JSON parse error. Nothing is gained by asking during the build; ctest can
# ask when it is about to run them.
set(CMAKE_GTEST_DISCOVER_TESTS_DISCOVERY_MODE PRE_TEST)

include(GoogleTest)
gtest_discover_tests(
  scoped_tmux_server_test
  TEST_PREFIX "scoped_tmux_server_"
  PROPERTIES LABELS real-tmux TIMEOUT 30)

# CMake 3.28 flattens list-valued gtest_discover_tests properties. Apply the
# complete label list through its documented post-discovery include hook.
set(scoped_tmux_server_properties
    "${CMAKE_CURRENT_BINARY_DIR}/scoped_tmux_server_properties.cmake")
file(
  GENERATE
  OUTPUT "${scoped_tmux_server_properties}"
  CONTENT [=[
foreach(test_name IN LISTS scoped_tmux_server_test_TESTS)
  set_tests_properties(
    "${test_name}" PROPERTIES LABELS "contract;real-tmux" TIMEOUT 30)
endforeach()
]=])
set_property(
  DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
  "${scoped_tmux_server_properties}")

# The harness's own control, on the plain GoogleTest main: the shared one would
# refuse to start in the environment these cases exist to name. See
# cmake/LibtmuxTestSandbox.cmake.
add_executable(libtmux_sandbox_canary_test sandbox_canary_test.cpp)
target_compile_definitions(
  libtmux_sandbox_canary_test
  PRIVATE "LIBTMUX_TEST_SANDBOX_ROOT=\"${LIBTMUX_TEST_SANDBOX_ROOT}\"")
target_link_libraries(
  libtmux_sandbox_canary_test
  PRIVATE GTest::gtest_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_sandbox_canary_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_sandbox_canary_test
  TEST_PREFIX libtmux.sandbox.
  PROPERTIES LABELS contract TIMEOUT 30)

# Each canary case again, in what a tmux pane would hand it: a TMUX naming a
# server and a TMUX_TMPDIR that is not the sandbox. Every case must fail, so a
# canary that stops noticing turns this entry red. The filter names one case,
# and a filter matching none exits 0, which WILL_FAIL also turns red.
foreach(
  case IN
  ITEMS NothingSelectsAServer
        TmuxTmpdirIsTheBuildTreesSandbox
        TheDefaultSocketResolvesUnderTheSandbox
        ADefaultServerCommandCarriesTheSandboxToTmux)
  add_test(
    NAME libtmux.sandbox.unguarded.${case}
    COMMAND
      "${CMAKE_COMMAND}" -E env --unset=LIBTMUX_TEST_SANDBOX
      "TMUX=${PROJECT_BINARY_DIR}/decoy,1,0" "TMUX_TMPDIR=${PROJECT_BINARY_DIR}"
      "$<TARGET_FILE:libtmux_sandbox_canary_test>"
      "--gtest_filter=SandboxCanary.${case}")
  set_tests_properties(
    libtmux.sandbox.unguarded.${case}
    PROPERTIES WILL_FAIL TRUE LABELS contract TIMEOUT 30)
endforeach()

# A pane-like environment handed to a nested ctest, which runs the canary behind
# the hook. In CI nothing selects a server to begin with, so this is the only
# entry that fails when the hook stops clearing the variables.
set(sandbox_nested "${PROJECT_BINARY_DIR}/sandbox-nested")
file(
  GENERATE
  OUTPUT "${sandbox_nested}/CTestTestfile.cmake"
  CONTENT "include(\"${LIBTMUX_TEST_SANDBOX_HOOK}\")
add_test(canary \"$<TARGET_FILE:libtmux_sandbox_canary_test>\"
         \"--gtest_filter=SandboxCanary.*\")
")
add_test(
  NAME libtmux.sandbox.hook.clears-a-pane-environment
  COMMAND
    "${CMAKE_COMMAND}" -E env TMUX=decoy TMUX_PANE=decoy LIBTMUX_SOCKET=decoy
    LIBTMUX_SOCKET_PATH=decoy "TMUX_TMPDIR=${PROJECT_BINARY_DIR}"
    "${CMAKE_CTEST_COMMAND}" --test-dir "${sandbox_nested}" --no-tests=error
    --output-on-failure)
set_tests_properties(
  libtmux.sandbox.hook.clears-a-pane-environment
  PROPERTIES LABELS contract TIMEOUT 60)

# Nested ctests whose one test starts a tmux server in a sandbox of its own,
# passes, and forgets the server, behind the same CTestCustom.cmake the build
# tree has. The run must fail in the post-test command naming the socket, and
# the nested test passing changes nothing about that. Without the hook the
# nested run passes and the first entry of each control fails.
#
#   SOCKET    where the test starts it: empty for tmux's own default socket,
#             otherwise a file directly in the nested sandbox, outside tmux-<uid>
#   WRAPPER   a tmux ahead of the real one: "noop" ignores kill-server and
#             "slow" obeys it a second later
#   EXPECT    what the post-test command must say, as words
#   SURVIVES  the server must still answer afterwards, and a last entry stops it
find_program(sandbox_real_tmux tmux)
if(sandbox_real_tmux)
  execute_process(COMMAND id -u OUTPUT_VARIABLE sandbox_uid
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(sandbox_wrapper "${PROJECT_BINARY_DIR}/sandbox-wrapper")
  # A copy of the stand-in ahead of the real tmux, to make stopping a server
  # fail or lag. LIBTMUX_WRAPPER_MODE, set by each case, chooses which.
  file(MAKE_DIRECTORY "${sandbox_wrapper}")
  file(WRITE "${sandbox_wrapper}/tmux.standin"
       "mode\tkillserver\nreal\t${sandbox_real_tmux}\n")
  add_custom_command(
    OUTPUT "${sandbox_wrapper}/tmux"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:libtmux_tmux_standin>"
            "${sandbox_wrapper}/tmux"
    DEPENDS libtmux_tmux_standin)
  add_custom_target(libtmux_sandbox_wrapper ALL
                    DEPENDS "${sandbox_wrapper}/tmux")

  function(libtmux_sandbox_leak_control name root_name)
    cmake_parse_arguments(PARSE_ARGV 2 control "SURVIVES" "SOCKET;WRAPPER;EXPECT" "")
    set(dir "${PROJECT_BINARY_DIR}/sandbox-leak-${root_name}")
    set(root "${LIBTMUX_TEST_SANDBOX_ROOT}/${root_name}")
    file(MAKE_DIRECTORY "${dir}" "${root}")
    libtmux_test_sandbox_leak_script("${dir}/leaks.cmake" "${root}")
    libtmux_test_sandbox_custom_file("${dir}/CTestCustom.cmake" "${dir}/leaks.cmake")
    if(control_SOCKET)
      set(socket "${root}/${control_SOCKET}")
      set(forget "tmux -f /dev/null -S \"${socket}\" new-session -d -s forgot")
    else()
      set(socket "${root}/tmux-${sandbox_uid}/default")
      set(forget "\"TMUX_TMPDIR=${root}\" tmux -f /dev/null new-session -d -s forgot")
    endif()
    file(WRITE "${dir}/CTestTestfile.cmake"
         "add_test(forgetful \"${CMAKE_COMMAND}\" -E env --unset=TMUX ${forget})\n")

    set(runner "${CMAKE_COMMAND}" -E env)
    if(control_WRAPPER)
      list(APPEND runner "LIBTMUX_WRAPPER_MODE=${control_WRAPPER}" --modify
           "PATH=path_list_prepend:${sandbox_wrapper}")
    endif()
    # The nested run's output wraps long messages, so the words may be split.
    string(REPLACE " " "[ \n]+" expect "${control_EXPECT}")
    set(first libtmux.sandbox.leaks.${name})
    # The nested run must also fail, with ctest's status for a failed custom
    # command, though every test in it passed: this script prints what it was.
    set(nested_quoted "")
    foreach(argument IN ITEMS ${runner} "${CMAKE_CTEST_COMMAND}" --test-dir
                              "${dir}" --no-tests=error)
      string(APPEND nested_quoted " [==[${argument}]==]")
    endforeach()
    file(WRITE "${dir}/run-nested.cmake"
         "execute_process(COMMAND${nested_quoted} RESULT_VARIABLE nested_status)\n"
         "message(\"nested ctest exit status \${nested_status}\")\n")
    add_test(NAME ${first}
             COMMAND "${CMAKE_COMMAND}" -P "${dir}/run-nested.cmake")
    set_tests_properties(
      ${first} PROPERTIES PASS_REGULAR_EXPRESSION
                          "${expect}.*nested ctest exit status 8" LABELS real-tmux
                          TIMEOUT 60)
    set(probe "${CMAKE_COMMAND}" -E env --unset=TMUX tmux -N -S "${socket}")
    if(control_SURVIVES)
      add_test(NAME ${first}.survives COMMAND ${probe} list-sessions)
      add_test(NAME ${first}.cleanup COMMAND ${probe} kill-server)
      set_tests_properties(${first}.survives PROPERTIES DEPENDS ${first}
                                                        LABELS real-tmux TIMEOUT 30)
      set_tests_properties(${first}.cleanup PROPERTIES DEPENDS ${first}.survives
                                                       LABELS real-tmux TIMEOUT 30)
    else()
      add_test(NAME ${first}.stopped COMMAND ${probe} list-sessions)
      set_tests_properties(${first}.stopped PROPERTIES WILL_FAIL TRUE DEPENDS ${first}
                                                       LABELS real-tmux TIMEOUT 30)
    endif()
  endfunction()

  libtmux_sandbox_leak_control(
    default-socket lk-d
    EXPECT "tests left tmux servers running on the sandbox, now stopped: tmux-[0-9]+/default")
  libtmux_sandbox_leak_control(
    custom-socket lk-c SOCKET custom.sock
    EXPECT "tests left tmux servers running on the sandbox, now stopped: custom.sock")
  libtmux_sandbox_leak_control(
    slow-stop lk-w SOCKET custom.sock WRAPPER slow
    EXPECT "tests left tmux servers running on the sandbox, now stopped: custom.sock")
  libtmux_sandbox_leak_control(
    stubborn-server lk-s SOCKET custom.sock WRAPPER noop SURVIVES
    EXPECT
      "tests left tmux servers running on the sandbox that did not stop, so the sandbox is left in place: custom.sock")
endif()

add_executable(libtmux_chain_test chain_test.cpp)
target_link_libraries(
  libtmux_chain_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(libtmux_chain_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_chain_test
  TEST_PREFIX libtmux.chain.
  PROPERTIES LABELS real-tmux TIMEOUT 30)

add_executable(libtmux_compatibility_test compatibility_test.cpp)
target_compile_definitions(
  libtmux_compatibility_test
  PRIVATE
    LIBTMUX_FORMAT_TOKENS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/format-tokens-3.3a.txt"
    LIBTMUX_KEY_NAMES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/key-names-3.3a.txt")
target_link_libraries(
  libtmux_compatibility_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)

add_test(NAME libtmux.compatibility COMMAND libtmux_compatibility_test)
set_tests_properties(libtmux.compatibility PROPERTIES LABELS "libtmux" TIMEOUT 30)

add_executable(libtmux_options_test options_test.cpp)
target_link_libraries(
  libtmux_options_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(libtmux_options_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_options_test
  TEST_PREFIX libtmux.options.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

# Behavior tests, one case per capability, live under integration/.
add_executable(libtmux_session_navigation_test integration/session_navigation_test.cpp)
target_link_libraries(
  libtmux_session_navigation_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_session_navigation_test PRIVATE -fno-sanitize-recover=undefined)

# Registered per case, so each capability has a CTest test of its own.
gtest_discover_tests(
  libtmux_session_navigation_test
  TEST_PREFIX libtmux.session.navigation.
  # One label, not a list. gtest_discover_tests flattens a semicolon list
  # before writing its discovery file, so "libtmux;real-tmux" arrives as two
  # arguments and everything after the first becomes a stray property — the
  # test then answers to neither name. Escaping and bracket arguments do not
  # survive generation either.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_server_options_test integration/server_options_test.cpp)
target_link_libraries(
  libtmux_server_options_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_server_options_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_server_options_test
  TEST_PREFIX libtmux.server.options.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_format_target_test integration/format_and_target_test.cpp)
target_link_libraries(
  libtmux_format_target_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_format_target_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_format_target_test
  TEST_PREFIX libtmux.format.target.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_window_linking_test integration/window_linking_test.cpp)
target_link_libraries(
  libtmux_window_linking_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_window_linking_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_window_linking_test
  TEST_PREFIX libtmux.window.linking.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_snapshot_framing_test integration/snapshot_framing_test.cpp)
target_link_libraries(
  libtmux_snapshot_framing_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_snapshot_framing_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_snapshot_framing_test
  TEST_PREFIX libtmux.snapshot.framing.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_support_commands_test integration/support_commands_test.cpp)
target_include_directories(
  libtmux_support_commands_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_support_commands_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_support_commands_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_support_commands_test
  TEST_PREFIX libtmux.support_commands.
  PROPERTIES LABELS contract TIMEOUT 60)

add_executable(libtmux_support_versions_test integration/support_versions_test.cpp)
target_link_libraries(
  libtmux_support_versions_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_support_versions_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_support_versions_test
  TEST_PREFIX libtmux.support_versions.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_wait_contracts_test integration/wait_contracts_test.cpp)
target_link_libraries(
  libtmux_wait_contracts_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_wait_contracts_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_wait_contracts_test
  TEST_PREFIX libtmux.wait.contracts.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(
  libtmux_support_capabilities_test integration/support_capabilities_test.cpp)
target_include_directories(
  libtmux_support_capabilities_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(
  libtmux_support_capabilities_test
  PRIVATE LIBTMUX_TEST_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
target_link_libraries(
  libtmux_support_capabilities_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_support_capabilities_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_support_capabilities_test
  TEST_PREFIX libtmux.capabilities.
  PROPERTIES TIMEOUT 60)

add_executable(libtmux_optional_features_test integration/optional_features_test.cpp)
target_link_libraries(
  libtmux_optional_features_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_optional_features_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_optional_features_test
  TEST_PREFIX libtmux.optional.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_server_identity_test integration/server_identity_test.cpp)
target_link_libraries(
  libtmux_server_identity_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_server_identity_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_server_identity_test
  TEST_PREFIX libtmux.server.identity.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_socket_default_test integration/socket_default_test.cpp)
target_link_libraries(
  libtmux_socket_default_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_socket_default_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_socket_default_test
  TEST_PREFIX libtmux.socket.default.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_pane_topology_test integration/pane_topology_test.cpp)
target_link_libraries(
  libtmux_pane_topology_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_pane_topology_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_pane_topology_test
  TEST_PREFIX libtmux.pane.topology.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_wait_for_test integration/wait_for_test.cpp)
target_link_libraries(
  libtmux_wait_for_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_wait_for_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_wait_for_test
  TEST_PREFIX libtmux.wait_for.
  PROPERTIES LABELS real-tmux TIMEOUT 90)

add_executable(libtmux_command_test integration/command_test.cpp)
target_link_libraries(
  libtmux_command_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_command_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_command_test
  TEST_PREFIX libtmux.command.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_buffer_test integration/buffer_test.cpp)
target_link_libraries(
  libtmux_buffer_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_buffer_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_buffer_test
  TEST_PREFIX libtmux.buffer.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_environment_test integration/environment_test.cpp)
target_link_libraries(
  libtmux_environment_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_environment_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_environment_test
  TEST_PREFIX libtmux.environment.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_key_binding_test integration/key_binding_test.cpp)
target_link_libraries(
  libtmux_key_binding_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_key_binding_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_key_binding_test
  TEST_PREFIX libtmux.keys.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_scripting_test integration/scripting_test.cpp)
target_link_libraries(
  libtmux_scripting_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_scripting_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_scripting_test
  TEST_PREFIX libtmux.scripting.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_expand_test integration/expand_test.cpp)
target_link_libraries(
  libtmux_expand_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_expand_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_expand_test
  TEST_PREFIX libtmux.expand.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_pane_io_test integration/pane_io_test.cpp)
target_link_libraries(
  libtmux_pane_io_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_pane_io_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_pane_io_test
  TEST_PREFIX libtmux.pane.io.
  PROPERTIES LABELS real-tmux TIMEOUT 90)

add_executable(libtmux_program_test integration/program_test.cpp)
target_link_libraries(
  libtmux_program_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_program_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_program_test
  TEST_PREFIX libtmux.program.
  PROPERTIES LABELS real-tmux TIMEOUT 90)

add_executable(libtmux_window_layout_test integration/window_layout_test.cpp)
target_link_libraries(
  libtmux_window_layout_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_window_layout_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_window_layout_test
  TEST_PREFIX libtmux.window.layout.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_server_sessions_test integration/server_sessions_test.cpp)
target_link_libraries(
  libtmux_server_sessions_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_server_sessions_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_server_sessions_test
  TEST_PREFIX libtmux.server.sessions.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_cardinality_test cardinality_test.cpp)
target_link_libraries(
  libtmux_cardinality_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_cardinality_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_cardinality_test
  TEST_PREFIX libtmux.cardinality.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_legacy_lookup_test legacy_lookup_test.cpp)
target_link_libraries(
  libtmux_legacy_lookup_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_legacy_lookup_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_legacy_lookup_test
  TEST_PREFIX libtmux.legacy.
  PROPERTIES LABELS libtmux TIMEOUT 10)

add_executable(libtmux_relations_test relations_test.cpp)
target_link_libraries(
  libtmux_relations_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_relations_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_relations_test
  TEST_PREFIX libtmux.relations.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

# White-box: this one reaches into the private transport header, which is how
# it can substitute an executor at all. It links no test support because it
# never starts a tmux.
add_executable(libtmux_operation_state_test operation_state_test.cpp)
target_include_directories(
  libtmux_operation_state_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_operation_state_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_operation_state_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_operation_state_test
  TEST_PREFIX libtmux.operation_state.
  PROPERTIES LABELS concurrency TIMEOUT 30)

# TSan defines the same global allocation operators as these tests.
if(NOT LIBTMUX_ENABLE_THREAD_SANITIZER)
  add_executable(libtmux_control_allocation_test control_allocation_test.cpp)
  target_link_libraries(
    libtmux_control_allocation_test PRIVATE libtmux_build_options libtmux::libtmux)
  add_test(
    NAME libtmux.control.NotificationParseDoesNotAllocate
    COMMAND libtmux_control_allocation_test)
  set_tests_properties(libtmux.control.NotificationParseDoesNotAllocate
                       PROPERTIES LABELS control TIMEOUT 5)

  add_executable(libtmux_completion_queue_fault_test completion_queue_fault_test.cpp)
  target_include_directories(
    libtmux_completion_queue_fault_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_completion_queue_fault_test
    PRIVATE libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_completion_queue_fault_test PRIVATE -fno-sanitize-recover=undefined)

  add_test(
    NAME libtmux.completion_queue.EnqueueDoesNotAllocate
    COMMAND libtmux_completion_queue_fault_test enqueue)
  add_test(
    NAME libtmux.completion_queue.InsertionFailureDestroysAfterUnlock
    COMMAND libtmux_completion_queue_fault_test insertion)
  add_test(
    NAME libtmux.completion_queue.PublicationDuringRegistrationRechecks
    COMMAND libtmux_completion_queue_fault_test registration)
  add_test(
    NAME libtmux.completion_queue.AtomicReadyInsertionDispatches
    COMMAND libtmux_completion_queue_fault_test ready)
  set_tests_properties(
    libtmux.completion_queue.EnqueueDoesNotAllocate
    libtmux.completion_queue.InsertionFailureDestroysAfterUnlock
    libtmux.completion_queue.PublicationDuringRegistrationRechecks
    libtmux.completion_queue.AtomicReadyInsertionDispatches
    PROPERTIES LABELS concurrency TIMEOUT 5)
endif()

# POSIX only: the child's signal mask and dispositions are what this proves,
# and Windows starts its children through a different launcher entirely.
if(NOT WIN32)
  add_executable(libtmux_spawn_descriptors_test spawn_descriptors_test.cpp)
  target_include_directories(
    libtmux_spawn_descriptors_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_spawn_descriptors_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_spawn_descriptors_test PRIVATE -fno-sanitize-recover=undefined)
  # The interposer this wraps is compiled only with the seam.
  if(LIBTMUX_ENABLE_FAULT_INJECTION AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(
      libtmux_spawn_descriptors_test PRIVATE "-Wl,--wrap=getrlimit")
  endif()

  gtest_discover_tests(
    libtmux_spawn_descriptors_test
    TEST_PREFIX libtmux.spawn_descriptors.
    PROPERTIES LABELS "libtmux" TIMEOUT 30)

  add_executable(libtmux_spawn_signals_test spawn_signals_test.cpp)
  target_include_directories(
    libtmux_spawn_signals_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_spawn_signals_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_spawn_signals_test PRIVATE -fno-sanitize-recover=undefined)

  gtest_discover_tests(
    libtmux_spawn_signals_test
    TEST_PREFIX libtmux.spawn_signals.
    PROPERTIES LABELS "libtmux" TIMEOUT 30)
endif()

# White-box: the child owner is private, and what it owns — pipes, signals,
# a reap — is not observable through the runner's result.
if(NOT WIN32)
  add_executable(libtmux_posix_child_test posix_child_test.cpp)
  target_include_directories(
    libtmux_posix_child_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_posix_child_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_posix_child_test PRIVATE -fno-sanitize-recover=undefined)

  gtest_discover_tests(
    libtmux_posix_child_test
    TEST_PREFIX libtmux.posix_child.
    PROPERTIES LABELS "libtmux" TIMEOUT 30)
endif()

# The psmux rules are pure string logic, so they are tested wherever this
# builds rather than only where psmux runs.
add_executable(libtmux_psmux_rules_test psmux_rules_test.cpp)
target_include_directories(
  libtmux_psmux_rules_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_psmux_rules_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_psmux_rules_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_psmux_rules_test
  TEST_PREFIX libtmux.psmux_rules.
  PROPERTIES LABELS "libtmux" TIMEOUT 30)

# The asynchronous engine. White-box: it is private, and what it owns —
# threads, pipes, a reap — is not observable through its result alone.
if(NOT WIN32)
  add_executable(libtmux_process_engine_test process_engine_test.cpp)
  target_include_directories(
    libtmux_process_engine_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_process_engine_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_process_engine_test PRIVATE -fno-sanitize-recover=undefined)

  gtest_discover_tests(
    libtmux_process_engine_test
    TEST_PREFIX libtmux.process_engine.
    PROPERTIES LABELS "concurrency" TIMEOUT 60)

  # `--wrap` binds at the link of this executable, so it redirects only calls
  # the linker still has to resolve. A shared libtmux has already bound its own
  # `posix_spawnp` internally, and the wrappers below then intercept nothing —
  # every one of these cases reports the success it was asked to fail. Building
  # them against a shared library would produce eleven confident, meaningless
  # passes, so the whole group is skipped there instead.
  if(NOT BUILD_SHARED_LIBS)
  add_executable(
    libtmux_process_engine_failure_test process_engine_failure_test.cpp)
  target_include_directories(
    libtmux_process_engine_failure_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(
    libtmux_process_engine_failure_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
  target_compile_options(
    libtmux_process_engine_failure_test PRIVATE -fno-sanitize-recover=undefined)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(
      libtmux_process_engine_failure_test
      PRIVATE
        "-Wl,--wrap=kill"
        "-Wl,--wrap=poll"
        "-Wl,--wrap=posix_spawn_file_actions_destroy"
        "-Wl,--wrap=posix_spawnp"
        "-Wl,--wrap=posix_spawnattr_destroy"
        "-Wl,--wrap=read"
        "-Wl,--wrap=waitpid"
        "-Wl,--wrap=write")
  endif()

  gtest_discover_tests(
    libtmux_process_engine_failure_test
    TEST_PREFIX libtmux.process_engine_failure.
    PROPERTIES LABELS "concurrency" TIMEOUT 60)
  endif()
endif()

add_executable(libtmux_backend_seam_test backend_seam_test.cpp)
target_include_directories(
  libtmux_backend_seam_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_backend_seam_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_backend_seam_test PRIVATE -fno-sanitize-recover=undefined)

add_test(NAME libtmux.backend_seam COMMAND libtmux_backend_seam_test)
set_tests_properties(
  libtmux.backend_seam PROPERTIES LABELS "libtmux" TIMEOUT 30)

# Portable coverage for the two-worker Windows command topology. The runner is
# private and controlled, so launch establishment can be paused without tmux.
add_executable(libtmux_command_engine_order_test command_engine_order_test.cpp)
target_include_directories(
  libtmux_command_engine_order_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_command_engine_order_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_command_engine_order_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_command_engine_order_test
  TEST_PREFIX libtmux.command_engine.
  PROPERTIES LABELS "concurrency" TIMEOUT 30)

add_executable(libtmux_process_validation_test process_validation_test.cpp)
target_include_directories(
  libtmux_process_validation_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_process_validation_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_process_validation_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_process_validation_test
  TEST_PREFIX libtmux.process_validation.
  PROPERTIES LABELS "libtmux" TIMEOUT 30)

add_executable(command_engine_exit_probe command_engine_exit_probe.cpp)
target_include_directories(
  command_engine_exit_probe PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  command_engine_exit_probe PRIVATE libtmux_build_options libtmux::libtmux)
add_test(
  NAME libtmux.command_engine.custom_backend_rejected
  COMMAND command_engine_exit_probe)
set_tests_properties(
  libtmux.command_engine.custom_backend_rejected
  PROPERTIES LABELS "concurrency" TIMEOUT 3)

add_executable(libtmux_client_test integration/client_test.cpp)
target_link_libraries(
  libtmux_client_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(libtmux_client_test PRIVATE -fno-sanitize-recover=undefined)

# Per case, so each capability has a CTest test of its own.
gtest_discover_tests(
  libtmux_client_test
  TEST_PREFIX libtmux.client.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_value_semantics_test value_semantics_test.cpp)
target_include_directories(
  libtmux_value_semantics_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
  libtmux_value_semantics_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_value_semantics_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_value_semantics_test
  TEST_PREFIX libtmux.value_semantics.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_entity_test entity_test.cpp)
target_link_libraries(
  libtmux_entity_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(libtmux_entity_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_entity_test
  TEST_PREFIX libtmux.entity.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_control_test control_test.cpp)
target_link_libraries(
  libtmux_control_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_control_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_control_test
  TEST_PREFIX libtmux.control.
  PROPERTIES LABELS real-tmux TIMEOUT 30)

add_executable(libtmux_server_contract_test server_contract_test.cpp)
target_link_libraries(
  libtmux_server_contract_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_include_directories(
  libtmux_server_contract_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(
  libtmux_server_contract_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_server_contract_test
  TEST_PREFIX libtmux.server_contract.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

# The control-mode contract, moved off the prototype it was written against and
# onto the library that now ships the same connection.
#
# The prototype pinned one exact tmux binary, which is right for frozen bakeoff
# evidence and wrong here: the library supports a range, so this resolves tmux
# and records which binary ran.
find_program(LIBTMUX_TEST_TMUX NAMES tmux REQUIRED NO_CACHE)
file(SHA256 "${LIBTMUX_TEST_TMUX}" LIBTMUX_TEST_TMUX_SHA256)
execute_process(
  COMMAND "${LIBTMUX_TEST_TMUX}" -V
  RESULT_VARIABLE LIBTMUX_TEST_TMUX_RESULT
  OUTPUT_VARIABLE LIBTMUX_TEST_TMUX_VERSION
  OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT LIBTMUX_TEST_TMUX_RESULT EQUAL 0)
  message(FATAL_ERROR "tmux -V failed for ${LIBTMUX_TEST_TMUX}")
endif()
# Whether this tmux is one the library supports is not decided here: a pattern
# in this file would be a second copy of the version grammar. The control suite
# reads the tmux it was built against with `parse_version` and `is_supported`
# when it starts, and refuses to run on one it cannot read, one below the floor,
# or one that differs from the tmux PATH names when the suite runs.

# The version is no longer stamped into the support library from here.
# `libtmux::testing` asks the binary it is about to spawn, at runtime, which
# is both more honest — a configure-time answer can name a different tmux than
# the one that runs — and the thing that made the fixture installable at all.

foreach(control_case parser integration)
  add_executable(
    libtmux_control_${control_case}_test control_${control_case}_test.cpp)
  target_link_libraries(
    libtmux_control_${control_case}_test
    PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
            libtmux_test_support)
  target_compile_definitions(
    libtmux_control_${control_case}_test
    PRIVATE LIBTMUX_CONTROL_TMUX_PATH="${LIBTMUX_TEST_TMUX}"
            LIBTMUX_CONTROL_TMUX_SHA256="${LIBTMUX_TEST_TMUX_SHA256}")
  target_compile_options(
    libtmux_control_${control_case}_test PRIVATE -fno-sanitize-recover=undefined)
endforeach()
target_include_directories(
  libtmux_control_integration_test PRIVATE "${PROJECT_SOURCE_DIR}/src")

include(GoogleTest)
gtest_discover_tests(
  libtmux_control_parser_test
  TEST_PREFIX libtmux.control.parser.
  PROPERTIES LABELS control TIMEOUT 30)
gtest_discover_tests(
  libtmux_control_integration_test
  TEST_PREFIX libtmux.control.integration.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

add_executable(libtmux_lowering_test lowering_test.cpp)
target_link_libraries(
  libtmux_lowering_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(
  libtmux_lowering_test PRIVATE -fno-sanitize-recover=undefined)

add_test(NAME libtmux.lowering COMMAND libtmux_lowering_test)
set_tests_properties(libtmux.lowering PROPERTIES LABELS "libtmux" TIMEOUT 10)

add_executable(libtmux_schema_test lowering_structure_test.cpp)
target_link_libraries(
  libtmux_schema_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux)
target_compile_options(libtmux_schema_test PRIVATE -fno-sanitize-recover=undefined)

# Named for what it checks. Conformance to the published schema is
# `schema.conformance`, which validates emitted documents against the file.
add_test(NAME libtmux.lowering.structure COMMAND libtmux_schema_test)
set_tests_properties(
  libtmux.lowering.structure PROPERTIES LABELS "libtmux" TIMEOUT 10)

# Compile-time contracts.
#
# Each probe below must fail to compile. CTest runs the build of a target that
# is excluded from the default build and requires it to fail, so a contract
# that quietly starts compiling is a test failure rather than silence. The
# positive control builds normally: without it, a typo in an include would make
# every probe "pass".
# An object library, not an executable: these probes are about compiling, and
# a main would only be there to satisfy the linker.
add_library(libtmux_compile_valid_uses OBJECT compile/valid_uses.cpp)
target_link_libraries(
  libtmux_compile_valid_uses PRIVATE libtmux_build_options libtmux::libtmux)

foreach(
  probe
  flag_field_has_no_string_operations
  numeric_field_has_no_string_operations
  flag_field_rejects_a_pointer_operand
  number_field_rejects_a_fractional_operand
  number_field_rejects_a_character_operand
  number_field_rejects_a_wide_unsigned_operand
  number_field_rejects_a_bool_operand
  string_field_has_no_ordering
  cardinality_refuses_a_temporary
  cardinality_refuses_a_produced_element
  capture_lines_refuses_a_temporary
  parse_refuses_a_temporary
  parse_refuses_a_const_temporary
  relation_join_refuses_a_temporary
  parent_join_refuses_a_temporary
  parent_join_refuses_a_produced_element
  entity_ids_do_not_mix
  entity_id_value_refuses_a_temporary
  session_name_refuses_a_temporary
  window_layout_refuses_a_temporary
  window_session_name_refuses_a_temporary
  pane_command_refuses_a_temporary
  pane_session_name_refuses_a_temporary
  row_connection_identity_refuses_a_temporary
  client_tty_refuses_a_temporary
  buffer_name_refuses_a_temporary
  command_name_refuses_a_temporary
  server_socket_path_refuses_a_temporary
  server_guard_refuses_a_temporary
  server_snapshot_refuses_a_temporary
  attach_argv_refuses_a_temporary
  server_session_rejects_pane_id
  server_session_rejects_window_id
  server_window_rejects_pane_id
  server_pane_rejects_session_id
  server_control_rejects_window_id
  server_control_with_options_rejects_window_id
  server_over_control_rejects_window_id
  server_wait_for_text_rejects_window_id
  filter_session_id_rejects_window_id
  filter_pane_id_rejects_window_id
  filter_window_session_id_rejects_pane_id
  children_join_rejects_wrong_id_kind
  parent_join_rejects_wrong_id_kind
  chain_new_window_rejects_pane_id
  chain_send_text_rejects_window_id
  chain_send_line_rejects_session_id
  no_implicit_submit)
  set(probe_source "${probe}")
  set(probe_definition "")
  if(probe STREQUAL "parse_refuses_a_const_temporary")
    set(probe_source parse_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_CONST_NOTIFICATION)
  elseif(probe STREQUAL "parent_join_refuses_a_temporary")
    set(probe_source relation_join_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_PARENT_JOIN)
  elseif(probe STREQUAL "parent_join_refuses_a_produced_element")
    set(probe_source relation_join_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_PARENT_PRODUCED)
  elseif(probe STREQUAL "session_name_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
  elseif(probe STREQUAL "window_layout_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_WINDOW_LAYOUT)
  elseif(probe STREQUAL "window_session_name_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_WINDOW_SESSION_NAME)
  elseif(probe STREQUAL "pane_command_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_PANE_COMMAND)
  elseif(probe STREQUAL "pane_session_name_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_PANE_SESSION_NAME)
  elseif(probe STREQUAL "row_connection_identity_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_ROW_CONNECTION_IDENTITY)
  elseif(probe STREQUAL "client_tty_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_CLIENT_TTY)
  elseif(probe STREQUAL "buffer_name_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_BUFFER_NAME)
  elseif(probe STREQUAL "command_name_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_COMMAND_NAME)
  elseif(probe STREQUAL "server_socket_path_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_SERVER_SOCKET_PATH)
  elseif(probe STREQUAL "server_guard_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_SERVER_GUARD)
  elseif(probe STREQUAL "server_snapshot_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_SERVER_SNAPSHOT)
  elseif(probe STREQUAL "attach_argv_refuses_a_temporary")
    set(probe_source entity_view_refuses_a_temporary)
    set(probe_definition LIBTMUX_TEST_ATTACH_ARGV)
  elseif(probe STREQUAL "server_session_rejects_pane_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
  elseif(probe STREQUAL "server_session_rejects_window_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_ID_IN_SESSION)
  elseif(probe STREQUAL "server_window_rejects_pane_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_PANE_ID_IN_WINDOW)
  elseif(probe STREQUAL "server_pane_rejects_session_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_SESSION_ID_IN_PANE)
  elseif(probe STREQUAL "server_control_rejects_window_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_ID_IN_CONTROL)
  elseif(probe STREQUAL "server_control_with_options_rejects_window_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_ID_IN_CONTROL_WITH_OPTIONS)
  elseif(probe STREQUAL "server_over_control_rejects_window_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_ID_IN_OVER_CONTROL)
  elseif(probe STREQUAL "server_wait_for_text_rejects_window_id")
    set(probe_source server_lookup_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_ID_IN_WAIT_FOR_TEXT)
  elseif(probe STREQUAL "filter_session_id_rejects_window_id")
    set(probe_source filter_rejects_wrong_id_kind)
  elseif(probe STREQUAL "filter_pane_id_rejects_window_id")
    set(probe_source filter_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_PANE_ID_EQ_WINDOW_ID)
  elseif(probe STREQUAL "filter_window_session_id_rejects_pane_id")
    set(probe_source filter_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_WINDOW_SESSION_ID_NE_PANE_ID)
  elseif(probe STREQUAL "children_join_rejects_wrong_id_kind")
    set(probe_source relation_join_rejects_wrong_id_kind)
  elseif(probe STREQUAL "parent_join_rejects_wrong_id_kind")
    set(probe_source relation_join_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_PARENT_WRONG_ID_KIND)
  elseif(probe STREQUAL "chain_new_window_rejects_pane_id")
    set(probe_source chain_rejects_wrong_id_kind)
  elseif(probe STREQUAL "chain_send_text_rejects_window_id")
    set(probe_source chain_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_CHAIN_SEND_TEXT_WINDOW_ID)
  elseif(probe STREQUAL "chain_send_line_rejects_session_id")
    set(probe_source chain_rejects_wrong_id_kind)
    set(probe_definition LIBTMUX_TEST_CHAIN_SEND_LINE_SESSION_ID)
  endif()
  add_library(libtmux_compile_${probe} OBJECT EXCLUDE_FROM_ALL
              compile/${probe_source}.cpp)
  target_compile_definitions(libtmux_compile_${probe} PRIVATE ${probe_definition})
  target_link_libraries(
    libtmux_compile_${probe} PRIVATE libtmux_build_options libtmux::libtmux)

  add_test(
    NAME libtmux.compile.${probe}
    COMMAND
      "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target
      libtmux_compile_${probe} --config $<CONFIG>)
  set_tests_properties(
    libtmux.compile.${probe}
    PROPERTIES
      WILL_FAIL TRUE
      LABELS "libtmux;compile"
      TIMEOUT 120
      # These drive the build system, so they cannot share it with a
      # parallel CTest run.
      RESOURCE_LOCK build_tree)
endforeach()

# The 0.1.0 declaration must compile, then fail at the link to this library.
add_executable(libtmux_abi_v2_client EXCLUDE_FROM_ALL compile/abi_v2_client.cpp)
target_link_libraries(
  libtmux_abi_v2_client PRIVATE libtmux_build_options libtmux::libtmux)
add_test(
  NAME libtmux.link.rejects_v2_client
  COMMAND
    "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target
    libtmux_abi_v2_client --config $<CONFIG>)
set_tests_properties(
  libtmux.link.rejects_v2_client
  PROPERTIES
    PASS_REGULAR_EXPRESSION "libtmux::v2_cxx${LIBTMUX_CXX_STANDARD}::library_version\\("
    LABELS "libtmux;package"
    RESOURCE_LOCK build_tree
    TIMEOUT 120)

# The 0.1.x declaration must compile, then fail at the link to this library.
add_executable(libtmux_abi_v3_client EXCLUDE_FROM_ALL compile/abi_v3_client.cpp)
target_link_libraries(
  libtmux_abi_v3_client PRIVATE libtmux_build_options libtmux::libtmux)
add_test(
  NAME libtmux.link.rejects_v3_client
  COMMAND
    "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target
    libtmux_abi_v3_client --config $<CONFIG>)
set_tests_properties(
  libtmux.link.rejects_v3_client
  PROPERTIES
    PASS_REGULAR_EXPRESSION "libtmux::v3_cxx${LIBTMUX_CXX_STANDARD}::library_version\\("
    LABELS "libtmux;package"
    RESOURCE_LOCK build_tree
    TIMEOUT 120)

# What ships carries no way to break itself.
#
# The fault-injection seams are entry points and process-wide mutable state
# that exist for this suite alone, so a build without
# `LIBTMUX_ENABLE_FAULT_INJECTION` must not contain them — and because that is
# the default, this runs in every ordinary lane against the very archive a
# consumer would link. `nm` is POSIX; a toolchain without it is not asserted
# about rather than silently passing.
if(NOT LIBTMUX_ENABLE_FAULT_INJECTION AND NOT WIN32)
  find_program(LIBTMUX_NM NAMES nm)
  if(LIBTMUX_NM)
    add_test(
      NAME libtmux.archive.carries_no_test_seams
      COMMAND
        "${CMAKE_COMMAND}" "-DNM=${LIBTMUX_NM}"
        "-DARCHIVE=$<TARGET_FILE:libtmux>" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/archive_symbols.cmake")
    set_tests_properties(
      libtmux.archive.carries_no_test_seams
      PROPERTIES LABELS "libtmux;package" TIMEOUT 60)
  endif()
endif()

add_test(
  NAME libtmux.source.no_direct_expected_include
  COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}" -P
          "${CMAKE_CURRENT_SOURCE_DIR}/check_expected_includes.cmake")
set_tests_properties(
  libtmux.source.no_direct_expected_include
  PROPERTIES LABELS "contract" TIMEOUT 30)

# Deliberately no `src/` on the include path: the point of this suite is that a
# consumer can supply a transport through the installed headers alone.
add_executable(libtmux_executor_seam_test executor_seam_test.cpp)
target_link_libraries(
  libtmux_executor_seam_test
  PRIVATE libtmux_test_main libtmux_build_options libtmux::libtmux
          libtmux_test_support)
target_compile_options(
  libtmux_executor_seam_test PRIVATE -fno-sanitize-recover=undefined)

gtest_discover_tests(
  libtmux_executor_seam_test
  TEST_PREFIX libtmux.executor.
  PROPERTIES LABELS real-tmux TIMEOUT 60)

# Every test that writes a stand-in for tmux copies the helper, so each is built
# after it and told where it is.
foreach(
  standin_test IN
  ITEMS libtmux_sandbox_canary_test
        libtmux_support_versions_test
        libtmux_socket_default_test
        libtmux_control_integration_test
        libtmux_server_contract_test
        libtmux_executor_seam_test
        libtmux_program_test)
  if(TARGET ${standin_test})
    target_compile_definitions(
      ${standin_test}
      PRIVATE LIBTMUX_TMUX_STANDIN_PATH="$<TARGET_FILE:libtmux_tmux_standin>")
    add_dependencies(${standin_test} libtmux_tmux_standin)
  endif()
endforeach()

# The tl::expected API check in cmake/TlExpected.cmake must answer for the copy
# it is given now, not the one a build directory saw before. The script
# configures one build directory twice against two fake packages. It compiles
# two one-line programs, so it is fast, and it needs no network and no tmux.
add_test(
  NAME libtmux.cmake.tl_expected_api_check_is_not_cached
  COMMAND
    "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tl_expected_stale_cache"
    "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/tl_expected_stale_cache.cmake")
set_tests_properties(
  libtmux.cmake.tl_expected_api_check_is_not_cached PROPERTIES LABELS "libtmux;cmake"
                                                                 TIMEOUT 120)

# The same script against the module with its `unset` removed must fail, or the
# test above could not tell a stale cache from a fresh one. It passes only when
# the script prints the STALE_CACHE_REUSED message: any other failure (a
# missing compiler, a configure error) does not match, so it cannot pass for the
# wrong reason. The regular expression replaces the exit status, so there is no
# WILL_FAIL here.
add_test(
  NAME libtmux.cmake.tl_expected_api_check_is_not_cached.detects_a_stale_cache
  COMMAND
    "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tl_expected_stale_cache_mutated"
    "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}" -DDROP_UNSET=ON -P
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/tl_expected_stale_cache.cmake")
set_tests_properties(
  libtmux.cmake.tl_expected_api_check_is_not_cached.detects_a_stale_cache
  PROPERTIES LABELS "libtmux;cmake" TIMEOUT 120 PASS_REGULAR_EXPRESSION
             "STALE_CACHE_REUSED")
