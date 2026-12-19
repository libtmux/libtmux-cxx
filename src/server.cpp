#include "libtmux/server.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/error.hpp"
#include "libtmux/format.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "acquire.hpp"
#include "backend.hpp"
#include "deadline.hpp"
#include "environment.hpp"
#include "path.hpp"
#include "psmux.hpp"
#include "support_capabilities.hpp"
#include "support_commands.hpp"
#include "support_versions.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace {

[[nodiscard]] bool
refuses_feature(const std::shared_ptr<const detail::Backend>& backend,
                ServerFeature feature) noexcept {
  return backend != nullptr && backend->capabilities().refuses(feature);
}

[[nodiscard]] expected<std::string, CommandFailure>
run_with_policy(const std::shared_ptr<const detail::Backend>& backend,
                const CommandRequest& command) {
  const ExecutionPolicy& policy = backend->policy();
  return backend->run(command, policy.timeout, policy.output_limit);
}

[[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure>
show_options_table(const std::shared_ptr<const detail::Backend>& backend,
                   std::vector<std::string> request, std::string_view target) {
  if (!target.empty()) {
    request.emplace_back("-t");
    request.emplace_back(target);
  }
  auto output = run_with_policy(backend, request);
  if (!output.has_value()) {
    return unexpected(output.error());
  }
  return parse_options(*output);
}

[[nodiscard]] ConnectionOptions
routed_control_options(ConnectionOptions options, std::string socket_path,
                       std::string session, const std::filesystem::path& tmux_binary) {
  options.socket_path = std::move(socket_path);
  options.session_name = std::move(session);
  // The Server's executable, unless this caller named one here — `tmux`
  // included — so a Server pinned to a particular tmux does not open a
  // connection to whatever `PATH` finds.
  if (!options.tmux_binary.has_value()) {
    options.tmux_binary = tmux_binary;
  }
  return options;
}

// A command run for its effect: its output is not a result.
expected<void, CommandFailure> applied(expected<std::string, CommandFailure> reply) {
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  return {};
}

[[nodiscard]] CommandFailure unsupported_psmux_state(std::string_view operation) {
  return CommandFailure{.kind = FailureKind::unsupported,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = "psmux cannot provide " + std::string{operation} +
                                      " through the typed API"};
}

#if defined(_WIN32)
[[nodiscard]] bool unavailable_candidate(const CommandFailure& failure) noexcept {
  return failure.kind == FailureKind::missing ||
         (failure.kind == FailureKind::refused &&
          libtmux_psmux::missing_session(failure.diagnostic));
}

[[nodiscard]] CommandFailure no_sessions() {
  return CommandFailure{.kind = FailureKind::refused,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "the server has no sessions"};
}

[[nodiscard]] ExecutionPolicy
remaining_policy(const ExecutionPolicy& policy,
                 std::chrono::steady_clock::time_point started) {
  ExecutionPolicy result = policy;
  if (!policy.timeout.has_value()) {
    return result;
  }
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - started);
  result.timeout = elapsed < *policy.timeout ? *policy.timeout - elapsed
                                             : std::chrono::milliseconds{0};
  return result;
}

[[nodiscard]] expected<std::vector<Session>, CommandFailure>
exact_psmux_sessions(const std::shared_ptr<const detail::Backend>& backend,
                     const ExecutionPolicy& policy,
                     std::chrono::steady_clock::time_point started) {
  auto candidates = detail::list_entities<Session>(backend, {"list-sessions"}, {},
                                                   remaining_policy(policy, started));
  if (!candidates.has_value()) {
    return unexpected(candidates.error());
  }

  std::vector<Session> exact;
  exact.reserve(candidates->size());
  for (const Session& candidate : *candidates) {
    auto call_policy = remaining_policy(policy, started);
    auto belongs = backend->session_belongs(candidate.id().str(), candidate.name(),
                                            call_policy.timeout);
    if (!belongs.has_value()) {
      if (unavailable_candidate(belongs.error())) {
        continue;
      }
      return unexpected(belongs.error());
    }
    if (!*belongs) {
      continue;
    }

    const std::string_view candidate_id =
        detail::EntityFieldAccess::read(candidate, Session::Field::id);
    auto refreshed = detail::describe<Session>(
        backend, ":", candidate_id, {.id = candidate_id, .name = candidate.name()},
        remaining_policy(policy, started));
    if (!refreshed.has_value()) {
      if (unavailable_candidate(refreshed.error())) {
        continue;
      }
      return unexpected(refreshed.error());
    }
    if (std::ranges::any_of(exact, [&](const Session& retained) {
          return retained.id() == refreshed->id();
        })) {
      return unexpected(
          CommandFailure{.kind = FailureKind::refused,
                         .delivery = DeliveryStatus::replied,
                         .exit_code = 0,
                         .diagnostic = "psmux reported one session ID more than once"});
    }
    exact.push_back(*std::move(refreshed));
  }
  return exact;
}

#endif

} // namespace

namespace detail {

Server server_over(std::shared_ptr<const Backend> backend) {
  return Server{std::move(backend)};
}

} // namespace detail

namespace {

CommandFailure rejected_selector(std::string_view selector, SocketError error) {
  return CommandFailure{
      .kind = error == SocketError::path_unsupported ? FailureKind::unsupported
                                                     : FailureKind::validation,
      .delivery = DeliveryStatus::not_started,
      .exit_code = 0,
      .diagnostic = std::string{to_string(error)} + ": " + std::string{selector}};
}

// The selector for a handle whose caller named no socket. A variable chooses
// one; with neither set the selector is empty and tmux picks the server, so the
// one `TMUX` names inside tmux and its default socket elsewhere. The refusal
// names the variable and never its value.
expected<std::vector<std::string>, CommandFailure> default_selector() {
  const auto chosen = socket_from_environment();
  if (chosen.source == SocketSource::name_variable) {
    if (auto invalid = libtmux_psmux::invalid_socket_name(chosen.value);
        invalid.has_value()) {
      return unexpected(
          CommandFailure{.kind = FailureKind::validation,
                         .delivery = DeliveryStatus::not_started,
                         .exit_code = 0,
                         .diagnostic = std::string{to_string(chosen.source)} +
                                       " is not a socket name psmux accepts"});
    }
  }
  auto arguments = chosen.arguments();
  if (!arguments.has_value()) {
    return unexpected(
        CommandFailure{.kind = arguments.error() == SocketError::path_unsupported
                                   ? FailureKind::unsupported
                                   : FailureKind::validation,
                       .delivery = DeliveryStatus::not_started,
                       .exit_code = 0,
                       .diagnostic = std::string{to_string(chosen.source)} + ": " +
                                     std::string{to_string(arguments.error())}});
  }
  return *std::move(arguments);
}

expected<Server, CommandFailure> subprocess_server(std::vector<std::string> connection,
                                                   CommandObserver observer,
                                                   ExecutionPolicy policy) {
  auto backend = detail::SubprocessBackend::open(std::move(connection),
                                                 std::move(observer), policy);
  if (!backend.has_value()) {
    return unexpected(std::move(backend.error()));
  }
  return detail::server_over(*std::move(backend));
}

expected<Server, CommandFailure>
startable_subprocess_server(std::vector<std::string> connection,
                            std::optional<std::filesystem::path> configuration,
                            CommandObserver observer, ExecutionPolicy policy) {
  std::optional<std::string> configuration_text;
  if (configuration.has_value()) {
    configuration_text = configuration->string();
  }
  auto backend = detail::SubprocessBackend::open_startable(
      std::move(connection), std::move(configuration_text), std::move(observer),
      policy);
  if (!backend.has_value()) {
    return unexpected(std::move(backend.error()));
  }
  return detail::server_over(*std::move(backend));
}

} // namespace

namespace {

using support::versions::EndpointVersion;
using support::versions::probe_report;
using support::versions::read_report;
using support::versions::require_supported;
using support::versions::version_check_failure;
using support::versions::version_marker;

// Adapts a caller-supplied executor to the private backend interface.
//
// Every virtual the executor does not answer keeps its `Backend` default,
// which is the point of the narrow seam: `run_in_session`, `session_belongs`,
// batching and attach preparation stay the library's business rather than
// becoming a promise a custom transport has to keep.
class ExecutorBackend final : public detail::Backend {
public:
  ExecutorBackend(std::shared_ptr<const CommandExecutor> executor,
                  ExecutorOptions options, CommandObserver observer,
                  const ExecutionPolicy& policy, BackendKind kind = BackendKind::custom)
      : Backend{std::move(observer), policy}, executor_{std::move(executor)},
        options_{std::move(options)}, kind_{kind} {}

  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const override {
    // One deadline for the call: the version probe is paid out of it and the
    // command gets what is left.
    const auto deadline = detail::Deadline::within(timeout);
    if (options_.implementation != ServerImplementation::psmux) {
      if (command.empty()) {
        return report_failure(
            command,
            version_check_failure(FailureKind::validation,
                                  "a tmux command needs at least a command name"));
      }
      const std::string& name = command.arguments().front().value();
      const bool diagnostic = command.size() == 1U && (name == "-V" || name == "-h");
      if (!diagnostic && name.starts_with('-')) {
        return report_failure(
            command, version_check_failure(FailureKind::validation,
                                           "'" + name +
                                               "' is a tmux client flag; commands are "
                                               "dispatched by name"));
      }
      if (!diagnostic) {
        if (auto checked = check_version(deadline.remaining()); !checked.has_value()) {
          return report_failure(command, std::move(checked.error()));
        }
        if (deadline.expired()) {
          return report_failure(command,
                                detail::Deadline::exhausted("the version check"));
        }
        // The executor reaches a daemon the library did not launch, and a
        // literal command meets the same gates there as on a launched one.
        Version known;
        {
          const std::lock_guard guard{version_cache_mutex_};
          known = checked_version_;
        }
        if (auto refusal = support::commands::refuse_literal(detail::wire_argv(command),
                                                             known, true)) {
          return report_failure(command, std::move(*refusal));
        }
      }
    }
    // A daemon read from the executable's executor, rather than declared for it,
    // is held to by the same fence a launched command carries, so a daemon
    // replaced behind the executor fails the command list unrun instead of
    // inheriting this version check.
    std::string fenced_token;
    {
      const std::lock_guard guard{version_cache_mutex_};
      fenced_token = fence_token_;
    }
    const CommandRequest* sent = &command;
    CommandRequest fenced;
    if (!fenced_token.empty()) {
      // The fence ends in the separator, which only a batch can write.
      auto fence_words = support::versions::version_fence(fenced_token, fence_marker_);
      fence_words.pop_back();
      CommandRequest fence;
      for (const detail::Argument& argument : fence_words) {
        fence.push_back(argument.value);
      }
      CommandBatch fenced_batch;
      static_cast<void>(fenced_batch.add(std::move(fence)));
      static_cast<void>(fenced_batch.add(command));
      fenced = fenced_batch.request();
      sent = &fenced;
    }
    const auto started = std::chrono::steady_clock::now();
    auto answer = executor_->run(*sent, deadline.remaining(), output_limit);
    if (!answer.has_value() && !fenced_token.empty() &&
        answer.error().diagnostic.find("unknown command: " + fence_marker_) !=
            std::string::npos) {
      {
        const std::lock_guard guard{version_cache_mutex_};
        checked_ = false;
        fence_token_.clear();
      }
      return report_failure(command, support::versions::replaced_daemon());
    }
    // The executor wrote this text and may have quoted an argument back.
    if (!answer.has_value()) {
      answer = unexpected(redact(std::move(answer.error()), command));
    }
    const auto elapsed = std::chrono::steady_clock::now() - started;
    if (const auto observer = command_observer(); observer.has_value()) {
      const std::string rendered = detail::rendered_command(command);
      const std::vector<std::string> argv = detail::redacted_argv(command);
      (*observer)(
          CommandReport{.command = rendered,
                        .argv = argv,
                        .failure = answer.has_value() ? nullptr : &answer.error(),
                        .elapsed = elapsed});
    }
    return answer;
  }

  [[nodiscard]] const std::vector<std::string>& connection() const noexcept override {
    static const std::vector<std::string> none;
    return none;
  }

  [[nodiscard]] std::string_view socket_path() const noexcept override {
    return options_.socket_path;
  }

  [[nodiscard]] ServerCapabilities capabilities() const noexcept override {
    return ServerCapabilities{.implementation = options_.implementation,
                              .backend = kind_};
  }

  [[nodiscard]] expected<Version, CommandFailure> version() const override {
    {
      // The release checked earlier stands until a fence or a declared
      // version says otherwise, so asking is not another probe.
      const std::lock_guard guard{version_cache_mutex_};
      if (checked_) {
        return checked_version_;
      }
    }
    auto endpoint = endpoint_version(policy().timeout);
    if (!endpoint.has_value()) {
      return unexpected(std::move(endpoint.error()));
    }
    return endpoint->version;
  }

  [[nodiscard]] expected<void, CommandFailure> check_release() const override {
    return check_version(policy().timeout);
  }

private:
  // What the executor reaches: the version its options declare, otherwise what
  // the daemon behind it reports to the hook-free probe. The library cannot
  // fence a command it does not launch, so an executor that can be repointed
  // at another daemon owns that check.
  [[nodiscard]] expected<EndpointVersion, CommandFailure>
  endpoint_version(std::optional<std::chrono::milliseconds> timeout) const {
    if (options_.version.has_value()) {
      return EndpointVersion{.live = true,
                             .version = *options_.version,
                             .token = describe(*options_.version)};
    }
    const std::string marker = version_marker() + "-";
    auto probed =
        executor_->run(CommandRequest{{"run-shell", "-C", marker + "#{version}"}},
                       timeout, policy().output_limit);
    if (!probed.has_value()) {
      if (auto report = probe_report(probed.error().diagnostic, marker);
          report.has_value()) {
        return read_report(*report, true);
      }
      if (probed.error().exit_code == 1 &&
          support::versions::answers_like_before_three_two(probed.error().diagnostic)) {
        return unexpected(support::versions::before_three_two_failure());
      }
      return unexpected(std::move(probed.error()));
    }
    return unexpected(version_check_failure(
        FailureKind::unsupported,
        "the executor did not report a daemon version; name it in ExecutorOptions"));
  }

  // The spelling tmux prints for a declared version, so a refusal names the
  // build that was declared: `next-X.Y` and `X.Y-rcN` keep what makes them
  // development builds.
  [[nodiscard]] static std::string describe(const Version& version) {
    if (version.unbounded) {
      return "master";
    }
    std::string text = version.prerelease ? "next-" : "";
    text += std::to_string(version.major) + "." + std::to_string(version.minor);
    if (version.revision > 0U && version.revision <= 26U) {
      text.push_back(static_cast<char>('a' + (version.revision - 1U)));
    }
    if (version.candidate > 0U) {
      text += "-rc";
      if (version.candidate > 1U) {
        text += std::to_string(version.candidate);
      }
    }
    return text;
  }

  // Refuses a daemon below the floor before the executor is asked for anything
  // else. A psmux executor has its own versioning and is not checked here.
  [[nodiscard]] expected<void, CommandFailure>
  check_version(std::optional<std::chrono::milliseconds> timeout) const {
    if (options_.implementation == ServerImplementation::psmux) {
      return {};
    }
    const std::lock_guard guard{version_cache_mutex_};
    if (checked_) {
      return {};
    }
    auto endpoint = endpoint_version(timeout);
    if (!endpoint.has_value()) {
      return unexpected(std::move(endpoint.error()));
    }
    if (auto supported = require_supported(*endpoint); !supported.has_value()) {
      return unexpected(std::move(supported.error()));
    }
    checked_ = true;
    checked_version_ = endpoint->version;
    // Only a release the executor reported can be named in a fence; a declared
    // one has no exact spelling to compare with.
    fence_token_ = options_.version.has_value() ? std::string{} : endpoint->token;
    return {};
  }
  mutable std::mutex version_cache_mutex_;
  mutable bool checked_{false};
  mutable Version checked_version_{};
  mutable std::string fence_token_;
  const std::string fence_marker_{version_marker()};

  std::shared_ptr<const CommandExecutor> executor_;
  ExecutorOptions options_;
  BackendKind kind_;
};

// What a control client answers completely inside a command's guarded block:
// commands the typed surface issues that tmux cannot leave running after
// `%end`. Checked against tmux, where only the twelve `cmd-*.c` files that
// return `CMD_RETURN_WAIT` can defer. Left out on purpose, and launched instead:
// those twelve; anything acting on the client itself (`attach-session`,
// `detach-client`, `switch-client`, `refresh-client`), since a control client
// is one; and anything able to end the connection it is sent on (`kill-*`,
// `new-session`). Full names only, so an alias or an abbreviation launches too.
constexpr std::array kAnsweredInBlock{
    std::string_view{"capture-pane"},    std::string_view{"clear-history"},
    std::string_view{"copy-mode"},       std::string_view{"delete-buffer"},
    std::string_view{"join-pane"},       std::string_view{"last-window"},
    std::string_view{"link-window"},     std::string_view{"list-buffers"},
    std::string_view{"list-clients"},    std::string_view{"list-commands"},
    std::string_view{"list-panes"},      std::string_view{"list-sessions"},
    std::string_view{"list-windows"},    std::string_view{"move-window"},
    std::string_view{"new-window"},      std::string_view{"next-layout"},
    std::string_view{"next-window"},     std::string_view{"paste-buffer"},
    std::string_view{"pipe-pane"},       std::string_view{"previous-layout"},
    std::string_view{"previous-window"}, std::string_view{"rename-session"},
    std::string_view{"rename-window"},   std::string_view{"resize-pane"},
    std::string_view{"resize-window"},   std::string_view{"respawn-pane"},
    std::string_view{"rotate-window"},   std::string_view{"select-layout"},
    std::string_view{"select-pane"},     std::string_view{"select-window"},
    std::string_view{"send-keys"},       std::string_view{"set-buffer"},
    std::string_view{"set-environment"}, std::string_view{"set-hook"},
    std::string_view{"set-option"},      std::string_view{"show-environment"},
    std::string_view{"show-hooks"},      std::string_view{"show-options"},
    std::string_view{"swap-pane"},       std::string_view{"swap-window"},
    std::string_view{"unlink-window"}};

// Whether any flag cluster before `--` sets one of `flags`. Over-matches an
// option value that happens to look like a cluster, which only costs a launch.
[[nodiscard]] bool sets_flag(const std::vector<std::string>& argv,
                             std::string_view flags) {
  for (std::size_t index = 1; index < argv.size(); ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--") {
      return false;
    }
    if (argument.size() > 1U && argument.front() == '-' &&
        argument.find_first_of(flags) != std::string_view::npos) {
      return true;
    }
  }
  return false;
}

// `display-message` defers only under `-I`, and `split-window` only under `-I`
// or `-W` (`cmd-split-window.c`); as sent otherwise, their block is the answer.
[[nodiscard]] bool answered_in_block(const std::vector<std::string>& argv) {
  if (argv.empty()) {
    return false;
  }
  const std::string_view name = argv.front();
  if (name == "display-message") {
    return !sets_flag(argv, "I");
  }
  if (name == "split-window") {
    return !sets_flag(argv, "IW");
  }
  return std::ranges::find(kAnsweredInBlock, name) != kAnsweredInBlock.end();
}

// Splits a flattened batch at its separators. A `;` anywhere else is data, and
// stays in its command: the control line quotes every argument.
[[nodiscard]] std::vector<std::vector<std::string>>
commands_in(const CommandRequest& request) {
  std::vector<std::vector<std::string>> commands(1);
  for (const CommandArgument& argument : request.arguments()) {
    if (argument.is_separator()) {
      commands.emplace_back();
      continue;
    }
    commands.back().push_back(argument.value());
  }
  return commands;
}

class ControlExecutor final : public CommandExecutor {
public:
  ControlExecutor(std::vector<std::shared_ptr<Connection>> connections,
                  std::shared_ptr<const detail::Backend> launching)
      : connections_{std::move(connections)}, launching_{std::move(launching)} {}

  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const override {
    const auto budget = detail::Deadline::within(timeout);
    const auto commands = commands_in(command);
    if (connections_.empty() || !std::ranges::all_of(commands, [](const auto& each) {
          return answered_in_block(each);
        })) {
      return launching_->run(command, budget.remaining(), output_limit);
    }
    ControlRequest request;
    for (const auto& each : commands) {
      request.group.push_back(ControlCommand{.argv = each});
    }
    Connection& connection =
        *connections_[next_.fetch_add(1U, std::memory_order_relaxed) %
                      connections_.size()];
    const auto deadline = budget.time_point();
    const ControlRequestResult result =
        connection.execute(std::move(request), deadline);
    if (result.connection_error.has_value()) {
      // Nothing reached tmux, so launching is the same command, not a second
      // one. Past that point a mutation may have happened, and running it again
      // could do it twice.
      if (result.connection_error->delivery == DeliveryStatus::not_started) {
        if (budget.expired()) {
          return unexpected(detail::Deadline::exhausted("the control writer"));
        }
        return launching_->run(command, budget.remaining(), output_limit);
      }
      return unexpected(CommandFailure{
          .kind = std::chrono::steady_clock::now() >= deadline ? FailureKind::timeout
                                                               : FailureKind::pipe,
          .delivery = result.connection_error->delivery,
          .exit_code = -1,
          .diagnostic = result.connection_error->message +
                        " (running: " + detail::rendered_command(command) + ")"});
    }
    std::string answer;
    for (const ControlBlock& block : result.blocks) {
      std::string body;
      body.reserve(block.body.size());
      for (const std::byte byte : block.body) {
        body.push_back(static_cast<char>(byte));
      }
      if (block.body_truncated) {
        return unexpected(truncated(command, block.body_bytes));
      }
      if (block.terminal == ControlTerminal::error) {
        // The shape a launch reports: tmux's message, trimmed, and the command.
        while (!body.empty() && (body.back() == '\n' || body.back() == '\r')) {
          body.pop_back();
        }
        return unexpected(CommandFailure{
            .kind = FailureKind::refused,
            .delivery = DeliveryStatus::replied,
            .exit_code = 1,
            .diagnostic =
                body + " (running: " + detail::rendered_command(command) + ")"});
      }
      answer += body;
    }
    if (output_limit.has_value() && answer.size() > *output_limit) {
      return unexpected(truncated(command, answer.size()));
    }
    return answer;
  }

private:
  [[nodiscard]] static CommandFailure truncated(const CommandRequest& command,
                                                std::size_t bytes) {
    return CommandFailure{.kind = FailureKind::truncated,
                          .delivery = DeliveryStatus::replied,
                          .exit_code = 0,
                          .diagnostic = "the reply ran to " + std::to_string(bytes) +
                                        " bytes, past what this call holds (running: " +
                                        detail::rendered_command(command) + ")"};
  }

  std::vector<std::shared_ptr<Connection>> connections_;
  std::shared_ptr<const detail::Backend> launching_;
  mutable std::atomic<std::size_t> next_{0U};
};

} // namespace

#if defined(LIBTMUX_FAULT_INJECTION)
namespace detail {

std::shared_ptr<const CommandExecutor>
make_control_executor_for_test(std::vector<std::shared_ptr<Connection>> connections,
                               std::shared_ptr<const Backend> launching) {
  return std::make_shared<const ControlExecutor>(std::move(connections),
                                                 std::move(launching));
}

} // namespace detail
#endif

// A variable that is unset, empty or only whitespace names nothing. Anything
// else is used as given, so a value with padding is a socket with padding.
EnvironmentSocket socket_from_environment() {
  const auto named = [](std::string_view variable) -> std::optional<std::string> {
    auto value = libtmux_env::value(variable);
    if (!value.has_value()) {
      return std::nullopt;
    }
    const bool blank = std::ranges::all_of(*value, [](const char character) {
      return std::isspace(static_cast<unsigned char>(character)) != 0;
    });
    return blank ? std::nullopt : value;
  };
  if (auto path = named("LIBTMUX_SOCKET_PATH"); path.has_value()) {
    return EnvironmentSocket{.source = SocketSource::path_variable,
                             .value = *std::move(path)};
  }
  if (auto name = named("LIBTMUX_SOCKET"); name.has_value()) {
    return EnvironmentSocket{.source = SocketSource::name_variable,
                             .value = *std::move(name)};
  }
  return EnvironmentSocket{};
}

expected<Server, CommandFailure>
Server::over(std::shared_ptr<const CommandExecutor> executor, ExecutorOptions options,
             CommandObserver observer, ExecutionPolicy policy) {
  if (executor == nullptr) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "no executor was given"});
  }
  return detail::server_over(std::make_shared<const ExecutorBackend>(
      std::move(executor), std::move(options), std::move(observer), policy));
}

expected<Server, CommandFailure> Server::at_socket_path(std::string_view path,
                                                        CommandObserver observer,
                                                        ExecutionPolicy policy) {
  auto arguments = socket_path_arguments(path);
  if (!arguments.has_value()) {
    return unexpected(rejected_selector(path, arguments.error()));
  }
  return subprocess_server(*std::move(arguments), std::move(observer), policy);
}

expected<Server, CommandFailure>
Server::startable_at_socket_path(std::string_view path,
                                 std::optional<std::filesystem::path> configuration,
                                 CommandObserver observer, ExecutionPolicy policy) {
  auto arguments = socket_path_arguments(path);
  if (!arguments.has_value()) {
    return unexpected(rejected_selector(path, arguments.error()));
  }
  return startable_subprocess_server(*std::move(arguments), std::move(configuration),
                                     std::move(observer), policy);
}

expected<Server, CommandFailure> Server::from_env(CommandObserver observer,
                                                  ExecutionPolicy policy) {
  const auto inherited = libtmux_env::value("TMUX");
  if (!inherited.has_value()) {
    return unexpected(CommandFailure{
        .kind = FailureKind::validation,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic = "TMUX is not set: this process is not running inside tmux"});
  }
  // `<socket path>,<server pid>,<session id>`. Only the first field is
  // trustworthy, and a socket path may itself contain a comma, so the split is
  // at the last one that could begin the pid.
  const std::string_view value{*inherited};
  const auto last_comma = value.find_last_of(',');
  const auto pid_start =
      last_comma == std::string_view::npos
          ? std::string_view::npos
          : (last_comma == 0U ? 0U : value.find_last_of(',', last_comma - 1U));
  const std::string_view socket =
      pid_start == std::string_view::npos ? value : value.substr(0, pid_start);
  if (socket.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "TMUX names no socket path"});
  }
#if defined(_WIN32)
  if (libtmux_env::value("PSMUX_SESSION").has_value()) {
    const auto separator = socket.find_last_of("/\\");
    const auto name =
        separator == std::string_view::npos ? socket : socket.substr(separator + 1U);
    if (name == "default") {
      return at_default(std::move(observer), policy);
    }
    return at_socket_name(name, std::move(observer), policy);
  }
#endif
  return at_socket_path(socket, std::move(observer), policy);
}

expected<Server, CommandFailure> Server::at_default(CommandObserver observer,
                                                    ExecutionPolicy policy) {
  auto selector = default_selector();
  if (!selector.has_value()) {
    return unexpected(std::move(selector.error()));
  }
  return subprocess_server(*std::move(selector), std::move(observer), policy);
}

expected<Server, CommandFailure>
Server::startable_at_default(std::optional<std::filesystem::path> configuration,
                             CommandObserver observer, ExecutionPolicy policy) {
  auto selector = default_selector();
  if (!selector.has_value()) {
    return unexpected(std::move(selector.error()));
  }
  return startable_subprocess_server(*std::move(selector), std::move(configuration),
                                     std::move(observer), policy);
}

expected<Server, CommandFailure> Server::at_socket_name(std::string_view name,
                                                        CommandObserver observer,
                                                        ExecutionPolicy policy) {
  if (auto invalid = libtmux_psmux::invalid_socket_name(name); invalid.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(*invalid)});
  }
  auto arguments = socket_name_arguments(name);
  if (!arguments.has_value()) {
    return unexpected(rejected_selector(name, arguments.error()));
  }
  return subprocess_server(*std::move(arguments), std::move(observer), policy);
}

expected<Server, CommandFailure>
Server::startable_at_socket_name(std::string_view name,
                                 std::optional<std::filesystem::path> configuration,
                                 CommandObserver observer, ExecutionPolicy policy) {
  if (auto invalid = libtmux_psmux::invalid_socket_name(name); invalid.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(*invalid)});
  }
  auto arguments = socket_name_arguments(name);
  if (!arguments.has_value()) {
    return unexpected(rejected_selector(name, arguments.error()));
  }
  return startable_subprocess_server(*std::move(arguments), std::move(configuration),
                                     std::move(observer), policy);
}

bool Server::refuses(ServerFeature feature) const noexcept {
  return backend_ != nullptr && backend_->capabilities().refuses(feature);
}

bool Server::same_server(const Server& other) const noexcept {
  return detail::same_server(backend_.get(), other.backend_.get());
}

ServerCapabilities Server::capabilities() const noexcept {
  return backend_->capabilities();
}

expected<bool, CommandFailure> Server::available(ServerFeature feature) const {
  if (!capabilities().supports(feature)) {
    return false;
  }
  switch (feature) {
  case ServerFeature::control_mode: {
    const auto running = backend_->version();
    if (!running.has_value()) {
      return unexpected(running.error());
    }
    return support::capabilities::meets(
        support::capabilities::CapabilityId::control_mode, *running);
  }
  case ServerFeature::exact_inspection:
  case ServerFeature::server_cleanup:
  case ServerFeature::server_entity_lookup:
  case ServerFeature::session_creation:
  case ServerFeature::window_creation:
  case ServerFeature::captured_mutation:
  case ServerFeature::pane_io:
  case ServerFeature::terminal_attach:
  case ServerFeature::reusable_window_target:
  case ServerFeature::server_state:
  case ServerFeature::wait_channels:
    return true;
  }
  return false;
}

std::string_view Server::socket_path() const& noexcept {
  return backend_ == nullptr ? std::string_view{} : backend_->selected_socket_path();
}

expected<std::string, CommandFailure>
Server::run(const CommandRequest& command,
            std::optional<std::chrono::milliseconds> timeout,
            std::optional<std::size_t> output_limit) const {
  // The policy fills in what the call did not say. Applied here rather than in
  // the backend, because the backend still has to be able to be told "no
  // deadline" — `wait_for` means it, and it is the only caller that does.
  const ExecutionPolicy& policy = backend_->policy();
  return backend_->run(command, timeout.has_value() ? timeout : policy.timeout,
                       output_limit.has_value() ? output_limit : policy.output_limit);
}

expected<std::string, CommandFailure>
Server::run_batch(const CommandBatch& batch) const {
  if (batch.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "empty batch"});
  }
  const ExecutionPolicy& policy = backend_->policy();
  return backend_->run_batch(batch, policy.timeout, policy.output_limit);
}

expected<std::string, CommandFailure> Server::run_chain(const Chain& chain) const {
  if (!chain.valid()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = chain.error()});
  }
  return run_batch(chain.batch());
}

namespace {

[[nodiscard]] bool is_typed_id(std::string_view value, char prefix) noexcept {
  return value.size() > 1U && value.front() == prefix &&
         value.find_first_not_of("0123456789", 1U) == std::string_view::npos;
}

[[nodiscard]] ProtocolError invalid_session_id_protocol(std::string_view value) {
  return ProtocolError{.message = "invalid SessionId: " + std::string{value},
                       .delivery = DeliveryStatus::not_started};
}

[[nodiscard]] CommandFailure invalid_typed_id(std::string_view kind,
                                              std::string_view value) {
  return CommandFailure{.kind = FailureKind::validation,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic =
                            "invalid " + std::string{kind} + ": " + std::string{value}};
}

} // namespace

expected<Connection, ProtocolError> Server::control(std::string_view session) const {
  return control_with_options(session, {});
}

expected<Connection, ProtocolError> Server::control(const SessionId& session) const {
  if (!is_typed_id(session.value(), '$')) {
    return unexpected(invalid_session_id_protocol(session.value()));
  }
  return control_with_options(session.value(), {});
}

expected<Connection, ProtocolError>
Server::control_with_options(std::string_view session,
                             ConnectionOptions options) const {
  const ServerCapabilities available = capabilities();
  if (!available.supports(ServerFeature::control_mode)) {
    return unexpected(
        ProtocolError{.message = std::string{to_string(available.implementation)} +
                                 " backend does not support persistent control mode",
                      .delivery = DeliveryStatus::not_started});
  }
  // The route is not the identity: a pinned POSIX handle identifies an inode
  // incarnation while connecting through its private alias.
  const std::string_view socket_path = backend_->socket_path();
  if (socket_path.empty()) {
    return unexpected(
        ProtocolError{.message = "this server has no socket to connect to",
                      .delivery = DeliveryStatus::not_started});
  }
  // The attach this opens addresses the session as "=name", which is exact
  // but still splits on a "." or ":" in the name before comparing. A session
  // id has no such split, so resolve to one for a name that could hit it; a
  // name that turns out not to exist still reaches tmux's own answer below.
  std::string target{session};
  if (target.find_first_of(".:") != std::string::npos) {
    if (const auto owned = sessions(); owned.has_value()) {
      for (const Session& candidate : *owned) {
        if (candidate.name() == session) {
          target = candidate.id().str();
          break;
        }
      }
    }
  }
  return Connection::connect(
      routed_control_options(std::move(options), std::string{socket_path},
                             std::move(target), backend_->policy().tmux_binary));
}

expected<Connection, ProtocolError>
Server::control_with_options(const SessionId& session,
                             ConnectionOptions options) const {
  if (!is_typed_id(session.value(), '$')) {
    return unexpected(invalid_session_id_protocol(session.value()));
  }
  return control_with_options(session.value(), std::move(options));
}

expected<Server, CommandFailure> Server::over_control(std::string_view session,
                                                      std::size_t connections) const {
  if (connections == 0U) {
    return unexpected(
        CommandFailure{.kind = FailureKind::validation,
                       .delivery = DeliveryStatus::not_started,
                       .exit_code = 0,
                       .diagnostic = "a control-backed Server needs a connection"});
  }
  const ServerCapabilities available_caps = capabilities();
  if (!available_caps.supports(ServerFeature::control_mode)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic = std::string{to_string(available_caps.implementation)} +
                      " backend does not support persistent control mode"});
  }
  const auto supported = available(ServerFeature::control_mode);
  if (!supported.has_value()) {
    return unexpected(supported.error());
  }
  if (!*supported) {
    return unexpected(support::commands::older_daemon("control mode", "3.7"));
  }
  std::vector<std::shared_ptr<Connection>> pool;
  pool.reserve(connections);
  for (std::size_t index = 0; index < connections; ++index) {
    auto connected = control(session);
    if (!connected.has_value()) {
      return unexpected(as_command_failure(std::move(connected.error())));
    }
    pool.push_back(std::make_shared<Connection>(*std::move(connected)));
  }
  // Without this Server's observer: the control-backed Server reports every
  // command, launched or not, and a launch reported again would count twice.
  auto arguments = socket_path_arguments(socket_path());
  if (!arguments.has_value()) {
    return unexpected(rejected_selector(socket_path(), arguments.error()));
  }
  auto launching =
      detail::SubprocessBackend::open(*std::move(arguments), {}, backend_->policy());
  if (!launching.has_value()) {
    return unexpected(std::move(launching.error()));
  }
  // Named here rather than asked through the executor: `-V` is not a command a
  // control client can answer, and this Server has usually asked already.
  const auto version = backend_->version();
  auto executor =
      std::make_shared<const ControlExecutor>(std::move(pool), *std::move(launching));
  return detail::server_over(std::make_shared<const ExecutorBackend>(
      std::move(executor),
      ExecutorOptions{.implementation = capabilities().implementation,
                      .socket_path = std::string{socket_path()},
                      .version = version.has_value() ? std::optional<Version>{*version}
                                                     : std::nullopt},
      backend_->command_observer().value_or(CommandObserver{}), backend_->policy(),
      BackendKind::control));
}

expected<Server, CommandFailure> Server::over_control(const SessionId& session,
                                                      std::size_t connections) const {
  if (!is_typed_id(session.value(), '$')) {
    return unexpected(invalid_typed_id("SessionId", session.value()));
  }
  return over_control(session.value(), connections);
}

expected<Version, CommandFailure> Server::tmux_version() const {
  return backend_->version();
}

expected<void, CommandFailure> Server::check_release() const {
  return backend_->check_release();
}

expected<void, LayoutFailure>
Server::validate_layouts(std::span<const LayoutRequest> layouts) const {
  return detail::validate_layouts(*backend_, layouts);
}

bool Server::is_alive(std::chrono::milliseconds timeout) const {
  return check_alive(timeout).has_value();
}

expected<void, CommandFailure>
Server::check_alive(std::chrono::milliseconds timeout) const {
#if defined(_WIN32)
  ExecutionPolicy policy = backend_->policy();
  policy.timeout = timeout;
  const auto started = std::chrono::steady_clock::now();
  for (int scan = 0; scan < 2; ++scan) {
    auto exact = exact_psmux_sessions(backend_, policy, started);
    if (!exact.has_value()) {
      return unexpected(exact.error());
    }
    if (!exact->empty()) {
      return {};
    }
  }
  return unexpected(no_sessions());
#else
  auto sessions = run({"list-sessions", "-F", "#{session_id}"}, timeout);
  if (!sessions.has_value()) {
    return unexpected(sessions.error());
  }
  // A successful empty listing still describes no live server.
  if (sessions->find_first_not_of(" \t\r\n") == std::string::npos) {
    return unexpected(CommandFailure{.kind = FailureKind::refused,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "the server has no sessions"});
  }
  return {};
#endif
}

expected<void, CommandFailure> Server::kill() const {
#if defined(_WIN32)
  const ExecutionPolicy& policy = backend_->policy();
  const auto started = std::chrono::steady_clock::now();
  const auto budget = [&]() -> std::optional<std::chrono::milliseconds> {
    if (!policy.timeout.has_value()) {
      return std::nullopt;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    return elapsed < *policy.timeout
               ? std::optional<std::chrono::milliseconds>{*policy.timeout - elapsed}
               : std::optional<std::chrono::milliseconds>{std::chrono::milliseconds{0}};
  };
  constexpr std::array fields{std::string_view{"session_id"},
                              std::string_view{"session_name"}};
  bool found_any = false;
  std::optional<std::string> empty_signature;
  for (;;) {
    auto output = backend_->run({"list-sessions", "-F", detail::format_request(fields)},
                                budget(), policy.output_limit);
    if (!output.has_value()) {
      return unexpected(output.error());
    }
    const auto candidates = Snapshot::from_recording(fields, *std::move(output));
    if (candidates == nullptr) {
      return unexpected(CommandFailure{
          .kind = FailureKind::refused,
          .delivery = DeliveryStatus::replied,
          .exit_code = 0,
          .diagnostic = "tmux output did not match the fields asked for"});
    }

    std::vector<std::pair<std::string, std::string>> rows;
    rows.reserve(candidates->rows().size());
    for (const auto& row : candidates->rows()) {
      rows.emplace_back(row[0], row[1]);
    }
    std::ranges::sort(rows);
    std::string signature;
    for (const auto& [id, name] : rows) {
      signature += id;
      signature.push_back('\0');
      signature += name;
      signature.push_back('\n');
    }

    std::vector<std::pair<std::string, std::string>> exact;
    for (const auto& row : candidates->rows()) {
      auto belongs = backend_->session_belongs(row[0], row[1], budget());
      if (!belongs.has_value()) {
        if (unavailable_candidate(belongs.error())) {
          continue;
        }
        return unexpected(belongs.error());
      }
      if (*belongs && std::ranges::find(exact, std::pair<std::string, std::string>{
                                                   row[0], row[1]}) == exact.end()) {
        exact.emplace_back(row[0], row[1]);
      }
    }
    if (exact.empty()) {
      // A second identical scan separates a stable nested-prefix listing from
      // an exact session renamed between listing and identity validation.
      if (empty_signature.has_value() && *empty_signature == signature) {
        if (!found_any) {
          return unexpected(no_sessions());
        }
        return {};
      }
      empty_signature = std::move(signature);
      continue;
    }
    empty_signature.reset();
    found_any = true;
    for (const auto& [id, name] : exact) {
      auto killed = backend_->run_in_session({"kill-session"}, id, name, budget(),
                                             policy.output_limit);
      if (!killed.has_value() && !unavailable_candidate(killed.error())) {
        return unexpected(killed.error());
      }
    }
  }
#else
  return applied(run({"kill-server"}));
#endif
}

expected<std::vector<Session>, CommandFailure> Server::sessions() const {
#if defined(_WIN32)
  return exact_psmux_sessions(backend_, backend_->policy(),
                              std::chrono::steady_clock::now());
#else
  return detail::list_entities<Session>(backend_, {"list-sessions"});
#endif
}

expected<std::vector<Window>, CommandFailure> Server::windows() const {
#if defined(_WIN32)
  const ExecutionPolicy& policy = backend_->policy();
  const auto started = std::chrono::steady_clock::now();
  auto owned = exact_psmux_sessions(backend_, policy, started);
  if (!owned.has_value()) {
    return unexpected(owned.error());
  }
  std::vector<Window> windows;
  for (const Session& session : *owned) {
    auto listed = detail::list_entities<Window>(
        backend_, {"list-windows", "-t", ":"},
        {.id = detail::EntityFieldAccess::read(session, Session::Field::id),
         .name = session.name()},
        remaining_policy(policy, started));
    if (!listed.has_value()) {
      return unexpected(listed.error());
    }
    for (Window& window : *listed) {
      windows.push_back(std::move(window));
    }
  }
  return windows;
#else
  return detail::list_entities<Window>(backend_, {"list-windows", "-a"});
#endif
}

expected<std::vector<Pane>, CommandFailure> Server::panes() const {
#if defined(_WIN32)
  const ExecutionPolicy& policy = backend_->policy();
  const auto started = std::chrono::steady_clock::now();
  auto owned = exact_psmux_sessions(backend_, policy, started);
  if (!owned.has_value()) {
    return unexpected(owned.error());
  }
  std::vector<Pane> panes;
  for (const Session& session : *owned) {
    auto listed = detail::list_entities<Pane>(
        backend_, {"list-panes", "-s", "-t", ":"},
        {.id = detail::EntityFieldAccess::read(session, Session::Field::id),
         .name = session.name()},
        remaining_policy(policy, started));
    if (!listed.has_value()) {
      return unexpected(listed.error());
    }
    for (Pane& pane : *listed) {
      panes.push_back(std::move(pane));
    }
  }
  return panes;
#else
  return detail::list_entities<Pane>(backend_, {"list-panes", "-a"});
#endif
}

expected<std::vector<Client>, CommandFailure> Server::clients() const {
  if (refuses(ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("clients"));
  }
  return detail::list_entities<Client>(backend_, {"list-clients"});
}

expected<void, CommandFailure>
Server::wait_for(std::string_view channel,
                 std::optional<std::chrono::milliseconds> timeout) const {
  if (channel.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a channel needs a name"});
  }
  if (refuses(ServerFeature::wait_channels)) {
    return unexpected(unsupported_psmux_state("wait channels"));
  }
  // Straight to the backend, so an absent timeout still means wait. Waiting is
  // the request here; the policy's floor exists for calls that should have
  // answered by now, and this one has not been asked yet.
  const auto waited =
      backend_->run({"wait-for", "--", std::string{channel}}, timeout, std::nullopt);
  if (!waited.has_value()) {
    return unexpected(waited.error());
  }
  // tmux exits zero when the server goes away under a waiter, so success
  // alone does not mean anyone signalled. Ask whether it is still there.
  if (!is_alive()) {
    return unexpected(CommandFailure{
        .kind = FailureKind::pipe,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "the server ended while waiting on " + std::string{channel}});
  }
  return {};
}

expected<void, CommandFailure> Server::signal(std::string_view channel) const {
  if (channel.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a channel needs a name"});
  }
  if (refuses(ServerFeature::wait_channels)) {
    return unexpected(unsupported_psmux_state("wait channels"));
  }
  return applied(run({"wait-for", "-S", "--", std::string{channel}}));
}

expected<std::vector<Command>, CommandFailure> Server::commands() const {
  if (refuses(ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("command metadata"));
  }
  return detail::list_entities<Command>(backend_, {"list-commands"});
}

expected<std::vector<Buffer>, CommandFailure> ServerBuffers::list() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  return detail::list_entities<Buffer>(backend_, {"list-buffers"});
}

expected<void, CommandFailure>
ServerBuffers::load(std::string_view name, const std::filesystem::path& from) const {
  if (name.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a buffer needs a name"});
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  return applied(run_with_policy(backend_, {"load-buffer", "-b", std::string{name},
                                            "--", libtmux_path::command_string(from)}));
}

expected<void, CommandFailure>
ServerBuffers::save(std::string_view name, const std::filesystem::path& to) const {
  if (name.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a buffer needs a name"});
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
#if defined(_WIN32)
  static_cast<void>(to);
  return unexpected(unsupported_psmux_state("buffer files"));
#else
  const auto refuse = [](std::string diagnostic) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(diagnostic)});
  };
  const auto spelling = libtmux_path::command_string(to);
  if (spelling.empty() || spelling == "-" || spelling.find('\0') != std::string::npos) {
    return refuse("a buffer destination needs a local file path");
  }
  std::error_code error;
  const auto destination = std::filesystem::absolute(to, error);
  if (error) {
    return refuse("could not resolve the buffer destination: " + error.message());
  }
  struct OpenFile final {
    int descriptor;
    ~OpenFile() {
      if (descriptor >= 0) {
        ::close(descriptor);
      }
    }
  };
  OpenFile file{
      ::open(destination.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)};
  const bool created = file.descriptor >= 0;
  if (file.descriptor < 0 && errno == EEXIST) {
    file.descriptor =
        ::open(destination.c_str(), O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  }
  if (file.descriptor < 0) {
    return refuse("could not open the buffer destination: " +
                  std::error_code{errno, std::generic_category()}.message());
  }
  const auto discard_created = [&] {
    struct stat held {};
    struct stat present {};
    if (created && ::fstat(file.descriptor, &held) == 0 &&
        ::lstat(destination.c_str(), &present) == 0 && held.st_dev == present.st_dev &&
        held.st_ino == present.st_ino) {
      ::unlink(destination.c_str());
    }
  };
  struct stat metadata {};
  if (::fstat(file.descriptor, &metadata) != 0) {
    const auto reason = std::error_code{errno, std::generic_category()}.message();
    discard_created();
    return refuse("could not inspect the buffer destination: " + reason);
  }
  if (!S_ISREG(metadata.st_mode)) {
    return refuse("the buffer destination is not a regular file");
  }
  const auto saved =
      applied(run_with_policy(backend_, {"save-buffer", "-b", std::string{name}, "--",
                                         escape_literal(destination.string())}));
  if (!saved.has_value() && (saved.error().delivery == DeliveryStatus::not_started ||
                             saved.error().delivery == DeliveryStatus::replied)) {
    discard_created();
  }
  return saved;
#endif
}

namespace {

// A key table has to survive being printed by `list-keys`, which prints the
// name unquoted with whitespace-separated columns around it.
//
// Only the table. An empty or unknown key is tmux's to refuse, and it does —
// `unknown key:` at a non-zero status, with nothing created — so a check
// here would only repeat it a round trip earlier.
expected<void, CommandFailure> usable_table(std::string_view table) {
  const auto refuse = [](std::string diagnostic) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(diagnostic)});
  };
  if (table.empty()) {
    return refuse("a key table name cannot be empty");
  }
  if (table.find_first_of(" \t\n\r\f\v") != std::string_view::npos) {
    return refuse("a key table name cannot contain whitespace: tmux lists it "
                  "unquoted, and the listing could not be read back");
  }
  return {};
}

} // namespace

expected<void, CommandFailure>
ServerKeys::bind(std::string_view table, std::string_view key,
                 std::span<const std::string_view> command,
                 BindKeyOptions options) const {
  if (const auto usable = usable_table(table); !usable.has_value()) {
    return unexpected(usable.error());
  }
  if (command.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a binding needs a command to run"});
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("key bindings"));
  }
  std::vector<std::string> argv{"bind-key"};
  if (options.repeatable) {
    argv.emplace_back("-r");
  }
  argv.emplace_back("-T");
  argv.emplace_back(table);
  argv.emplace_back("--");
  argv.emplace_back(key);
  for (const std::string_view part : command) {
    argv.emplace_back(part);
  }
  return applied(run_with_policy(backend_, argv));
}

expected<void, CommandFailure> ServerKeys::unbind(std::string_view table,
                                                  std::string_view key) const {
  if (const auto usable = usable_table(table); !usable.has_value()) {
    return unexpected(usable.error());
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("key bindings"));
  }
  std::vector<std::string> argv{"unbind-key", "-T", std::string{table}};
  argv.emplace_back("--");
  argv.emplace_back(key);
  return applied(run_with_policy(backend_, argv));
}

expected<void, CommandFailure> Server::run_shell(std::string_view command,
                                                 RunShellOptions options) const {
  if (command.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a shell command cannot be empty"});
  }
  if (refuses(ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("run-shell state"));
  }
  CommandRequest argv{"run-shell"};
  if (options.background) {
    argv.emplace_back("-b");
  }
  argv.emplace_back("--");
  argv.push_back(CommandArgument::sensitive(std::string{command}));
  return applied(run(argv));
}

expected<void, CommandFailure>
ServerOptions::source_file(const std::filesystem::path& file) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("configuration state"));
  }
  return applied(run_with_policy(
      backend_, {"source-file", "--", libtmux_path::command_string(file)}));
}

expected<void, CommandFailure>
ServerOptions::check_file(const std::filesystem::path& file) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic =
            "psmux cannot check a source file without executing its commands"});
  }
  return applied(run_with_policy(
      backend_, {"source-file", "-n", "--", libtmux_path::command_string(file)}));
}

expected<std::string, CommandFailure> Server::expand(std::string_view format) const {
  if (refuses(ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("format context"));
  }
  std::vector<std::string> command{"display-message", "-p"};
  detail::append_display_message_text(command, std::string{format});
  auto reply = run(command);
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  return detail::without_trailing_newline(std::move(*reply));
}

expected<void, CommandFailure> Server::show_message(std::string_view text) const {
  if (refuses(ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("message state"));
  }
  std::vector<std::string> command{"display-message"};
  detail::append_display_message_text(command, std::string{text});
  return applied(run(command));
}

expected<void, CommandFailure> ServerBuffers::set(std::string_view name,
                                                  std::string_view data) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  std::vector<std::string> command{"set-buffer"};
  if (!name.empty()) {
    command.emplace_back("-b");
    command.emplace_back(name);
  }
  // `--` first: buffer text beginning with a dash is text, not a flag.
  command.emplace_back("--");
  command.emplace_back(data);
  return applied(run_with_policy(backend_, command));
}

expected<Session, CommandFailure> Server::session(std::string_view target) const {
#if defined(_WIN32)
  auto owned = sessions();
  if (!owned.has_value()) {
    return unexpected(owned.error());
  }
  std::string_view exact = target.starts_with('=') ? target.substr(1U) : target;
  if (exact.ends_with(':')) {
    exact.remove_suffix(1U);
  }
  const bool by_id =
      exact.size() > 1U && exact.starts_with('$') &&
      exact.find_first_not_of("0123456789", 1U) == std::string_view::npos;
  std::optional<Session> found;
  for (const Session& candidate : *owned) {
    if ((by_id && candidate.id() == exact) || (!by_id && candidate.name() == exact)) {
      if (found.has_value()) {
        return unexpected(CommandFailure{
            .kind = FailureKind::validation,
            .delivery = DeliveryStatus::not_started,
            .exit_code = 0,
            .diagnostic = "psmux session target is ambiguous: " + std::string{target}});
      }
      found = candidate;
    }
  }
  if (!found.has_value()) {
    return unexpected(
        CommandFailure{.kind = FailureKind::missing,
                       .delivery = DeliveryStatus::replied,
                       .exit_code = 0,
                       .diagnostic = "tmux has no session " + std::string{target}});
  }
  return *std::move(found);
#else
  return detail::describe<Session>(backend_, target);
#endif
}

expected<Session, CommandFailure> Server::session(const SessionId& id) const {
  if (!is_typed_id(id.value(), '$')) {
    return unexpected(invalid_typed_id("SessionId", id.value()));
  }
  return session(id.value());
}

expected<Window, CommandFailure> Server::window(std::string_view target) const {
  if (refuses(ServerFeature::server_entity_lookup)) {
    return unexpected(
        CommandFailure{.kind = FailureKind::unsupported,
                       .delivery = DeliveryStatus::not_started,
                       .exit_code = 0,
                       .diagnostic = "psmux window targets need an owning Session: " +
                                     std::string{target}});
  }
  return detail::describe<Window>(backend_, target);
}

expected<Window, CommandFailure> Server::window(const WindowId& id) const {
  if (!is_typed_id(id.value(), '@')) {
    return unexpected(invalid_typed_id("WindowId", id.value()));
  }
  return window(id.value());
}

expected<Pane, CommandFailure> Server::pane(std::string_view target) const {
  if (refuses(ServerFeature::server_entity_lookup)) {
    return unexpected(
        CommandFailure{.kind = FailureKind::unsupported,
                       .delivery = DeliveryStatus::not_started,
                       .exit_code = 0,
                       .diagnostic = "psmux pane targets need an owning Session: " +
                                     std::string{target}});
  }
  return detail::describe<Pane>(backend_, target);
}

expected<Pane, CommandFailure> Server::pane(const PaneId& id) const {
  if (!is_typed_id(id.value(), '%')) {
    return unexpected(invalid_typed_id("PaneId", id.value()));
  }
  return pane(id.value());
}

expected<Session, CommandFailure> Server::new_session(std::string_view name) const {
  return new_session(NewSessionOptions{.name = std::string{name}});
}

expected<Session, CommandFailure> Server::new_session(NewSessionOptions options) const {
  const std::string_view session_name =
      options.name.has_value() ? std::string_view{*options.name} : std::string_view{};
  if (session_name.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "session name is empty"});
  }
  if (auto invalid = libtmux_psmux::invalid_session_name(session_name);
      invalid.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(*invalid)});
  }
  if (auto invalid =
          detail::refuse_name_on_exact_37(*backend_, session_name, "session")) {
    return unexpected(std::move(*invalid));
  }
  if (options.first_window_name.has_value() && !options.first_window_name->empty()) {
    if (auto invalid = detail::refuse_name_on_exact_37(
            *backend_, *options.first_window_name, "window")) {
      return unexpected(std::move(*invalid));
    }
  }
  if (refuses(ServerFeature::session_creation)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic =
            "psmux cannot prove ownership of a concurrently created session; "
            "create it with the psmux CLI and reacquire it from this Server"});
  }
  CommandRequest command{"new-session", "-d", "-P", "-s", escape_literal(session_name)};
  if (options.first_window_name.has_value() && !options.first_window_name->empty()) {
    command.emplace_back("-n");
    command.push_back(escape_literal(*options.first_window_name));
  }
  if (options.start_directory.has_value() && !options.start_directory->empty()) {
    command.emplace_back("-c");
    command.push_back(escape_literal(*options.start_directory));
  }
  if (options.width.has_value()) {
    command.emplace_back("-x");
    command.push_back(std::to_string(*options.width));
  }
  if (options.height.has_value()) {
    command.emplace_back("-y");
    command.push_back(std::to_string(*options.height));
  }
  if (const auto env = detail::append_environment(command, options.environment);
      !env.has_value()) {
    return unexpected(env.error());
  }
  if (options.shell_command.has_value() && !options.shell_command->empty()) {
    command.emplace_back("--");
    command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
  }
  auto created = detail::one_entity<Session>(
      backend_, std::move(command), detail::FormatArgument::flag, session_name);
  return created;
}

expected<ServerSnapshot, CommandFailure> Server::snapshot() const {
  auto listed_sessions = sessions();
  if (!listed_sessions.has_value()) {
    return unexpected(listed_sessions.error());
  }
  auto listed_windows = windows();
  if (!listed_windows.has_value()) {
    return unexpected(listed_windows.error());
  }
  auto listed_panes = panes();
  if (!listed_panes.has_value()) {
    return unexpected(listed_panes.error());
  }
  return ServerSnapshot{std::move(*listed_sessions), std::move(*listed_windows),
                        std::move(*listed_panes)};
}

std::optional<Session> ServerSnapshot::session(const SessionId& id) const {
  for (const Session& entry : sessions_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Window> ServerSnapshot::window(const WindowId& id) const {
  for (const Window& entry : windows_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::pane(const PaneId& id) const {
  for (const Pane& entry : panes_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::vector<Window> ServerSnapshot::windows_of(const Session& session) const {
  return windows_of(session.id());
}

std::vector<Window> ServerSnapshot::windows_of(const SessionId& session_id) const {
  std::vector<Window> result;
  for (const Window& entry : windows_) {
    if (entry.session_id() == session_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const Session& session) const {
  return panes_of(session.id());
}

std::vector<Pane> ServerSnapshot::panes_of(const SessionId& session_id) const {
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.session_id() == session_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const Window& window) const {
  const SessionId owner = window.session_id();
  const WindowId id = window.id();
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.session_id() == owner && entry.window_id() == id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const WindowId& window_id) const {
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.window_id() == window_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::optional<Session> ServerSnapshot::session_of(const Window& window) const {
  return session(window.session_id());
}

std::optional<Session> ServerSnapshot::session_of(const Pane& pane) const {
  return session(pane.session_id());
}

std::optional<Window> ServerSnapshot::window_of(const Pane& pane) const {
  const SessionId owner = pane.session_id();
  const WindowId id = pane.window_id();
  for (const Window& entry : windows_) {
    if (entry.session_id() == owner && entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Window> ServerSnapshot::active_window_of(const Session& session) const {
  const SessionId owner = session.id();
  for (const Window& entry : windows_) {
    if (entry.session_id() == owner && entry.active()) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::active_pane_of(const Window& window) const {
  const SessionId owner = window.session_id();
  const WindowId id = window.id();
  for (const Pane& entry : panes_) {
    if (entry.session_id() == owner && entry.window_id() == id && entry.active()) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::active_pane_of(const Session& session) const {
  const auto active_window = active_window_of(session);
  if (!active_window.has_value()) {
    return std::nullopt;
  }
  return active_pane_of(*active_window);
}

expected<std::vector<OptionEntry>, CommandFailure>
ServerOptions::list(std::string_view target) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("session option context"));
  }
  return show_options_table(backend_, {"show-options", "-A"}, target);
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::server() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("server options"));
  }
  return show_options_table(backend_, {"show-options", "-s"}, {});
}

expected<void, CommandFailure> ServerOptions::set_server(std::string_view name,
                                                         std::string_view value) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("server options"));
  }
  CommandRequest command{"set-option", "-s", "--", std::string{name}};
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return applied(run_with_policy(backend_, command));
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::global() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global options"));
  }
  return show_options_table(backend_, {"show-options", "-g"}, {});
}

expected<void, CommandFailure> ServerOptions::set_global(std::string_view name,
                                                         std::string_view value) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global options"));
  }
  CommandRequest command{"set-option", "-g", "--", std::string{name}};
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return applied(run_with_policy(backend_, command));
}

expected<std::vector<OptionEntry>, CommandFailure>
ServerOptions::hooks(std::string_view target) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("session hook context"));
  }
  return show_options_table(backend_, {"show-hooks"}, target);
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::global_hooks() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global hooks"));
  }
  return show_options_table(backend_, {"show-hooks", "-g"}, {});
}

expected<void, CommandFailure>
ServerOptions::set_global_hook(std::string_view name, std::string_view command) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global hooks"));
  }
  CommandRequest request{"set-hook", "-g", "--", std::string{name}};
  request.push_back(CommandArgument::sensitive(std::string{command}));
  return applied(run_with_policy(backend_, request));
}

expected<std::vector<EnvironmentEntry>, CommandFailure>
ServerEnvironment::list() const {
  auto output = run_with_policy(backend_, {"show-environment", "-g"});
  if (!output.has_value()) {
    return unexpected(output.error());
  }
  std::vector<EnvironmentEntry> entries;
  std::size_t start = 0;
  while (start < output->size()) {
    const auto stop = output->find('\n', start);
    const std::string_view line{output->data() + start,
                                (stop == std::string::npos ? output->size() : stop) -
                                    start};
    start = stop == std::string::npos ? output->size() : stop + 1;
    if (line.empty()) {
      continue;
    }
    const auto equals = line.find('=');
    // Bound names may start with '-'; only entries without '=' are removed.
    if (line.front() == '-' && equals == std::string_view::npos) {
      entries.push_back(
          EnvironmentEntry{.name = std::string{line.substr(1)}, .value = std::nullopt});
      continue;
    }
    if (equals == std::string_view::npos) {
      // tmux prints no such line; keeping it as a bound name rather than
      // dropping it means an unexpected shape is visible instead of missing.
      entries.push_back(
          EnvironmentEntry{.name = std::string{line}, .value = std::string{}});
      continue;
    }
    entries.push_back(EnvironmentEntry{.name = std::string{line.substr(0, equals)},
                                       .value = std::string{line.substr(equals + 1)}});
  }
  return entries;
}

expected<void, CommandFailure> ServerEnvironment::set(std::string_view name,
                                                      std::string_view value) const {
  return applied(run_with_policy(backend_, {"set-environment", "-g", "--",
                                            std::string{name}, std::string{value}}));
}

expected<void, CommandFailure> ServerEnvironment::unset(std::string_view name) const {
  return applied(run_with_policy(
      backend_, {"set-environment", "-g", "-u", "--", std::string{name}}));
}

expected<void, CommandFailure> ServerEnvironment::remove(std::string_view name) const {
  return applied(run_with_policy(
      backend_, {"set-environment", "-g", "-r", "--", std::string{name}}));
}

LIBTMUX_NAMESPACE_END
