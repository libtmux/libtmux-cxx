# Fail when any source or header outside include/libtmux/expected.hpp includes
# <expected> directly, which breaks C++20 builds using tl::expected.
set(roots
    "${SOURCE_ROOT}/include"
    "${SOURCE_ROOT}/src"
    "${SOURCE_ROOT}/tests"
    "${SOURCE_ROOT}/examples"
    "${SOURCE_ROOT}/apps"
    "${SOURCE_ROOT}/tools"
    "${SOURCE_ROOT}/benchmarks")

set(offenders "")
foreach(root IN LISTS roots)
  if(NOT EXISTS "${root}")
    continue()
  endif()
  file(
    GLOB_RECURSE files
    RELATIVE "${SOURCE_ROOT}"
    "${root}/*.hpp"
    "${root}/*.cpp")
  foreach(relative IN LISTS files)
    if(relative STREQUAL "include/libtmux/expected.hpp")
      continue()
    endif()
    file(READ "${SOURCE_ROOT}/${relative}" contents)
    if(contents MATCHES "(^|\n)[ \t]*#[ \t]*include[ \t]*<expected>")
      list(APPEND offenders "${relative}")
    endif()
  endforeach()
endforeach()

if(offenders)
  string(REPLACE ";" "\n  " listed "${offenders}")
  message(
    FATAL_ERROR
      "Direct #include <expected> found outside include/libtmux/expected.hpp:\n"
      "  ${listed}\n"
      "Include \"libtmux/expected.hpp\" instead.")
endif()
