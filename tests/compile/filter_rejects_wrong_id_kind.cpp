// IdFieldHandle comparisons refuse EntityIds of another kind.

#include <libtmux/libtmux.hpp>

void rejected(const libtmux::SessionId& session_id, const libtmux::WindowId& window_id,
              const libtmux::PaneId& pane_id) {
#if defined(LIBTMUX_TEST_PANE_ID_EQ_WINDOW_ID)
  (void)(libtmux::pane::id == window_id);
#elif defined(LIBTMUX_TEST_WINDOW_SESSION_ID_NE_PANE_ID)
  (void)(libtmux::window::session_id != pane_id);
#else
  (void)(libtmux::session::id == window_id);
  (void)session_id;
#endif
}
