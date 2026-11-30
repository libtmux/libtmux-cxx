# Command senders

Include `libtmux/execution.hpp` to schedule tmux commands with NVIDIA
stdexec. This optional header uses the package's C++23 ABI
with `std::expected` or its C++20 ABI with `tl::expected`. The C++26
deleted-function messages for borrowed views of temporaries depend on compiler
support. See [support and status](../README.md#support-and-status).

## Run a pending wait and its signal

The example starts a private server through `libtmux::testing` and tears it
down on exit. Run from the repository root on POSIX with CMake 3.25 or newer,
Python 3 and tmux 3.3a or newer. These commands use Clang with libc++.

```console
$ cmake -S . \
    -B build/command-senders \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS=-stdlib=libc++ \
    -DLIBTMUX_BUILD_TESTS=OFF \
    -DLIBTMUX_BUILD_EXAMPLES=ON \
    -DLIBTMUX_EXAMPLES_BUILD_EXECUTION=ON \
    -DLIBTMUX_FETCH_DEPS=ON
```

Add `-DLIBTMUX_CXX_STANDARD=20` to build the C++20 package. For GCC 13 or
newer with libstdc++, set `CMAKE_CXX_COMPILER=g++` and omit the libc++ flag.

CMake looks for an installed stdexec package or headers. The
`LIBTMUX_FETCH_DEPS=ON` fallback downloads the pinned archive and checks its
hash. When supplying headers directly, set `LIBTMUX_STDEXEC_INCLUDE_DIR` to
the checkout's `include` directory. The pin is
[stdexec commit `34fa94719f97f49a553811423fa1200172f22a0e`](https://github.com/NVIDIA/stdexec/commit/34fa94719f97f49a553811423fa1200172f22a0e).

```console
$ cmake --build build/command-senders \
    --target libtmux_example_09_command_senders
```

```console
$ ./build/command-senders/examples/libtmux_example_09_command_senders
```

<!-- text-file: examples/09-command-senders.out -->

```text
tmux released the wait
```

The batch signals `entered`, waits for `release` and then asks tmux for a
line of output. A separate caller thread runs the first `sync_wait`. Once
the main thread observes `entered`, it sends the release through the same
one-worker scheduler. Both requests fit in the two-slot runtime, which owns
the transport threads.
See [the complete program](../examples/09-command-senders.cpp).

<!-- cpp-file: examples/09-command-senders.cpp -->

```cpp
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
```

## Use an installed package

Use a libtmux install with the `testing` component and the same toolchain
and standard library that built it. On POSIX, tests and examples enable the
component by default. A library-only build can enable it with
`LIBTMUX_BUILD_TESTING_LIBRARY=ON`. Point the example project at the prefix
and enable the stdexec example and pinned fallback.

```console
$ cmake -S examples \
    -B build/command-senders-installed \
    -DCMAKE_PREFIX_PATH=/path/to/libtmux \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_FLAGS=-stdlib=libc++ \
    -DLIBTMUX_EXAMPLES_BUILD_EXECUTION=ON \
    -DLIBTMUX_FETCH_DEPS=ON
```

```console
$ cmake --build build/command-senders-installed \
    --target libtmux_example_09_command_senders
```

```console
$ ./build/command-senders-installed/libtmux_example_09_command_senders
```

An application target can link `libtmux::libtmux` from
`find_package(libtmux CONFIG REQUIRED)` and add the pinned stdexec archive's
`include` directory with `target_include_directories(... SYSTEM PRIVATE ...)`.
With an installed stdexec package, link `STDEXEC::stdexec` from
`find_package(stdexec CONFIG REQUIRED)`. Use
`find_package(libtmux CONFIG REQUIRED COMPONENTS testing)` and link
`libtmux::testing` to use the private server fixture.

## Admission and completion

Starting the sender schedules admission. Admission can wait for the daemon's
version probe. Once admitted, the command uses the runtime's transport and
the scheduler worker can start other work. The application supplies the
scheduler and runtime.

`stdexec::sync_wait` returns an optional tuple with the output string.
A stopped completion leaves the optional empty. An error completion throws
from `sync_wait`. Admission refusal, tmux failure and transport cancellation
reach `set_error` as `CommandFailure` with delivery status. Inspect that
status before retrying a command. `stdexec::upon_error` can inspect or recover
from the error in a sender chain. Exceptions caught while executing the command
reach `set_error` as `std::exception_ptr`. The scheduler can stop admission
or delivery. Admission forwards scheduler errors. Delivery scheduling
errors use `std::exception_ptr`.

The receiver's stop token can stop admission with `set_stopped`. After
admission it requests transport cancellation, and the receiver sees the
transport outcome. `when_all` uses this token to cancel siblings after an
error. An explicit `stdexec::inplace_stop_token` also requests transport
cancellation. If admission starts with that token already stopped, the
sender reports `CommandFailure` with `cancelled` and `not_started`.

## Shut down

The sender owns the request, a copy of `Server` and a scheduler handle. The
connected operation owns its receiver and must live until completion begins.
Keep the runtime, the scheduler's execution resource and any explicit stop
source alive through completion. The adapter finishes posting before it
completes the receiver, so a pool can leave scope after all its senders have
completed. The example waits for both results before closing the runtime.

The runtime's completion thread hands results to the supplied scheduler. A
scheduler that posts to a different thread must return from posting without
waiting for the receiver. An inline scheduler can invoke the receiver on
the runtime's completion thread. Receivers on that thread must return
promptly and arrange runtime shutdown on another thread.

When `CommandRuntime::close` returns, the runtime has handed off results for
commands it admitted. The scheduler may still have receiver work queued.
The shutdown report's `safe_to_unload` flag covers the runtime's own work.
Drain scheduler deliveries and receivers before unloading code they use.
Release global command observer records with `CommandRuntime::dispatch_ready`
or `CommandRuntime::discard_ready`. See [command runtime](runtime.md).

CI runs the example and adapter tests on Linux with GCC and Clang in C++20
and C++23. Add `-DLIBTMUX_BUILD_EXECUTION_TESTS=ON` to a POSIX test build,
build `libtmux_execution_test` and run CTest with `-R '^libtmux\.execution$'`.
The `when_all` composition and cancellation cases are in the
[real-tmux tests](../tests/execution_test.cpp).
