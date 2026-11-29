// A parsed notification borrows from the notification it read, so parsing a
// temporary would hand back views into something already gone.

#include <libtmux/libtmux.hpp>

#ifdef LIBTMUX_TEST_CONST_NOTIFICATION
const libtmux::Notification made();
#else
libtmux::Notification made();
#endif

auto rejected() { return libtmux::parse(made()); }
