// Receive tmux notifications with a blocking range, then with a POSIX event loop.

#include <cerrno>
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

} // namespace

int main() {
  const example::ScratchServer scratch = example::ScratchServer::open();
  const libtmux::Server& server = scratch.get();

  const auto panes = server.panes();
  if (!panes.has_value()) {
    std::fprintf(stderr, "%s\n", panes.error().diagnostic.c_str());
    return 1;
  }
  const std::string pane = panes->at(0).id().str();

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
  auto connected = server.control_with_options("example", {.pane_output = true});
  if (!connected.has_value()) {
    std::fprintf(stderr, "%s\n", connected.error().message.c_str());
    return 1;
  }
  auto connection = std::move(*connected);

  // Make something happen: a new window, and a line printed in the first pane.
  libtmux::ControlRequest request;
  request.group.push_back({{"new-window", "-d", "-n", "watched"}});
  // The terminal echoes the command. Only its output contains the joined marker.
  request.group.push_back(
      {{"send-keys", "-t", pane, "printf '%s-%s\\n' hello from-tmux", "Enter"}});
  const auto ran =
      connection.execute(std::move(request), std::chrono::steady_clock::now() + 5s);
  if (ran.connection_error.has_value()) {
    std::fprintf(stderr, "%s\n", ran.connection_error->message.c_str());
    return 1;
  }
  for (const auto& block : ran.blocks) {
    if (block.terminal == libtmux::ControlTerminal::error) {
      std::fputs("control command failed: ", stderr);
      for (const std::byte byte : block.body) {
        std::fputc(std::to_integer<unsigned char>(byte), stderr);
      }
      std::fputc('\n', stderr);
      return 1;
    }
  }

  // Wait for tmux to say so, rather than asking repeatedly. One loop: the
  // range waits, ends at its deadline, and hands back each answer read for
  // what it is — a kind, the ids it names, and for pane output the bytes,
  // already unescaped.
  bool saw_window = false;
  bool saw_output = false;
  constexpr std::string_view marker = "hello-from-tmux";
  std::string output;
  for (const auto& event : connection.events(std::chrono::steady_clock::now() + 10s)) {
    switch (event.kind) {
    case libtmux::NotificationKind::window_add:
      std::printf("window added: %s\n", std::string{event.window}.c_str());
      saw_window = true;
      break;
    case libtmux::NotificationKind::output:
      if (event.pane == pane && !saw_output) {
        output += as_text(event.payload);
        const auto at = output.find(marker);
        if (at != std::string::npos) {
          std::printf("output from %s: %s\n", pane.c_str(),
                      output.substr(at, marker.size()).c_str());
          saw_output = true;
        } else if (output.size() >= marker.size()) {
          // The marker can cross notification boundaries.
          output.erase(0, output.size() - (marker.size() - 1));
        }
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

  const auto session = server.session("example");
  if (!session.has_value()) {
    std::fprintf(stderr, "%s\n", session.error().diagnostic.c_str());
    return 1;
  }
  const auto polled_window = session->new_window("polled");
  if (!polled_window.has_value()) {
    std::fprintf(stderr, "%s\n", polled_window.error().diagnostic.c_str());
    return 1;
  }

  pollfd watching{.fd = connection.notification_fd(), .events = POLLIN, .revents = 0};
  if (watching.fd < 0) {
    std::fprintf(stderr, "this connection has no notification descriptor\n");
    return 1;
  }
  // poll waits alongside the application's other descriptors.
  // take_notifications drains the queue and clears the readiness signal.
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  bool saw_polled_window = false;
  while (!saw_polled_window) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    if (left <= 0ms) {
      break;
    }
    const int ready = ::poll(&watching, 1, static_cast<int>(left.count()));
    if (ready < 0 && errno == EINTR) {
      continue;
    }
    if (ready <= 0 || (watching.revents & POLLIN) == 0) {
      break;
    }
    for (const libtmux::Notification& notification : connection.take_notifications()) {
      // The parsed window ID borrows from this notification.
      const auto event = libtmux::parse(notification);
      if (event.kind == libtmux::NotificationKind::window_add &&
          event.window == polled_window->id().str()) {
        std::printf("polled a window into view: %s\n",
                    std::string{event.window}.c_str());
        saw_polled_window = true;
        break;
      }
    }
  }
  if (!saw_polled_window) {
    std::fputs("did not receive window-add for the new window\n", stderr);
    return 1;
  }

  if (const auto closed = connection.shutdown(std::chrono::steady_clock::now() + 5s);
      !closed.has_value()) {
    std::fprintf(stderr, "%s\n", closed.error().message.c_str());
    return 1;
  }
  return 0;
}
