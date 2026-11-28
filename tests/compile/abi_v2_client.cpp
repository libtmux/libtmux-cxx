#include <string_view>

// The declaration from 0.1.0 must keep its original mangled name.
namespace libtmux {
#if defined(LIBTMUX_USE_TL_EXPECTED)
inline namespace v2_cxx20 {
#else
inline namespace v2_cxx23 {
#endif
std::string_view library_version() noexcept;
}
} // namespace libtmux

int main() { return libtmux::library_version().empty(); }
