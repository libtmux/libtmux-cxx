include(FetchContent)

# Link an installed tl::expected target, or return the header directories to
# build and install when C++20 uses the fetched fallback. Upstream v1.1.0
# declares version 1.0.0, so probe its API instead of its package version.
function(libtmux_resolve_tl_expected out_found out_include_dir out_install_dir)
  set(${out_found} FALSE PARENT_SCOPE)
  set(${out_include_dir} "" PARENT_SCOPE)
  set(${out_install_dir} "" PARENT_SCOPE)

  find_package(tl-expected CONFIG QUIET)
  if(TARGET tl::expected)
    include(CheckCXXSourceCompiles)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_REQUIRED_LIBRARIES tl::expected)
    # The cache would otherwise keep the answer for a copy that has since been
    # replaced.
    unset(LIBTMUX_TL_EXPECTED_HAS_API CACHE)
    check_cxx_source_compiles(
      "#include <tl/expected.hpp>
       int main() {
         tl::expected<int, int> value{1};
         auto chained = value
             .and_then([](int v) { return tl::expected<int, int>{v + 1}; })
             .transform([](int v) { return v + 1; });
         return chained.value() == 3 ? 0 : 1;
       }"
      LIBTMUX_TL_EXPECTED_HAS_API)
    if(LIBTMUX_TL_EXPECTED_HAS_API)
      # Found on the system, so it is already installed and must not be
      # installed again under this prefix.
      set(${out_found} TRUE PARENT_SCOPE)
      return()
    endif()
    message(STATUS
      "tl-expected ${tl-expected_VERSION} was found but lacks and_then or "
      "transform, which libtmux needs; it comes with v1.1.0")
  endif()

  if(NOT LIBTMUX_FETCH_DEPS)
    message(FATAL_ERROR
      "tl::expected 1.1.0 or newer is required to build with LIBTMUX_CXX_STANDARD=20; "
      "install it, or set LIBTMUX_FETCH_DEPS=ON to use the pinned fallback, "
      "or build with the C++23 default which needs no dependency at all")
  endif()

  FetchContent_Declare(
    tl_expected
    URL https://github.com/TartanLlama/expected/archive/refs/tags/v1.1.0.tar.gz
    URL_HASH
      SHA256=1db357f46dd2b24447156aaf970c4c40a793ef12a8a9c2ad9e096d9801368df6
    SOURCE_SUBDIR _libtmux_header_only)
  # A nonexistent source subdirectory populates the headers without importing
  # the dependency's unconditional package-install rules.
  FetchContent_MakeAvailable(tl_expected)
  set(${out_include_dir} "${tl_expected_SOURCE_DIR}/include" PARENT_SCOPE)
  set(${out_install_dir} "${tl_expected_SOURCE_DIR}/include/tl" PARENT_SCOPE)
endfunction()
