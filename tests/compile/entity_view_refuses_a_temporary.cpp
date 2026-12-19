// View-returning accessors borrow storage owned by the entity or server, so
// calling them on a temporary returns a dangling view at the semicolon.

#include <libtmux/libtmux.hpp>

libtmux::Session make_session();
libtmux::Window make_window();
libtmux::Pane make_pane();
libtmux::Client make_client();
libtmux::Buffer make_buffer();
libtmux::Command make_command();
libtmux::Server make_server();
libtmux::ServerGuard make_guard();
libtmux::ServerSnapshot make_snapshot();
libtmux::AttachCommand make_attach();

auto rejected() {
#if defined(LIBTMUX_TEST_WINDOW_LAYOUT)
  return make_window().layout();
#elif defined(LIBTMUX_TEST_WINDOW_SESSION_NAME)
  return make_window().session_name();
#elif defined(LIBTMUX_TEST_PANE_COMMAND)
  return make_pane().command();
#elif defined(LIBTMUX_TEST_PANE_SESSION_NAME)
  return make_pane().session_name();
#elif defined(LIBTMUX_TEST_ROW_CONNECTION_IDENTITY)
  return make_session().connection_identity();
#elif defined(LIBTMUX_TEST_CLIENT_TTY)
  return make_client().tty();
#elif defined(LIBTMUX_TEST_BUFFER_NAME)
  return make_buffer().name();
#elif defined(LIBTMUX_TEST_COMMAND_NAME)
  return make_command().name();
#elif defined(LIBTMUX_TEST_SERVER_SOCKET_PATH)
  return make_server().socket_path();
#elif defined(LIBTMUX_TEST_SERVER_GUARD)
  return make_guard().server();
#elif defined(LIBTMUX_TEST_SERVER_SNAPSHOT)
  return make_snapshot().sessions();
#elif defined(LIBTMUX_TEST_ATTACH_ARGV)
  return make_attach().argv();
#else
  return make_session().name();
#endif
}
