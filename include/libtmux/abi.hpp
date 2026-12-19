#pragma once

// Binary identity.
//
// The C++20 and C++23 builds are not ABI-compatible: every type that carries a
// result differs in layout because the underlying expected differs. Linking
// objects from both produces a program that appears to build and then reads the
// wrong bytes.
//
// An inline namespace whose name encodes the ABI revision and expected choice
// makes incompatibility a link error. Callers still write `libtmux::Server`;
// the namespace is inline in source and decisive in the mangled name.

#include "libtmux/expected.hpp"

#if defined(LIBTMUX_USE_TL_EXPECTED)
#define LIBTMUX_ABI_NAMESPACE v4_cxx20
#else
#define LIBTMUX_ABI_NAMESPACE v4_cxx23
#endif

#if __cplusplus > 202302L && defined(__cpp_deleted_function)
#define LIBTMUX_DELETED(reason) delete (reason)
#else
#define LIBTMUX_DELETED(reason) delete
#endif

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::lifetimebound)
#define LIBTMUX_LIFETIMEBOUND [[clang::lifetimebound]]
#else
#define LIBTMUX_LIFETIMEBOUND
#endif
#else
#define LIBTMUX_LIFETIMEBOUND
#endif

#define LIBTMUX_NAMESPACE_BEGIN                                                        \
  namespace libtmux {                                                                  \
  inline namespace LIBTMUX_ABI_NAMESPACE {

#define LIBTMUX_NAMESPACE_END                                                          \
  }                                                                                    \
  }

#define LIBTMUX_TEST_NAMESPACE_BEGIN                                                   \
  namespace libtmux::test {                                                            \
  inline namespace LIBTMUX_ABI_NAMESPACE {

#define LIBTMUX_TEST_NAMESPACE_END                                                     \
  }                                                                                    \
  }
