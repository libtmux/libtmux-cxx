#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <tuple>
#include <utility>

#include <exec/static_thread_pool.hpp>
#include <libtmux/batch.hpp>
#include <libtmux/execution.hpp>
#include <libtmux/testing/scoped_server.hpp>
#include <stdexec/execution.hpp>

namespace {

int report_failure(const libtmux::CommandFailure& failure) {
  std::cerr << libtmux::to_string(failure) << '\n';
  return 1;
}

} // namespace

int main() try {
  using libtmux::command_sender;
  using namespace std::chrono_literals;
  constexpr auto timeout = 5s;

  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("sender")});
  if (!fixture) {
    std::cerr << fixture.error() << '\n';
    return 1;
  }
  const auto& path = fixture->socket_path();
  auto server = libtmux::Server::at_socket_path(path, {}, {.timeout = timeout});
  if (!server) {
    return report_failure(server.error());
  }

  exec::static_thread_pool pool{1};
  auto runtime = libtmux::CommandRuntime::start({.capacity = 2});
  if (!runtime) {
    return report_failure(runtime.error());
  }
  const auto scheduler = pool.get_scheduler();

  libtmux::CommandBatch batch;
  batch.add({"wait-for", "-S", "entered"});
  batch.add({"wait-for", "release"});
  batch.add({"display-message", "-p", "tmux released the wait"});
  auto wait = command_sender(scheduler, *server, *runtime, batch.request());
  auto wait_future =
      std::async(std::launch::async, stdexec::sync_wait, std::move(wait));

  if (auto entered = server->wait_for("entered", timeout); !entered) {
    return report_failure(entered.error());
  }
  libtmux::CommandRequest release{"wait-for", "-S", "release"};
  const auto signalled = stdexec::sync_wait(
      command_sender(scheduler, *server, *runtime, std::move(release)));
  const auto waited = wait_future.get();
  if (!signalled || !waited) {
    std::cerr << "a command sender stopped\n";
    return 1;
  }
  if (const auto closed = runtime->close(); closed.failure) {
    return report_failure(*closed.failure);
  }
  std::cout << std::get<0>(*waited);
  return 0;
} catch (const libtmux::CommandFailure& failure) {
  return report_failure(failure);
} catch (const std::exception& failure) {
  std::cerr << failure.what() << '\n';
  return 1;
}
