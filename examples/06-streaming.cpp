// Watching tmux instead of asking it: one held-open connection, events as they
// happen, and pane output as it is printed.
//
// The rest of the library runs a tmux command and reads the answer. This is the
// other half — a control connection stays open, tmux says what changed, and a
// program reacts. Nothing here polls.

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

#include <poll.h>

#include <libtmux/libtmux.hpp>

#include "scratch_server.hpp"

namespace {

using namespace std::chrono_literals;

std::string as_text(std::span<const std::byte> bytes) {
  return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Printable, so a pane's control characters do not scribble on this program's
// own output.
std::string readable(std::string_view text) {
  std::string out;
  for (const char character : text) {
    out += (character >= ' ' && character != '\177') ? character : '.';
  }
  return out;
}

} // namespace

int main() {
  const example::ScratchServer scratch =
      example::ScratchServer::open_or_borrow_arena("cpp-streaming");
  const libtmux::Server& server = scratch.get();

  // Its own session, by name: on a borrowed server, `server.panes()->at(0)`
  // would be whichever pane the supervisor made, and this must not type into
  // a terminal it does not own.
  const auto session = server.new_session({.name = "streaming"});
  if (!session.has_value()) {
    std::fprintf(stderr, "%s\n", session.error().diagnostic.c_str());
    return 1;
  }
  const auto panes = session->panes();
  if (!panes.has_value() || panes->empty()) {
    std::fprintf(stderr, "%s\n",
                 panes.has_value() ? "the new session has no panes"
                                   : panes.error().diagnostic.c_str());
    return 1;
  }
  const std::string pane{panes->at(0).id().value()};

  // `pane_output` is decided here and cannot be changed later, because tmux
  // decides it here: a control client that starts without output cannot be
  // asked for it afterwards. `docs/design/pane-output-streaming.md` measures
  // that, and what tmux does to a reader who falls behind.
  // Control mode needs tmux 3.7: earlier servers can crash when a client
  // attaches and leaves early, so the library refuses to attach to them.
  if (const auto version = server.tmux_version();
      version.has_value() && *version < libtmux::Version{.major = 3, .minor = 7}) {
    std::printf("streaming needs tmux 3.7 or newer\n");
    return 0;
  }
  auto connected = server.control_with_options("streaming", {.pane_output = true});
  if (!connected.has_value()) {
    std::fprintf(stderr, "%s\n", connected.error().message.c_str());
    return 1;
  }
  auto connection = std::move(*connected);

  // Make something happen: a new window, and a line printed in the first pane.
  libtmux::ControlRequest request;
  request.group.push_back({{"new-window", "-d", "-n", "watched"}});
  request.group.push_back({{"send-keys", "-t", pane, "echo hello-from-tmux", "Enter"}});
  const auto ran =
      connection.execute(std::move(request), std::chrono::steady_clock::now() + 5s);
  if (ran.connection_error.has_value()) {
    std::fprintf(stderr, "%s\n", ran.connection_error->message.c_str());
    return 1;
  }

  // Wait for tmux to say so, rather than asking repeatedly. One loop: the
  // range waits, ends at its deadline, and hands back each answer read for
  // what it is — a kind, the ids it names, and for pane output the bytes,
  // already unescaped.
  bool saw_window = false;
  bool saw_output = false;
  for (const auto& event : connection.events(std::chrono::steady_clock::now() + 10s)) {
    switch (event.kind) {
    case libtmux::NotificationKind::window_add:
      std::printf("window added: %s\n", std::string{event.window}.c_str());
      saw_window = true;
      break;
    case libtmux::NotificationKind::output:
      if (as_text(event.payload).find("hello-from-tmux") != std::string::npos) {
        std::printf("output from %s: %s\n", std::string{event.pane}.c_str(),
                    readable(as_text(event.payload)).c_str());
        saw_output = true;
      }
      break;
    case libtmux::NotificationKind::paused:
      // The only report that output was dropped, and it names the pane.
      std::printf("paused, output lost for %s\n", std::string{event.pane}.c_str());
      break;
    default:
      break;
    }
    if (saw_window && saw_output) {
      break;
    }
  }

  if (!saw_window || !saw_output) {
    std::fprintf(stderr, "tmux never reported what it was asked to do\n");
    return 1;
  }

  // The same stream, from a program that owns its own event loop. `events`
  // and `wait_for_notifications` block; this does not. The descriptor is
  // readable exactly when a take would return something, so it sits in a
  // `poll` beside a program's sockets and timers and costs nothing until tmux
  // speaks.
  libtmux::ControlRequest second;
  second.group.push_back({{"new-window", "-d", "-n", "polled"}});
  if (const auto again =
          connection.execute(std::move(second), std::chrono::steady_clock::now() + 5s);
      again.connection_error.has_value()) {
    std::fprintf(stderr, "%s\n", again.connection_error->message.c_str());
    return 1;
  }

  pollfd watching{.fd = connection.notification_fd(), .events = POLLIN, .revents = 0};
  if (watching.fd < 0) {
    std::fprintf(stderr, "this connection has no notification descriptor\n");
    return 1;
  }
  // Do not read the descriptor: readability is the signal, and taking is what
  // clears it. A take drains what has arrived; more may arrive straight after,
  // which is why a loop waits again rather than assuming silence.
  if (::poll(&watching, 1, 10'000) > 0) {
    for (const libtmux::Notification& notification : connection.take_notifications()) {
      const auto read = libtmux::parse(notification);
      if (read.kind == libtmux::NotificationKind::window_add) {
        std::printf("polled a window into view: %s\n",
                    std::string{read.window}.c_str());
      }
    }
  }

  if (const auto closed = connection.shutdown(std::chrono::steady_clock::now() + 5s);
      !closed.has_value()) {
    std::fprintf(stderr, "%s\n", closed.error().message.c_str());
    return 1;
  }
  if (scratch.borrows_server()) {
    return scratch.print_arena_evidence("cpp-streaming");
  }
  return 0;
}
