#include "async_runtime_internal.hpp"

LIBTMUX_NAMESPACE_BEGIN

using detail::async_runtime::accepted_internal_failure;
using detail::async_runtime::ActiveObserverDisposition;
using detail::async_runtime::ActiveReadinessWait;
using detail::async_runtime::immediate_failure;
using detail::async_runtime::Observation;
using detail::async_runtime::ObserverLeg;
using detail::async_runtime::ObserverRecord;
using detail::async_runtime::ResultHooks;
using detail::async_runtime::RuntimeLease;
using detail::async_runtime::RuntimeLedger;
using detail::async_runtime::to_ready_status;
#if !defined(_WIN32)
using detail::async_runtime::consume_runtime_action_failure;
using detail::async_runtime::consume_runtime_start_failure;
using detail::async_runtime::consume_runtime_subscription_failure;
using detail::async_runtime::copy_runtime_launch_observer;
using detail::async_runtime::notify_runtime_completion_observer;
using detail::async_runtime::process_failure_kind;
using detail::async_runtime::use_windows_validation_for_test;
#endif

#if !defined(_WIN32)
using RuntimeRawReply = detail::ProcessReply;
#else
using RuntimeRawReply = std::string;
#endif

struct CommandOperation::State final {
  detail::Operation<std::string> result;
  detail::OperationCancellation<RuntimeRawReply> cancellation;
  std::shared_ptr<RuntimeLease> result_lease;

  ~State() {
    if (result_lease) {
      result_lease->finish_result();
    }
  }
};

struct CommandRuntime::State final {
  struct Task final {
    std::uint64_t id{};
    detail::Subscription<RuntimeRawReply> subscription;
  };

#if !defined(_WIN32)
  State(std::shared_ptr<RuntimeLedger> ledger,
        std::shared_ptr<detail::ProcessEngine> engine, std::size_t capacity)
      : ledger_{std::move(ledger)}, engine_{std::move(engine)} {
#else
  State(std::shared_ptr<RuntimeLedger> ledger,
        std::shared_ptr<detail::CommandEngine> engine, std::size_t capacity)
      : ledger_{std::move(ledger)}, engine_{std::move(engine)} {
#endif
    tasks_.reserve(capacity);
  }

  ~State() noexcept {
    try {
      static_cast<void>(close());
    } catch (...) {
      request_stop();
#if !defined(_WIN32)
      static_cast<void>(engine_->close());
#else
      engine_->close();
#endif
      {
        std::lock_guard lock{completion_mutex_};
        finish_completion_thread_ = true;
        completion_wake_ = true;
      }
      completion_ready_.notify_all();
      if (completion_thread_.joinable()) {
        completion_thread_.join();
      }
    }
  }

  void start_completion_thread() {
    completion_thread_ = std::thread{[this] { completion_loop(); }};
  }

  using Checked = std::optional<
      expected<std::optional<support::versions::EndpointVersion>, CommandFailure>>;

  using Submission = expected<std::unique_ptr<CommandOperation::State>, CommandFailure>;

  [[nodiscard]] Submission submit(const std::shared_ptr<const detail::Backend>& backend,
                                  CommandRequest command,
                                  std::optional<std::chrono::milliseconds> timeout,
                                  std::optional<std::size_t> output_limit,
                                  detail::CommandCompletion* completion = nullptr) {
    Checked checked;
    // One budget for the whole submission: the version probe takes what it
    // needs and the command gets what is left, so a call given 200 ms is over
    // in about 200 ms rather than 200 ms per phase.
    const detail::Deadline budget = detail::Deadline::within(
        timeout.has_value() ? timeout
                            : (backend ? backend->policy().timeout : std::nullopt));
#if !defined(_WIN32)
    // Asking the daemon for its release can launch a probe and wait for it, so
    // it is asked before the submission lock is taken, bounded by this
    // command's own deadline: a daemon that does not answer holds up the
    // caller that asked about it and nobody else.
    if (const auto subprocess =
            std::dynamic_pointer_cast<const detail::SubprocessBackend>(backend);
        subprocess && !command.empty()) {
      checked = subprocess->check_command(command, budget.remaining());
    }
#endif
    return submit_checked(backend, std::move(command), budget, output_limit,
                          std::move(checked), completion);
  }

  [[nodiscard]] Submission submit_checked(
      const std::shared_ptr<const detail::Backend>& backend, CommandRequest command,
      const detail::Deadline& budget, std::optional<std::size_t> output_limit,
      [[maybe_unused]] Checked checked, detail::CommandCompletion* completion) {
    // The submission lock makes preflight, admission, engine submission, and task
    // registration one transaction. Refusals before lease admission own no runtime
    // slot. Once the engine accepts a command, later setup failures complete the
    // returned operation because the transport may already have run. Registering
    // the subscription before releasing this lock preserves transport-entry order
    // across concurrent callers.
    std::lock_guard submission_lock{submission_mutex_};
    const auto refuse = [this](CommandFailure failure) -> Submission {
      ledger_->refuse();
      return unexpected(std::move(failure));
    };

    if (!ledger_->accepting()) {
      return refuse(
          immediate_failure(FailureKind::cancelled,
                            "the command runtime stopped before this was admitted"));
    }
    if (command.empty()) {
      return refuse(immediate_failure(FailureKind::validation,
                                      "an asynchronous command cannot be empty"));
    }
    const auto subprocess =
        std::dynamic_pointer_cast<const detail::SubprocessBackend>(backend);
    if (!subprocess) {
      return refuse(
          immediate_failure(FailureKind::unsupported,
                            "this backend has no cooperative asynchronous transport"));
    }
    auto preflight = subprocess->async_preflight();
    if (!preflight.has_value()) {
      return refuse(std::move(preflight.error()));
    }

    const ExecutionPolicy& policy = subprocess->policy();
    const auto deadline = budget.remaining();
    const auto allowed = output_limit.has_value() ? output_limit : policy.output_limit;
    detail::ProcessRequest request;
    detail::ProcessValidationResult validation;
    try {
#if defined(_WIN32)
      request = subprocess->build_request(command, std::nullopt, deadline, allowed);
#else
      if (!checked.has_value()) {
        return refuse(immediate_failure(FailureKind::unsupported,
                                        "the daemon was not checked for this command"));
      }
      if (!checked->has_value()) {
        return refuse(std::move(checked->error()));
      }
      auto prepared = subprocess->assemble_request(command, std::nullopt, deadline,
                                                   allowed, **checked,
                                                   /*allow_noop=*/false);
      request = std::move(prepared.request);
#endif
#if defined(_WIN32)
      constexpr auto validation_mode = detail::ProcessValidationMode::windows;
#else
      const auto validation_mode = use_windows_validation_for_test()
                                       ? detail::ProcessValidationMode::windows
                                       : detail::ProcessValidationMode::posix;
#endif
      validation = detail::validate_process_request(request, validation_mode);
    } catch (const std::bad_alloc&) {
      return refuse(immediate_failure(FailureKind::pipe, "preflight failed"));
    }
    switch (validation.failure) {
    case detail::ProcessValidationFailure::none:
      break;
    case detail::ProcessValidationFailure::structure:
      return refuse(immediate_failure(
          FailureKind::validation,
          "an asynchronous command contains a value that cannot be executed"));
    case detail::ProcessValidationFailure::malformed_utf8:
      return refuse(immediate_failure(
          FailureKind::validation,
          "an asynchronous Windows command contains malformed UTF-8"));
    case detail::ProcessValidationFailure::command_line_too_long:
      return refuse(immediate_failure(
          FailureKind::validation,
          "an asynchronous Windows command line exceeds 32,767 wide characters"));
    }
    if (ledger_->full()) {
      return refuse(immediate_failure(
          FailureKind::overloaded,
          "the command runtime has more work in flight than it accepts"));
    }
    auto lease = std::make_shared<RuntimeLease>(ledger_);
    auto result =
        detail::make_operation<std::string>(std::make_shared<ResultHooks>(lease));
    // If setup fails after admission, losing internal bookkeeping cannot prove
    // that the raw transport did not execute.
    result.source.mark_dispatching();
    // Roll back the subscription before source destruction can publish a result.
    auto result_source = std::make_shared<detail::OperationSource<std::string>>(
        std::move(result.source));
    std::unique_ptr<CommandOperation::State> operation_state;
    detail::Subscription<std::string> result_subscription;
    if (completion) {
      result_subscription =
          std::move(result.operation)
              .subscribe(
                  completions_,
                  [completion](detail::CommandCompletion::Result answer) noexcept {
                    completion->finish(std::move(answer));
                  });
      if (!result_subscription.registered()) {
        return refuse(immediate_failure(
            FailureKind::pipe, "the runtime could not subscribe to the result"));
      }
    } else {
      operation_state = std::make_unique<CommandOperation::State>();
      operation_state->result = std::move(result.operation);
      operation_state->result_lease = lease;
    }
#if !defined(_WIN32)
    const std::size_t allowed_bytes = request.capture_limit;
#endif

    auto observer = subprocess->command_observer();
    std::shared_ptr<Observation> observation;
    std::optional<detail::CompletionToken> observer_token;
    detail::WeakCompletionMailbox observer_mailbox;
    if (observer.has_value()) {
      observation = std::make_shared<Observation>(
          Observation{.callback = std::move(*observer),
                      .command = detail::rendered_command(command),
                      .argv = detail::redacted_argv(command),
                      .failure = accepted_internal_failure(
                          "the runtime could not translate this command result"),
                      .failed = false});
      const auto token = observers_.next_token();
      observer_mailbox = observers_.mailbox();
      observer_token = token;
    }

    const std::uint64_t id = next_task_;

#if !defined(_WIN32)
    detail::OperationCallback<detail::ProcessReply> callback{
        [this, id, subprocess, command = std::move(command), allowed_bytes,
         source = result_source, lease, observation, observer_mailbox, observer_token,
         conversion_failure = accepted_internal_failure(
             "the runtime could not translate this command result")](
            detail::OperationResult<detail::ProcessReply> reply) mutable {
          try {
            expected<std::string, CommandFailure> answer =
                !reply.has_value()
                    ? subprocess->interpret_failure_unobserved(command,
                                                               std::move(reply.error()))
                    : subprocess->interpret_unobserved(command, allowed_bytes,
                                                       *std::move(reply));
            finish_completion(id, *source, lease, observation, observer_mailbox,
                              observer_token, std::move(answer));
            return;
          } catch (...) {
          }
          finish_completion(id, *source, lease, observation, observer_mailbox,
                            observer_token, unexpected(std::move(conversion_failure)));
        }};
#else
    detail::OperationCallback<std::string> callback{
        [this, id, source = result_source, lease, observation, observer_mailbox,
         observer_token](detail::OperationResult<std::string> answer) mutable {
          finish_completion(id, *source, lease, observation, observer_mailbox,
                            observer_token, std::move(answer));
        }};
#endif

    if (observation && observer_token.has_value()) {
      const bool registered = observers_.register_record(
          *observer_token, ObserverRecord{observation, lease});
      if (!registered) {
        return refuse(immediate_failure(
            FailureKind::cancelled,
            "the command runtime stopped before observation was registered"));
      }
    }

    lease->admit(observation != nullptr);
    result_subscription.release_to_queue();
    ++next_task_;
    detail::Operation<RuntimeRawReply> running;
    try {
#if !defined(_WIN32)
      running = engine_->submit(std::move(request), [this, lease] {
        lease->finish_transport();
        notify_completion();
      });
#else
      running = engine_->submit(subprocess, std::move(command), deadline, allowed,
                                [this, lease] {
                                  lease->finish_transport();
                                  notify_completion();
                                });
#endif
    } catch (...) {
      lease->finish_transport();
      finish_completion(
          id, *result_source, lease, observation, observer_mailbox, observer_token,
          unexpected(accepted_internal_failure(
              "the runtime could not hand an accepted command to its engine")));
      return operation_state;
    }
    if (completion) {
      completion->bind_cancellation({running.cancellation().relay()});
    } else {
      operation_state->cancellation = running.cancellation();
    }

    bool subscription_registered = false;
    {
      std::lock_guard task_lock{tasks_mutex_};
      detail::Subscription<RuntimeRawReply> subscription;
      try {
#if !defined(_WIN32)
        if (consume_runtime_subscription_failure()) {
          throw 0;
        }
#endif
        subscription = std::move(running).subscribe(completions_, std::move(callback));
      } catch (...) {
      }
      if (subscription.registered()) {
        tasks_.push_back(Task{.id = id, .subscription = std::move(subscription)});
        subscription_registered = true;
      } else {
        static_cast<void>(subscription.request_cancel());
      }
    }
    if (!subscription_registered) {
      finish_completion(id, *result_source, lease, observation, observer_mailbox,
                        observer_token,
                        unexpected(accepted_internal_failure(
                            "the runtime could not track an accepted command")));
      return operation_state;
    }
    notify_completion();
    return operation_state;
  }

  void request_stop() noexcept {
    {
      std::lock_guard submission_lock{submission_mutex_};
      ledger_->stop();
    }
    {
      std::lock_guard task_lock{tasks_mutex_};
      for (const auto& task : tasks_) {
        static_cast<void>(task.subscription.request_cancel());
      }
    }
    engine_->request_stop();
  }

  [[nodiscard]] CommandRuntimeShutdown close() {
    for (;;) {
      std::unique_lock lifecycle_lock{lifecycle_mutex_};
      if (terminal_) {
        return terminal_report_;
      }
      if (close_joining_) {
        lifecycle_ready_.wait(lifecycle_lock,
                              [this] { return terminal_ || !close_joining_; });
        continue;
      }
      close_joining_ = true;
      break;
    }

    bool transports_stopped = true;
    try {
      request_stop();
      {
        // Runs even if a step below throws, so a `wait_ready` caller is
        // always woken and fully drained before `~State` can free the
        // object its `ActiveReadinessWait` still references.
        FinishReadinessWaits finish_readiness_waits{*this};
#if !defined(_WIN32)
        const auto engine_report = engine_->close();
        transports_stopped = engine_report.complete;
        if (consume_runtime_action_failure(
                detail::RuntimeFailurePoint::engine_shutdown)) {
          transports_stopped = false;
        }
        if (!transports_stopped) {
          store_lifecycle_failure(accepted_internal_failure(
              "the process runtime could not retire every accepted child"));
        }
#else
        engine_->close();
#endif
#if !defined(_WIN32)
        if (consume_runtime_action_failure(detail::RuntimeFailurePoint::close)) {
          throw detail::RuntimeFailurePoint::close;
        }
#endif
        {
          std::lock_guard completion_lock{completion_mutex_};
          finish_completion_thread_ = true;
          completion_wake_ = true;
        }
        completion_ready_.notify_all();
        if (completion_thread_.joinable()) {
          completion_thread_.join();
        }
      }

      const auto final_snapshot = ledger_->snapshot();
      CommandRuntimeShutdown report{
          .pending_results = final_snapshot.pending_results,
          .pending_observers = final_snapshot.pending_observers,
          .transports_stopped = transports_stopped,
          .safe_to_unload = transports_stopped &&
                            final_snapshot.pending_results == 0U &&
                            final_snapshot.pending_observers == 0U &&
                            active_readiness_waiters_.load() == 0U &&
                            active_observer_dispositions_.load() == 0U,
          .failure = lifecycle_failure()};
      {
        std::lock_guard lifecycle_lock{lifecycle_mutex_};
        terminal_report_ = report;
        terminal_ = true;
        close_joining_ = false;
      }
      lifecycle_ready_.notify_all();
      return report;
    } catch (...) {
      {
        std::lock_guard lifecycle_lock{lifecycle_mutex_};
        close_joining_ = false;
      }
      lifecycle_ready_.notify_all();
      throw;
    }
  }

  [[nodiscard]] CommandRuntimeSnapshot snapshot() const noexcept {
    return ledger_->snapshot();
  }

  [[nodiscard]] ReadyStatus wait_ready(std::chrono::steady_clock::time_point deadline) {
    const ActiveReadinessWait active{active_readiness_waiters_, readiness_wait_mutex_,
                                     readiness_wait_idle_};
    return to_ready_status(observers_.wait_ready(deadline));
  }

  [[nodiscard]] std::size_t dispatch_ready() {
    const ActiveObserverDisposition active{active_observer_dispositions_};
    return observers_.run_ready();
  }

  [[nodiscard]] std::size_t discard_ready() {
    const ActiveObserverDisposition active{active_observer_dispositions_};
    return observers_.discard_ready();
  }

  [[nodiscard]] int ready_fd() const noexcept { return observers_.ready_fd(); }

private:
  class FinishReadinessWaits final {
  public:
    explicit FinishReadinessWaits(State& state) noexcept : state_{state} {}
    ~FinishReadinessWaits() {
      state_.observers_.finish();
      state_.wait_for_idle_readiness_waiters();
    }
    FinishReadinessWaits(const FinishReadinessWaits&) = delete;
    FinishReadinessWaits& operator=(const FinishReadinessWaits&) = delete;

  private:
    State& state_;
  };

  void wait_for_idle_readiness_waiters() noexcept {
    std::unique_lock lock{readiness_wait_mutex_};
    readiness_wait_idle_.wait(
        lock, [this] { return active_readiness_waiters_.load() == 0U; });
  }

  void notify_completion() noexcept {
    {
      std::lock_guard lock{completion_mutex_};
      completion_wake_ = true;
    }
    completion_ready_.notify_one();
  }

  void completion_loop() noexcept {
    for (;;) {
      {
        std::unique_lock lock{completion_mutex_};
        completion_ready_.wait(
            lock, [this] { return completion_wake_ || finish_completion_thread_; });
        completion_wake_ = false;
      }
      try {
#if !defined(_WIN32)
        if (consume_runtime_action_failure(
                detail::RuntimeFailurePoint::completion_queue)) {
          throw detail::RuntimeFailurePoint::completion_queue;
        }
#endif
        static_cast<void>(completions_.run_ready());
      } catch (...) {
        store_lifecycle_failure(
            accepted_internal_failure("the runtime completion queue failed"));
        std::lock_guard lock{completion_mutex_};
        completion_wake_ = true;
      }
      bool finishing = false;
      {
        std::lock_guard completion_lock{completion_mutex_};
        // A transport callback can have queued its sender's result in this pass.
        finishing = finish_completion_thread_ && !completion_wake_;
      }
      std::lock_guard task_lock{tasks_mutex_};
      if (finishing && tasks_.empty()) {
        return;
      }
    }
  }

  void finish_completion(std::uint64_t id, detail::OperationSource<std::string>& source,
                         const std::shared_ptr<RuntimeLease>& lease,
                         const std::shared_ptr<Observation>& observation,
                         const detail::WeakCompletionMailbox& observer_mailbox,
                         std::optional<detail::CompletionToken> observer_token,
                         expected<std::string, CommandFailure> answer) noexcept {
    const auto publication_failure =
        accepted_internal_failure("the runtime could not publish a command result");
    try {
      if (observation) {
        observation->failed = !answer.has_value();
        observation->elapsed = std::chrono::steady_clock::now() - observation->started;
        if (!answer.has_value()) {
          observation->failure = answer.error();
        }
      }
#if !defined(_WIN32)
      if (consume_runtime_action_failure(
              detail::RuntimeFailurePoint::result_publication)) {
        throw detail::RuntimeFailurePoint::result_publication;
      }
#endif
      static_cast<void>(source.publish(std::move(answer)));
    } catch (...) {
      if (observation) {
        observation->failed = true;
        try {
          observation->failure = publication_failure;
        } catch (...) {
        }
      }
      try {
        static_cast<void>(
            source.publish(unexpected(CommandFailure{publication_failure})));
      } catch (...) {
      }
      store_lifecycle_failure(publication_failure);
    }
    source.retire();
    bool observer_ready = true;
    if (observer_token.has_value()) {
#if !defined(_WIN32)
      observer_ready = !consume_runtime_action_failure(
                           detail::RuntimeFailurePoint::observer_enqueue) &&
                       observer_mailbox.enqueue(*observer_token);
#else
      observer_ready = observer_mailbox.enqueue(*observer_token);
#endif
      if (!observer_ready) {
        store_lifecycle_failure(accepted_internal_failure(
            "the runtime could not queue a command observation"));
      }
    }
    if (observer_ready) {
      lease->complete();
#if !defined(_WIN32)
      notify_runtime_completion_observer();
#endif
    }
    {
      std::lock_guard task_lock{tasks_mutex_};
      const auto found =
          std::ranges::find(tasks_, id, [](const Task& task) { return task.id; });
      if (found != tasks_.end()) {
        tasks_.erase(found);
      }
    }
    notify_completion();
  }

  void store_lifecycle_failure(const CommandFailure& failure) noexcept {
    try {
      std::lock_guard lock{failure_mutex_};
      if (!lifecycle_failure_.has_value()) {
        lifecycle_failure_ = failure;
      }
    } catch (...) {
    }
  }

  [[nodiscard]] std::optional<CommandFailure> lifecycle_failure() const {
    std::lock_guard lock{failure_mutex_};
    return lifecycle_failure_;
  }

  std::shared_ptr<RuntimeLedger> ledger_;
  detail::CompletionQueue observers_;
  detail::CompletionQueue completions_;

  std::mutex submission_mutex_;
  std::uint64_t next_task_{};

  std::mutex tasks_mutex_;
  std::vector<Task> tasks_;

  std::mutex completion_mutex_;
  std::condition_variable completion_ready_;
  bool completion_wake_{};
  bool finish_completion_thread_{};

  std::mutex lifecycle_mutex_;
  std::condition_variable lifecycle_ready_;
  bool close_joining_{};
  bool terminal_{};
  CommandRuntimeShutdown terminal_report_{};

  mutable std::mutex failure_mutex_;
  std::optional<CommandFailure> lifecycle_failure_;
  std::atomic_size_t active_observer_dispositions_{};

  std::mutex readiness_wait_mutex_;
  std::condition_variable readiness_wait_idle_;
  std::atomic_size_t active_readiness_waiters_{};

#if !defined(_WIN32)
  std::shared_ptr<detail::ProcessEngine> engine_;
#else
  std::shared_ptr<detail::CommandEngine> engine_;
#endif
  std::thread completion_thread_;
};

CommandRuntime::CommandRuntime(std::unique_ptr<State> state) noexcept
    : state_{std::move(state)} {}

expected<CommandRuntime, CommandFailure>
CommandRuntime::start(CommandRuntimeConfig config) {
  if (config.capacity == 0U) {
    return unexpected(immediate_failure(
        FailureKind::validation, "the command runtime capacity must be positive"));
  }
#if !defined(_WIN32)
  if (consume_runtime_start_failure()) {
    return unexpected(immediate_failure(
        FailureKind::pipe, "the command runtime could not start its threads"));
  }
#endif
  try {
    auto ledger = std::make_shared<RuntimeLedger>(config.capacity);
#if !defined(_WIN32)
    auto engine = detail::ProcessEngine::start(
        detail::EngineConfig{.operation_limit = config.capacity,
                             .admission_gate = {},
                             .launch_observer = copy_runtime_launch_observer()});
    if (!engine.has_value()) {
      return unexpected(
          CommandFailure{.kind = process_failure_kind(engine.error().kind),
                         .delivery = engine.error().delivery,
                         .exit_code = 0,
                         .diagnostic = std::move(engine.error().diagnostic)});
    }
#else
    auto engine = detail::CommandEngine::start(detail::CommandEngineConfig{
        .operation_limit = config.capacity, .worker_count = 2U});
    if (!engine.has_value()) {
      return unexpected(std::move(engine.error()));
    }
#endif
    auto state =
        std::make_unique<State>(std::move(ledger), *std::move(engine), config.capacity);
    state->start_completion_thread();
    return CommandRuntime{std::move(state)};
  } catch (const std::exception& failure) {
    return unexpected(immediate_failure(
        FailureKind::pipe, "the command runtime could not start its threads: " +
                               std::string{failure.what()}));
  } catch (...) {
    return unexpected(immediate_failure(
        FailureKind::pipe, "the command runtime could not start its threads"));
  }
}

CommandRuntime::CommandRuntime(CommandRuntime&&) noexcept = default;
CommandRuntime& CommandRuntime::operator=(CommandRuntime&&) noexcept = default;
CommandRuntime::~CommandRuntime() = default;

void CommandRuntime::request_stop() noexcept {
  if (state_) {
    state_->request_stop();
  }
}

CommandRuntimeShutdown CommandRuntime::close() {
  if (!state_) {
    return CommandRuntimeShutdown{.pending_results = 0U,
                                  .pending_observers = 0U,
                                  .transports_stopped = true,
                                  .safe_to_unload = true,
                                  .failure = {}};
  }
  return state_->close();
}

CommandRuntimeSnapshot CommandRuntime::snapshot() const noexcept {
  if (!state_) {
    return {};
  }
  return state_->snapshot();
}

ReadyStatus CommandRuntime::wait_ready(std::chrono::steady_clock::time_point deadline) {
  return state_ ? state_->wait_ready(deadline) : ReadyStatus::closed;
}

ReadyStatus CommandRuntime::wait_ready_for(std::chrono::milliseconds timeout) {
  return wait_ready(detail::Deadline::within(timeout).time_point());
}

std::size_t CommandRuntime::dispatch_ready() {
  return state_ ? state_->dispatch_ready() : 0U;
}

std::size_t CommandRuntime::discard_ready() {
  return state_ ? state_->discard_ready() : 0U;
}

int CommandRuntime::ready_fd() const noexcept {
  return state_ ? state_->ready_fd() : -1;
}

CommandOperation::CommandOperation(std::unique_ptr<State> state) noexcept
    : state_{std::move(state)} {}

CommandOperation::CommandOperation(CommandOperation&&) noexcept = default;
CommandOperation& CommandOperation::operator=(CommandOperation&&) noexcept = default;
CommandOperation::~CommandOperation() = default;

expected<std::string, CommandFailure> CommandOperation::wait() && {
  if (!state_) {
    return unexpected(immediate_failure(FailureKind::validation,
                                        "this operation has been waited on"));
  }
  auto state = std::move(state_);
  return detail::sync_wait(std::move(state->result));
}

std::function<void()> CommandOperation::cancellation_callback() const {
  auto relay =
      state_ ? state_->cancellation : detail::OperationCancellation<RuntimeRawReply>{};
  return [relay = std::move(relay)] { static_cast<void>(relay.request_cancel()); };
}

expected<bool, CommandFailure>
CommandOperation::wait_until(std::chrono::steady_clock::time_point deadline) const {
  if (!state_) {
    return unexpected(
        immediate_failure(FailureKind::validation,
                          "this operation was consumed, detached, or moved from"));
  }
  return state_->result.wait_until(deadline);
}

expected<bool, CommandFailure>
CommandOperation::wait_for(std::chrono::milliseconds timeout) const {
  return wait_until(detail::Deadline::within(timeout).time_point());
}

void CommandOperation::detach() && noexcept { state_.reset(); }

bool CommandOperation::request_cancel() {
  return state_ && state_->cancellation.request_cancel();
}

expected<CommandOperation, CommandFailure>
Server::try_submit(CommandRuntime& runtime, CommandRequest command,
                   std::optional<std::chrono::milliseconds> timeout,
                   std::optional<std::size_t> output_limit) const {
  if (!runtime.state_) {
    return unexpected(immediate_failure(FailureKind::validation,
                                        "this command runtime has been moved from"));
  }
  auto submitted =
      runtime.state_->submit(backend_, std::move(command), timeout, output_limit);
  if (!submitted) {
    return unexpected(std::move(submitted.error()));
  }
  return CommandOperation{std::move(*submitted)};
}

void detail::CommandCancellation::operator()() const noexcept {
  if (relay) {
    static_cast<void>(relay->request_cancel());
  }
}

std::optional<CommandFailure>
detail::CommandCompletion::submit(const Server& server, CommandRuntime& runtime,
                                  CommandRequest command,
                                  CommandCompletion& completion) {
  if (!runtime.state_) {
    return immediate_failure(FailureKind::validation,
                             "this command runtime has been moved from");
  }
  auto submitted =
      runtime.state_->submit(server.backend_, std::move(command), {}, {}, &completion);
  if (!submitted) {
    return std::move(submitted.error());
  }
  return std::nullopt;
}

LIBTMUX_NAMESPACE_END
