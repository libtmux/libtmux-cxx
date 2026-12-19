// Typed Server lookup and control methods refuse EntityIds of another kind.

#include <libtmux/libtmux.hpp>

void rejected(const libtmux::Server& server, const libtmux::SessionId& session_id,
              const libtmux::WindowId& window_id, const libtmux::PaneId& pane_id) {
#if defined(LIBTMUX_TEST_WINDOW_ID_IN_SESSION)
  (void)server.session(window_id);
#elif defined(LIBTMUX_TEST_PANE_ID_IN_WINDOW)
  (void)server.window(pane_id);
#elif defined(LIBTMUX_TEST_SESSION_ID_IN_PANE)
  (void)server.pane(session_id);
#elif defined(LIBTMUX_TEST_WINDOW_ID_IN_CONTROL)
  (void)server.control(window_id);
#elif defined(LIBTMUX_TEST_WINDOW_ID_IN_CONTROL_WITH_OPTIONS)
  (void)server.control_with_options(window_id, {});
#elif defined(LIBTMUX_TEST_WINDOW_ID_IN_OVER_CONTROL)
  (void)server.over_control(window_id);
#elif defined(LIBTMUX_TEST_WINDOW_ID_IN_WAIT_FOR_TEXT)
  (void)server.wait_for_text(window_id, "ready");
#else
  (void)server.session(pane_id);
#endif
}
