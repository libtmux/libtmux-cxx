#include <filesystem>
#include <iostream>

#include <stdlib.h>

#include <libtmux/libtmux.hpp>

namespace {

libtmux::CommandFailure report(const libtmux::LifecycleFailure& failure) {
  if (failure.rollback) {
    std::cerr << "rollback: " << failure.rollback->diagnostic << '\n';
  }
  return failure.primary;
}

int run(const std::filesystem::path& directory) {
  const auto startable = libtmux::Server::startable_at_socket_path(
      directory / "tmux.sock", std::filesystem::path{"/dev/null"});
  if (!startable) {
    std::cerr << startable.error().diagnostic << '\n';
    return 1;
  }
  auto server =
      libtmux::own_server(*startable, {.name = "demo", .shell_command = "exec sh"});
  if (!server) {
    std::cerr << report(server.error()).diagnostic << '\n';
    return 1;
  }
  const auto result = libtmux::with_owned(
      *server,
      [&](const libtmux::Server& value)
          -> libtmux::expected<void, libtmux::CommandFailure> {
        const auto session = value.session("demo");
        if (!session) {
          return libtmux::unexpected(session.error());
        }
        auto build = libtmux::find_or_create_window(*session, {.name = "build"});
        if (!build) {
          return libtmux::unexpected(report(build.error()));
        }
        auto reused = libtmux::find_or_create_window(*session, {.name = "build"});
        if (!reused) {
          return libtmux::unexpected(report(reused.error()));
        }
        std::cout << "window created=" << build->created()
                  << " reused=" << !reused->created() << '\n';

        const auto first = build->value.active_pane();
        if (!first) {
          return libtmux::unexpected(first.error());
        }
        const auto borrowed = first->split();
        if (!borrowed) {
          return libtmux::unexpected(borrowed.error());
        }
        auto adopted = libtmux::adopt(*borrowed);
        if (!adopted) {
          return libtmux::unexpected(report(adopted.error()));
        }
        if (auto closed = adopted->close(); !closed) {
          return closed;
        }
        std::cout << "adopted pane cleaned=" << adopted->cleanup().report().complete
                  << '\n';

        const auto discovery = libtmux::discover_servers(
            {.roots = {directory}, .configured_roots = false});
        if (!discovery) {
          return libtmux::unexpected(discovery.error());
        }
        std::cout << discovery->servers.size()
                  << " server(s) in the selected directory\n";
        for (const auto& diagnostic : discovery->diagnostics) {
          if (diagnostic.failure) {
            std::cerr << diagnostic.path << ": " << diagnostic.failure->diagnostic
                      << '\n';
          }
        }
        if (build->owner) {
          return build->owner->close();
        }
        return {};
      });
  if (result.body_failure) {
    std::cerr << result.body_failure->diagnostic << '\n';
  }
  if (result.cleanup.failure) {
    std::cerr << "server cleanup: " << result.cleanup.failure->diagnostic << '\n';
  }
  if (result.body_exception || result.cleanup.exception) {
    std::cerr << "body or cleanup threw\n";
  }
  return result.ok() ? 0 : 1;
}

} // namespace

int main() {
  auto pattern = (std::filesystem::temp_directory_path() / "lt-life-XXXXXX").string();
  if (::mkdtemp(pattern.data()) == nullptr) {
    std::cerr << "could not create a private socket directory\n";
    return 1;
  }
  const std::filesystem::path directory{pattern};
  const int status = run(directory);
  std::error_code error;
  if (status == 0) {
    std::filesystem::remove_all(directory, error);
  } else {
    std::filesystem::remove(directory, error);
  }
  if (error) {
    std::cerr << directory << ": " << error.message() << '\n';
    return 1;
  }
  return status;
}
