#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ranges>

#include <libtmux/libtmux.hpp>
#include <libtmux/testing/scoped_server.hpp>

int main() {
  // The fixture owns this private server and cleans it up on every return path.
  auto fixture = libtmux::test::ScopedTmuxServer::start({
      .session_name = "api",
      .socket_namespace = libtmux::test::SocketNamespace::consumer("api"),
  });
  if (!fixture.has_value()) {
    std::fprintf(stderr, "%s\n", fixture.error().c_str());
    return 1;
  }
  auto server = libtmux::Server::at_socket_path(fixture->socket_path());
  if (!server.has_value()) {
    std::fprintf(stderr, "%s\n", server.error().diagnostic.c_str());
    return 1;
  }

  // Needs tmux 3.7 or newer. No shell reads the arguments, so $HOME stays as
  // written. The program stays until its output has been read.
  auto program = server->run_program(
      {"sh", "-c", "printf 'checked:%s\\n' \"$1\"; read -r _; exit 3", "sh", "$HOME"});
  if (!program.has_value()) {
    std::fprintf(stderr, "%s\n", program.error().diagnostic.c_str());
    return 1;
  }
  const auto written = program->pane().wait_for_text(
      "checked:$HOME", {.timeout = std::chrono::seconds{5}});
  if (!written.has_value()) {
    std::fprintf(stderr, "%s\n", written.error().diagnostic.c_str());
    return 1;
  }
  if (!written->matched()) {
    std::fputs("the program did not write its line\n", stderr);
    return 1;
  }
  const auto screen = program->capture();
  if (!screen.has_value()) {
    std::fprintf(stderr, "%s\n", screen.error().diagnostic.c_str());
    return 1;
  }
  // The captured string outlives the line views returned by capture_lines.
  const auto lines = libtmux::capture_lines(*screen);
  const auto matched = std::ranges::find(lines, "checked:$HOME");
  if (matched == std::ranges::end(lines)) {
    std::fputs("the captured screen does not hold the line\n", stderr);
    return 1;
  }

  const auto released = program->pane().send_key("Enter");
  if (!released.has_value()) {
    std::fprintf(stderr, "%s\n", released.error().diagnostic.c_str());
    return 1;
  }
  const auto status = program->wait({.timeout = std::chrono::seconds{5}});
  if (!status.has_value()) {
    std::fprintf(stderr, "%s\n", status.error().diagnostic.c_str());
    return 1;
  }
  // A wait that runs out is not a failure: the status still says running.
  if (!status->exited()) {
    std::fputs("the program did not exit in time\n", stderr);
    return 1;
  }
  // Removes the pane made for the program. Dropping `program` does so as well.
  const auto closed = program->close();
  if (!closed.has_value()) {
    std::fprintf(stderr, "%s\n", closed.error().diagnostic.c_str());
    return 1;
  }
  std::printf("%.*s\nexit status %d\n", static_cast<int>(matched->size()),
              matched->data(), *status->exit_status);
  return 0;
}
