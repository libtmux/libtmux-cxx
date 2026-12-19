// EntityId::value() borrows the EntityId's internal SSO buffer, so calling it
// on a temporary EntityId returned by value would dangle at the semicolon.

#include <libtmux/libtmux.hpp>

auto rejected(const libtmux::Pane& pane) { return pane.id().value(); }
