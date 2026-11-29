#include "libtmux/batch.hpp"
#include "libtmux/execution.hpp"
#include "libtmux/testing/scoped_server.hpp"
#include "support/platform.hpp"

#if defined(LIBTMUX_FAULT_INJECTION)
#include "process_engine.hpp"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <exec/static_thread_pool.hpp>
#include <functional>
#include <future>
#include <gtest/gtest.h>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

namespace {

using Answer = libtmux::expected<std::string, libtmux::CommandFailure>;

template <stdexec::sender Sender>
std::optional<Answer> collect_answer(Sender&& sender) {
  try {
    auto result = stdexec::sync_wait(std::forward<Sender>(sender));
    if (!result) {
      return std::nullopt;
    }
    return Answer{std::move(std::get<0>(*result))};
  } catch (libtmux::CommandFailure& failure) {
    return Answer{libtmux::unexpected(std::move(failure))};
  }
}

class Execution : public testing::Test {
protected:
  void SetUp() override {
    auto started = libtmux::test::ScopedTmuxServer::start(
        {.session_name = "execution",
         .socket_namespace = libtmux::test::SocketNamespace::consumer("exec")});
    ASSERT_TRUE(started);
    fixture.emplace(std::move(*started));
    auto connected = libtmux::Server::at_socket_path(fixture->socket_path().string());
    ASSERT_TRUE(connected);
    server.emplace(std::move(*connected));
    auto started_runtime = libtmux::CommandRuntime::start({.capacity = 32});
    ASSERT_TRUE(started_runtime);
    runtime.emplace(std::move(*started_runtime));
  }

  std::optional<libtmux::test::ScopedTmuxServer> fixture;
  std::optional<libtmux::Server> server;
  std::optional<libtmux::CommandRuntime> runtime;
};

TEST_F(Execution, AdmissionIsLazyAndCommandsCompose) {
  exec::static_thread_pool pool{2};
  auto first = libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                                       {"display-message", "-p", "#{session_name}"});
  auto second = libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                                        {"display-message", "-p", "#{session_name}"});
  EXPECT_EQ(runtime->snapshot().accepted, 0U);
  auto result =
      stdexec::sync_wait(stdexec::when_all(std::move(first), std::move(second)));
  ASSERT_TRUE(result);
  EXPECT_EQ(std::get<0>(*result), "execution\n");
  EXPECT_EQ(std::get<1>(*result), "execution\n");
  const auto report = runtime->close();
  EXPECT_TRUE(report.transports_stopped);
  EXPECT_EQ(report.pending_results, 0U);
}

TEST_F(Execution, TwoWorkersCanSignalAWaitingCommand) {
  exec::static_thread_pool pool{2};
  auto wait = libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                                      {"wait-for", "execution-pair"});
  auto signal = libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                                        {"wait-for", "-S", "execution-pair"});
  auto result =
      stdexec::sync_wait(stdexec::when_all(std::move(wait), std::move(signal)));
  ASSERT_TRUE(result);
  EXPECT_TRUE(std::get<0>(*result).empty());
  EXPECT_TRUE(std::get<1>(*result).empty());
}

TEST_F(Execution, OneCallerCanSubmitAnAdmittedWaitAndItsSignal) {
  using namespace std::chrono_literals;
  libtmux::CommandBatch barrier;
  barrier.add({"wait-for", "-S", "entered"});
  barrier.add({"wait-for", "release"});
  auto waiter = server->try_submit(*runtime, barrier.request(), 1500ms);
  ASSERT_TRUE(waiter);
  ASSERT_TRUE(server->wait_for("entered", 1500ms));

  auto signal = server->try_submit(*runtime, {"wait-for", "-S", "release"}, 1500ms);
  ASSERT_TRUE(signal);
  ASSERT_TRUE(std::move(*signal).wait());
  EXPECT_TRUE(std::move(*waiter).wait());
}

TEST_F(Execution, AnAdmittedWaitAndItsSignalCompleteOnOneWorker) {
  using namespace std::chrono_literals;
  constexpr auto timeout = 1500ms;
  auto bounded = libtmux::Server::at_socket_path(fixture->socket_path().string(), {},
                                                 {.timeout = timeout});
  ASSERT_TRUE(bounded);
  exec::static_thread_pool pool{1};
  libtmux::CommandBatch barrier;
  barrier.add({"wait-for", "-S", "entered"});
  barrier.add({"wait-for", "release"});
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  auto waiter = std::async(std::launch::async, [&] {
    return collect_answer(libtmux::command_sender(pool.get_scheduler(), *bounded,
                                                  *runtime, barrier.request()));
  });
  ASSERT_TRUE(server->wait_for("entered", timeout));

  auto signal = stdexec::sync_wait(libtmux::command_sender(
      pool.get_scheduler(), *bounded, *runtime, {"wait-for", "-S", "release"}));
  ASSERT_TRUE(signal);
  EXPECT_TRUE(std::get<0>(*signal).empty());
  auto waited = waiter.get();
  ASSERT_TRUE(waited);
  ASSERT_TRUE(*waited) << waited->error().diagnostic;
  EXPECT_LT(std::chrono::steady_clock::now(), deadline);
}

TEST_F(Execution, TheSenderOwnsItsServerHandle) {
  exec::static_thread_pool pool{1};
  auto sender = [&] {
    auto local_server = *server;
    return libtmux::command_sender(pool.get_scheduler(), local_server, *runtime,
                                   {"display-message", "-p", "#{session_name}"});
  }();
  auto result = stdexec::sync_wait(std::move(sender));
  ASSERT_TRUE(result);
  EXPECT_EQ(std::get<0>(*result), "execution\n");
}

TEST_F(Execution, RefusalKeepsTheCommandFailureAndDelivery) {
  exec::static_thread_pool pool{1};
  auto result = collect_answer(
      libtmux::command_sender(pool.get_scheduler(), *server, *runtime, {}));
  ASSERT_TRUE(result);
  const auto& answer = *result;
  ASSERT_FALSE(answer);
  EXPECT_EQ(answer.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(answer.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST_F(Execution, AFullRuntimeRefusesWithoutStartingTheCommand) {
  using namespace std::chrono_literals;
  auto constrained = libtmux::CommandRuntime::start({.capacity = 1});
  ASSERT_TRUE(constrained);
  auto held = server->try_submit(*constrained, {"wait-for", "capacity"}, 3s);
  ASSERT_TRUE(held);
  exec::static_thread_pool pool{1};
  auto refused = collect_answer(
      libtmux::command_sender(pool.get_scheduler(), *server, *constrained,
                              {"display-message", "-p", "refused"}));
  ASSERT_TRUE(refused);
  const auto& answer = *refused;
  ASSERT_FALSE(answer);
  EXPECT_EQ(answer.error().kind, libtmux::FailureKind::overloaded);
  EXPECT_EQ(answer.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(constrained->snapshot().accepted, 1U);
  EXPECT_EQ(constrained->snapshot().refused, 1U);
  ASSERT_TRUE(server->signal("capacity"));
  EXPECT_TRUE(std::move(*held).wait());
}

TEST_F(Execution, AnErrorHandlerReceivesTheTypedTmuxFailure) {
  exec::static_thread_pool pool{1};
  auto result = stdexec::sync_wait(stdexec::upon_error(
      libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                              {"execution-no-such-command"}),
      [](auto error) -> std::string {
        if constexpr (std::is_same_v<decltype(error), libtmux::CommandFailure>) {
          EXPECT_EQ(error.kind, libtmux::FailureKind::refused);
          EXPECT_EQ(error.delivery, libtmux::DeliveryStatus::replied);
          return std::move(error.diagnostic);
        } else {
          std::rethrow_exception(error);
        }
      }));
  ASSERT_TRUE(result);
  EXPECT_NE(std::get<0>(*result).find("execution-no-such-command"), std::string::npos);
}

#if defined(LIBTMUX_FAULT_INJECTION)
TEST_F(Execution, ATransportSubscriptionFailureCompletesTheSender) {
  exec::static_thread_pool pool{1};
  libtmux::detail::fail_next_runtime_subscription_for_test();
  auto result = collect_answer(libtmux::command_sender(
      pool.get_scheduler(), *server, *runtime, {"display-message", "-p", "accepted"}));
  ASSERT_TRUE(result);
  ASSERT_FALSE(*result);
  EXPECT_EQ(result->error().kind, libtmux::FailureKind::pipe);
  EXPECT_EQ(result->error().delivery, libtmux::DeliveryStatus::indeterminate);
  EXPECT_EQ(runtime->snapshot().accepted, 1U);
  EXPECT_TRUE(runtime->close().safe_to_unload);
}
#endif

struct Completion final {
  std::mutex mutex;
  std::condition_variable changed;
  std::function<void()> on_completion;
  std::optional<Answer> answer;
  std::thread::id thread;
  std::size_t calls{};
  bool stopped{};

  bool wait_for(std::chrono::milliseconds timeout) {
    std::unique_lock lock{mutex};
    return changed.wait_for(lock, timeout, [this] { return calls != 0U; });
  }
};

class Receiver final {
public:
  using receiver_concept = stdexec::receiver_tag;
  explicit Receiver(Completion& completion,
                    stdexec::inplace_stop_token stop = {}) noexcept
      : completion_{&completion}, stop_{stop} {}
  Receiver(Receiver&&) noexcept = default;

  auto get_env() const noexcept {
    return stdexec::prop{stdexec::get_stop_token, stop_};
  }
  void set_value(std::string output) && noexcept { finish(Answer{std::move(output)}); }
  void set_error(libtmux::CommandFailure failure) && noexcept {
    finish(Answer{libtmux::unexpected(std::move(failure))});
  }
  void set_error(std::exception_ptr) && noexcept { finish(std::nullopt); }
  void set_stopped() && noexcept { finish(std::nullopt, true); }

private:
  void finish(std::optional<Answer> answer, bool stopped = false) noexcept {
    auto& completion = *completion_;
    if (completion.on_completion) {
      completion.on_completion();
    }
    std::lock_guard lock{completion.mutex};
    completion.answer = std::move(answer);
    completion.stopped = stopped;
    completion.thread = std::this_thread::get_id();
    ++completion.calls;
    completion.changed.notify_one();
  }

  Completion* completion_;
  stdexec::inplace_stop_token stop_;
};

using Scheduler = exec::static_thread_pool::scheduler;
using Sender = decltype(libtmux::command_sender(
    std::declval<Scheduler>(), std::declval<const libtmux::Server&>(),
    std::declval<libtmux::CommandRuntime&>(), libtmux::CommandRequest{}));
using Operation = stdexec::connect_result_t<Sender, Receiver>;

std::unique_ptr<Operation> connect_command(Scheduler scheduler,
                                           const libtmux::Server& server,
                                           libtmux::CommandRuntime& runtime,
                                           libtmux::CommandRequest request,
                                           Completion& completion) {
  return std::unique_ptr<Operation>{new Operation{stdexec::connect(
      libtmux::command_sender(scheduler, server, runtime, std::move(request)),
      Receiver{completion})}};
}

TEST_F(Execution, ExplicitAndReceiverStopPreserveAdmissionAndDelivery) {
  using namespace std::chrono_literals;
  std::optional<exec::static_thread_pool> pool{std::in_place, 1U};
  const auto worker =
      stdexec::sync_wait(stdexec::then(stdexec::schedule(pool->get_scheduler()),
                                       [] { return std::this_thread::get_id(); }));
  ASSERT_TRUE(worker);
  struct StopCase final {
    bool explicit_token;
    bool before_start;
  };
  for (const auto [explicit_token, before_start] :
       {StopCase{true, true}, StopCase{true, false}, StopCase{false, true},
        StopCase{false, false}}) {
    SCOPED_TRACE(testing::Message()
                 << "explicit=" << explicit_token << " before_start=" << before_start);
    stdexec::inplace_stop_source stop;
    Completion completion;
    if (before_start) {
      stop.request_stop();
    }
    libtmux::CommandBatch barrier;
    barrier.add({"wait-for", "-S", "execution-admitted"});
    barrier.add({"wait-for", "execution-cancel"});
    const auto accepted_before = runtime->snapshot().accepted;
    const auto token = stop.get_token();
    const auto empty = stdexec::inplace_stop_token{};
    auto operation = stdexec::connect(
        libtmux::command_sender(pool->get_scheduler(), *server, *runtime,
                                barrier.request(), explicit_token ? token : empty),
        Receiver{completion, explicit_token ? empty : token});
    stdexec::start(operation);
    if (!before_start) {
      EXPECT_TRUE(server->wait_for("execution-admitted", 2s));
      EXPECT_EQ(runtime->snapshot().accepted, accepted_before + 1U);
      stop.request_stop();
    }
    if (!completion.wait_for(2s)) {
      ADD_FAILURE() << "the receiver did not complete after stop";
      EXPECT_TRUE(server->signal("execution-cancel"));
      static_cast<void>(runtime->close());
      pool.reset();
      return;
    }
    std::lock_guard lock{completion.mutex};
    EXPECT_EQ(completion.calls, 1U);
    EXPECT_EQ(completion.thread, std::get<0>(*worker));
    if (before_start) {
      EXPECT_EQ(runtime->snapshot().accepted, accepted_before);
    }
    if (before_start && !explicit_token) {
      EXPECT_TRUE(completion.stopped);
      EXPECT_FALSE(completion.answer);
      continue;
    }
    EXPECT_FALSE(completion.stopped);
    ASSERT_TRUE(completion.answer);
    ASSERT_FALSE(*completion.answer);
    const auto& failure = completion.answer->error();
    EXPECT_EQ(failure.kind, libtmux::FailureKind::cancelled);
    if (before_start) {
      EXPECT_EQ(failure.delivery, libtmux::DeliveryStatus::not_started);
    } else {
      EXPECT_EQ(failure.delivery, libtmux::DeliveryStatus::indeterminate);
    }
  }
}

TEST_F(Execution, WhenAllCancelsAnAdmittedSiblingOnError) {
  using namespace std::chrono_literals;
  constexpr auto timeout = 3s;
  auto bounded = libtmux::Server::at_socket_path(fixture->socket_path().string(), {},
                                                 {.timeout = timeout});
  ASSERT_TRUE(bounded);
  exec::static_thread_pool pool{2};
  const auto scheduler = pool.get_scheduler_on_thread(0U);

  libtmux::CommandBatch barrier;
  barrier.add({"wait-for", "-S", "sibling-entered"});
  barrier.add({"wait-for", "sibling-release"});
  auto wait = libtmux::command_sender(scheduler, *bounded, *runtime, barrier.request());
  auto fail =
      stdexec::let_value(stdexec::schedule(pool.get_scheduler_on_thread(1U)), [&] {
        EXPECT_TRUE(server->wait_for("sibling-entered", timeout));
        return libtmux::command_sender(scheduler, *server, *runtime,
                                       {"execution-no-such-command"});
      });
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  try {
    static_cast<void>(
        stdexec::sync_wait(stdexec::when_all(std::move(wait), std::move(fail))));
    ADD_FAILURE() << "when_all did not report the tmux failure";
  } catch (const libtmux::CommandFailure& failure) {
    EXPECT_EQ(failure.kind, libtmux::FailureKind::refused);
    EXPECT_EQ(failure.delivery, libtmux::DeliveryStatus::replied);
  }
  EXPECT_LT(std::chrono::steady_clock::now(), deadline);
  EXPECT_EQ(runtime->close().pending_results, 0U);
}

TEST_F(Execution, SixteenPendingCommandsShareOneWorker) {
  using namespace std::chrono_literals;
  constexpr std::size_t count = 16U;
  std::array<Completion, count> completions;
  std::array<std::unique_ptr<Operation>, count> operations;
  std::optional<exec::static_thread_pool> pool{std::in_place, 1U};
  const auto scheduler = pool->get_scheduler();
#if defined(__linux__)
  const auto idle_threads = libtmux::test::thread_count();
#endif
  for (std::size_t index = 0U; index < count; ++index) {
    const auto channel = "entered-" + std::to_string(index);
    libtmux::CommandBatch barrier;
    barrier.add({"wait-for", "-S", channel});
    barrier.add({"wait-for", "pending-release"});
    operations[index] = connect_command(scheduler, *server, *runtime, barrier.request(),
                                        completions[index]);
    stdexec::start(*operations[index]);
  }

  bool all_entered = true;
  for (std::size_t index = 0U; index < count; ++index) {
    if (!server->wait_for("entered-" + std::to_string(index), 2s)) {
      ADD_FAILURE() << "wait " << index << " did not reach tmux";
      all_entered = false;
      break;
    }
  }
  if (all_entered) {
    EXPECT_EQ(runtime->snapshot().pending_results, count);
#if defined(__linux__)
    const auto pending_threads = libtmux::test::thread_count();
    RecordProperty("idle_threads", std::to_string(idle_threads));
    RecordProperty("threads_with_16_pending", std::to_string(pending_threads));
    EXPECT_EQ(pending_threads, idle_threads);
#endif
    const auto signal = stdexec::sync_wait(libtmux::command_sender(
        scheduler, *server, *runtime, {"wait-for", "-S", "pending-release"}));
    EXPECT_TRUE(signal);
    EXPECT_TRUE(std::ranges::all_of(completions,
                                    [](auto& result) { return result.wait_for(2s); }));
  }

  const auto closed = runtime->close();
  pool.reset();
  EXPECT_TRUE(closed.safe_to_unload);
  EXPECT_EQ(closed.pending_results, 0U);
  EXPECT_EQ(closed.pending_observers, 0U);
  for (const auto& completion : completions) {
    EXPECT_EQ(completion.calls, 1U);
    EXPECT_TRUE(completion.answer && *completion.answer);
  }
}

TEST_F(Execution, StartAndObserverDispatchCanRaceClose) {
  using namespace std::chrono_literals;
  constexpr std::size_t count = 16U;
  std::size_t observations = 0U;
  auto observed = libtmux::Server::at_socket_path(
      fixture->socket_path().string(),
      [&](const libtmux::CommandReport&) { ++observations; });
  ASSERT_TRUE(observed);

  std::array<Completion, count> completions;
  std::array<std::unique_ptr<Operation>, count> operations;
  std::optional<exec::static_thread_pool> pool{std::in_place, 2U};
  const auto scheduler = pool->get_scheduler();
  libtmux::CommandBatch barrier;
  barrier.add({"wait-for", "-S", "close-entered"});
  barrier.add({"wait-for", "close-wait"});
  operations[0] = connect_command(scheduler, *observed, *runtime, barrier.request(),
                                  completions[0]);
  for (std::size_t index = 1U; index < count; ++index) {
    operations[index] =
        connect_command(scheduler, *observed, *runtime,
                        {"display-message", "-p", "close"}, completions[index]);
  }
  stdexec::start(*operations[0]);
  EXPECT_TRUE(server->wait_for("close-entered", 2s));

  std::latch ready{4};
  const auto start = [&](std::size_t first, std::size_t end) {
    ready.arrive_and_wait();
    for (std::size_t index = first; index < end; ++index) {
      stdexec::start(*operations[index]);
    }
  };
  auto left = std::async(std::launch::async, start, 1U, count / 2U);
  auto right = std::async(std::launch::async, start, count / 2U, count);
  auto dispatcher = std::async(std::launch::async, [&] {
    ready.arrive_and_wait();
    while (runtime->wait_ready_for(2s) == libtmux::ReadyStatus::ready) {
      static_cast<void>(runtime->dispatch_ready());
    }
  });
  ready.arrive_and_wait();
  const auto closed = runtime->close();
  left.get();
  right.get();
  dispatcher.get();
  EXPECT_TRUE(std::ranges::all_of(completions,
                                  [](auto& result) { return result.wait_for(2s); }));
  pool.reset();

  const auto drained = runtime->snapshot();
  EXPECT_TRUE(closed.transports_stopped);
  EXPECT_FALSE(closed.failure);
  EXPECT_EQ(closed.pending_results, 0U);
  EXPECT_EQ(drained.in_flight, 0U);
  EXPECT_EQ(drained.pending_results, 0U);
  EXPECT_EQ(drained.pending_observers, 0U);
  EXPECT_EQ(observations, drained.accepted);
  EXPECT_EQ(drained.accepted + drained.refused, count);
  for (const auto& completion : completions) {
    EXPECT_EQ(completion.calls, 1U);
    ASSERT_TRUE(completion.answer);
    if (!*completion.answer) {
      EXPECT_EQ(completion.answer->error().kind, libtmux::FailureKind::cancelled);
    }
  }
  ASSERT_FALSE(*completions[0].answer);
  EXPECT_EQ(completions[0].answer->error().delivery,
            libtmux::DeliveryStatus::indeterminate);
}

TEST_F(Execution, CloseHandsOffTheResultBeforeTheReceiverRuns) {
  using namespace std::chrono_literals;
  Completion completion;
  std::unique_ptr<Operation> operation;
  std::binary_semaphore occupied{0};
  std::binary_semaphore release{0};
  std::optional<exec::static_thread_pool> pool{std::in_place, 1U};
  const auto scheduler = pool->get_scheduler();

  libtmux::CommandBatch barrier;
  barrier.add({"wait-for", "-S", "handoff-entered"});
  barrier.add({"wait-for", "handoff-close"});
  operation =
      connect_command(scheduler, *server, *runtime, barrier.request(), completion);
  completion.on_completion = [&] { operation.reset(); };
  stdexec::start(*operation);
  EXPECT_TRUE(server->wait_for("handoff-entered", 2s));

  auto blocker = std::async(std::launch::async, [&] {
    static_cast<void>(
        stdexec::sync_wait(stdexec::then(stdexec::schedule(scheduler), [&] {
          occupied.release();
          EXPECT_TRUE(release.try_acquire_for(5s));
        })));
  });
  const bool worker_occupied = occupied.try_acquire_for(2s);
  EXPECT_TRUE(worker_occupied);
#if defined(LIBTMUX_FAULT_INJECTION)
  libtmux::detail::fail_next_runtime_action_for_test(
      libtmux::detail::RuntimeFailurePoint::completion_queue);
#endif
  const auto closed = runtime->close();
  EXPECT_TRUE(closed.safe_to_unload);
  EXPECT_EQ(closed.pending_results, 0U);
  EXPECT_EQ(closed.pending_observers, 0U);
#if defined(LIBTMUX_FAULT_INJECTION)
  EXPECT_TRUE(closed.failure);
  if (closed.failure) {
    EXPECT_EQ(closed.failure->kind, libtmux::FailureKind::pipe);
    EXPECT_EQ(closed.failure->delivery, libtmux::DeliveryStatus::indeterminate);
  }
#else
  EXPECT_FALSE(closed.failure);
#endif
  {
    std::lock_guard lock{completion.mutex};
    EXPECT_EQ(completion.calls, 0U);
  }
  release.release();
  blocker.get();
  EXPECT_TRUE(completion.wait_for(2s));
  pool.reset();
  EXPECT_FALSE(operation);
  EXPECT_EQ(completion.calls, 1U);
  ASSERT_TRUE(completion.answer);
  ASSERT_FALSE(*completion.answer);
  EXPECT_EQ(completion.answer->error().kind, libtmux::FailureKind::cancelled);
  EXPECT_EQ(completion.answer->error().delivery,
            libtmux::DeliveryStatus::indeterminate);
}

TEST_F(Execution, AReceiverOnTheSuppliedWorkerCanCloseTheRuntime) {
  exec::static_thread_pool pool{1};
  auto result = stdexec::sync_wait(stdexec::then(
      libtmux::command_sender(pool.get_scheduler(), *server, *runtime,
                              {"display-message", "-p", "close on worker"}),
      [&](std::string output) {
        EXPECT_EQ(output, "close on worker\n");
        return runtime->close();
      }));
  ASSERT_TRUE(result);
  const auto& closed = std::get<0>(*result);
  EXPECT_TRUE(closed.safe_to_unload);
  EXPECT_EQ(closed.pending_results, 0U);
}

TEST_F(Execution, PoolDestructionAfterSuccessOrErrorLeavesTheRuntimeUsable) {
  for (std::size_t index = 0U; index < 16U; ++index) {
    const bool expect_failure = index % 2U != 0U;
    try {
      exec::static_thread_pool pool{2};
      const auto result = stdexec::sync_wait(libtmux::command_sender(
          pool.get_scheduler(), *server, *runtime,
          expect_failure
              ? libtmux::CommandRequest{"execution-no-such-command"}
              : libtmux::CommandRequest{"display-message", "-p", "local pool"}));
      EXPECT_FALSE(expect_failure);
      ASSERT_TRUE(result);
      EXPECT_EQ(std::get<0>(*result), "local pool\n");
    } catch (const libtmux::CommandFailure& failure) {
      EXPECT_TRUE(expect_failure);
      EXPECT_EQ(failure.kind, libtmux::FailureKind::refused);
    }
    EXPECT_TRUE(runtime->snapshot().accepting);
    EXPECT_EQ(runtime->snapshot().pending_results, 0U);
  }
}

struct RvalueScheduler {
  using scheduler_concept = stdexec::scheduler_tag;

  auto schedule() && noexcept { return stdexec::just(); }
  bool operator==(const RvalueScheduler&) const = default;
};

static_assert(stdexec::scheduler<RvalueScheduler>);

TEST_F(Execution, AnRvalueOnlyInlineSchedulerCanDeliverAnAdmittedResult) {
  const auto caller = std::this_thread::get_id();
  auto result = stdexec::sync_wait(
      stdexec::then(libtmux::command_sender(RvalueScheduler{}, *server, *runtime,
                                            {"display-message", "-p", "inline"}),
                    [&](std::string output) {
                      EXPECT_NE(std::this_thread::get_id(), caller);
                      return output;
                    }));
  ASSERT_TRUE(result);
  EXPECT_EQ(std::get<0>(*result), "inline\n");
}

} // namespace
