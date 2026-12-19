// Typed Chain overloads refuse EntityIds of another kind.

#include <libtmux/libtmux.hpp>

void rejected(const libtmux::SessionId& session_id, const libtmux::WindowId& window_id,
              const libtmux::PaneId& pane_id) {
  libtmux::Chain chain;
#if defined(LIBTMUX_TEST_CHAIN_SEND_TEXT_WINDOW_ID)
  chain.send_text(window_id, "hi");
#elif defined(LIBTMUX_TEST_CHAIN_SEND_LINE_SESSION_ID)
  chain.send_line(session_id, "echo hi");
#else
  chain.new_window(pane_id, "bad");
#endif
}
