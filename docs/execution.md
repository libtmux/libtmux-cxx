# Command senders

`libtmux/execution.hpp` is an optional NVIDIA stdexec adapter. Include it
explicitly and supply stdexec headers alongside the installed libtmux target.
The normal umbrella header and core CMake target do not require stdexec.

`command_sender(scheduler, server, runtime, request, stop)` starts admission on
the supplied scheduler. Admission can wait for the daemon's version probe.
Once admitted, the command uses the runtime's transport and the scheduler
worker can start other work, including the command that releases a pending
`wait-for`. The adapter creates no threads.

The sender owns the request, a copy of `Server` and a scheduler handle. The
connected operation owns its receiver and must live until completion begins.
Keep the runtime, the scheduler's execution resource (such as its thread pool)
and any explicit stop source alive through completion. Receiver delivery can
still be queued after `CommandRuntime::close` returns.

The runtime's completion thread passes results to the supplied scheduler. For
an inline scheduler the receiver can run on the runtime's completion thread.
Receivers on that thread must return promptly and arrange runtime shutdown on
another thread. A scheduler that dispatches on another thread must return from
posting the work without waiting for the receiver. The adapter completes the
receiver after posting has finished, so a pool may leave scope after
`sync_wait`, including when `sync_wait` throws a command error.

When `CommandRuntime::close` returns, the runtime has handed off the results
of commands it admitted. The scheduler may still have receiver work queued.
The shutdown report's `safe_to_unload` flag covers the runtime's own work.
Drain scheduler deliveries and receivers before unloading code they use.
Global command observers require `CommandRuntime::dispatch_ready` or
`CommandRuntime::discard_ready` to release their obligations.

Output arrives as a `std::string` value. Admission refusal, tmux failure and
transport cancellation reach `set_error` as `CommandFailure`, including their
delivery status. `stdexec::upon_error` can inspect or recover from that error.
Exceptions caught while executing the command reach the error channel as
`std::exception_ptr`. The scheduler can stop admission or delivery. Admission
forwards the scheduler's errors, and delivery scheduling errors use
`std::exception_ptr`.

The receiver's stop token applies to both scheduling and transport. If it stops
admission, the sender completes with `set_stopped`. After admission it requests
cancellation and the receiver sees the transport outcome. `when_all` uses this
token to cancel siblings after an error. A call can also pass a separate
`stdexec::inplace_stop_token`. If admission starts with that token already
stopped, the sender reports `CommandFailure` with `cancelled` and `not_started`.

The pinned test dependency is stdexec commit
[`34fa94719f97f49a553811423fa1200172f22a0e`](https://github.com/NVIDIA/stdexec/tree/34fa94719f97f49a553811423fa1200172f22a0e).
The [real-tmux tests](../tests/execution_test.cpp) show how to compose two
commands with `when_all` and release an admitted wait on one scheduler worker.
CI runs them on Linux with GCC and Clang in C++20 and C++23.

Configure the optional suite:

```console
$ cmake --preset cxx-dev \
    -DLIBTMUX_BUILD_EXECUTION_TESTS=ON
```

To use a stdexec checkout, set `LIBTMUX_STDEXEC_INCLUDE_DIR` to its `include`
directory when configuring.

```console
$ cmake --build --preset cxx-dev \
    --target libtmux_execution_test
```

```console
$ ctest --preset cxx-dev \
    -R '^libtmux.execution$' \
    --output-on-failure \
    --no-tests=error
```
