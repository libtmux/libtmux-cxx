// Typed relation joins refuse mismatched EntityId kinds.

#include <vector>

#include <libtmux/libtmux.hpp>

void rejected(const std::vector<libtmux::Window>& windows,
              const std::vector<libtmux::Pane>& panes) {
#if defined(LIBTMUX_TEST_PARENT_WRONG_ID_KIND)
  (void)libtmux::parent_of(windows, libtmux::pane::session_id, libtmux::window::id);
#else
  (void)libtmux::children_of(windows, libtmux::window::session_id, libtmux::window::id);
  (void)panes;
#endif
}
