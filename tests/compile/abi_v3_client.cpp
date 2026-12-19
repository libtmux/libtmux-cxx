#include <string_view>

// The declaration from 0.1.x must keep its original mangled name and fail to
// link against the v4 library.
namespace libtmux {
#if defined(LIBTMUX_USE_TL_EXPECTED)
inline namespace v3_cxx20 {
#else
inline namespace v3_cxx23 {
#endif
std::string_view library_version() noexcept;
}
} // namespace libtmux

int main() { return libtmux::library_version().empty(); }
