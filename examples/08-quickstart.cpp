#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <libtmux/libtmux.hpp>
#include <libtmux/testing/scoped_server.hpp>

namespace {

template <typename T>
T check(libtmux::expected<T, libtmux::CommandFailure> result, std::string_view step);
std::string wait_for(const libtmux::Pane& pane, std::string_view wanted);

void test_saves_tag(const libtmux::Pane& pane) {
  wait_for(pane, "Tag:");
  check(pane.send_text("  sprint #{pane_id}  "), "send_text");
  check(pane.send_key("Enter"), "send_key(Enter)");

  // The next prompt follows the complete saved row.
  const auto screen = wait_for(pane, "Next tag:");
  const auto rows = libtmux::capture_lines(screen);
  constexpr std::string_view saved = "Saved [  sprint #{pane_id}  ]";
  if (std::ranges::find(rows, saved) == rows.end()) {
    throw std::runtime_error{
        std::format("Expected row\n{}\nPane screen\n{}", saved, screen)};
  }
}

constexpr char tag_cli[] = R"(
  printf 'Tag:\n'
  while IFS= read -r tag; do
    printf 'Saved [%s]\nNext tag:\n' "$tag"
  done
)";

template <typename T>
T check(libtmux::expected<T, libtmux::CommandFailure> result, std::string_view step) {
  if (!result) {
    throw std::runtime_error{std::format("{} failed\n{}", step, result.error())};
  }
  if constexpr (!std::is_void_v<T>) {
    return std::move(result).value();
  }
}

std::string wait_for(const libtmux::Pane& pane, std::string_view wanted) {
  using namespace std::chrono_literals;
  auto result = check(pane.wait_for_text(wanted, {.timeout = 5s}),
                      std::format("Wait for [{}]", wanted));
  if (!result.matched) {
    throw std::runtime_error{
        std::format("Expected pane text [{}]\n{}\nPane screen\n{}", wanted,
                    result.pane_died ? result.reason : "Wait timed out", result.text)};
  }
  return std::move(result.text);
}

} // namespace

int main() {
  try {
    const auto fixture = libtmux::test::ScopedTmuxServer::start(
        {.socket_namespace = libtmux::test::SocketNamespace::consumer("tag")});
    if (!fixture) {
      throw std::runtime_error{
          std::format("Test server failed to start\n{}", fixture.error())};
    }
    const auto server =
        check(libtmux::Server::at_socket_path(fixture->socket_path()), "Open socket");
    const auto session = check(server.session(fixture->session_name()), "Find session");
    const auto window =
        check(session.new_window({.name = "tag", .shell_command = tag_cli}),
              "Launch tag CLI");
    test_saves_tag(check(window.active_pane(), "Find pane"));
    std::cout << "tag input test passed\n";
  } catch (const std::exception& error) {
    std::cerr << "tag input test failed\n" << error.what() << '\n';
    return 1;
  }
}
