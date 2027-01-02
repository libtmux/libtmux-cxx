#include "backend.hpp"

#include "libtmux/batch.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <string_view>
#include <variant>

#include "deadline.hpp"
#include "environment.hpp"
#include "process.hpp"
#include "psmux.hpp"
#include "socket_identity.hpp"
#include "support_capabilities.hpp"
#include "support_commands.hpp"

// The ABI macros, not `namespace libtmux::detail`: that spelling opens a
// namespace beside the inline ABI one. A member definition still resolves
// through its class, so the mistake only shows up on a free function, as a
// link error naming a symbol that is defined right here.
LIBTMUX_NAMESPACE_BEGIN
namespace detail {

namespace {

FailureKind kind_of(ProcessError::Kind kind) noexcept {
  switch (kind) {
  case ProcessError::Kind::validation:
    return FailureKind::validation;
  case ProcessError::Kind::spawn:
    return FailureKind::spawn;
  case ProcessError::Kind::pre_exec:
    return FailureKind::pre_exec;
  case ProcessError::Kind::pipe:
  case ProcessError::Kind::output_limit:
    return FailureKind::pipe;
  case ProcessError::Kind::timeout:
    return FailureKind::timeout;
  case ProcessError::Kind::cancelled:
    return FailureKind::cancelled;
  }
  return FailureKind::spawn;
}

// tmux reads a trailing `;` on an argument as a command separator, so a data
// argument that ends in one, a lone `;` included, arrives truncated and, in a
// batch, whatever followed it becomes the next command. A backslash escapes
// it. Only the separator a batch marked as one is left bare. The control
// transport quotes its arguments and needs none of this.
std::string escaped_argument(const CommandArgument& data) {
  const std::string& argument = data.value();
  if (data.is_separator() || argument.empty() || argument.back() != ';') {
    return argument;
  }
  // Exactly one backslash. tmux strips the one immediately before a trailing
  // separator and leaves every other backslash alone, so doubling them here
  // would deliver an extra one.
  std::string escaped = argument;
  escaped.insert(escaped.size() - 1U, 1U, '\\');
  return escaped;
}

std::string text(const std::vector<std::byte>& bytes) {
  std::string out;
  out.reserve(bytes.size());
  for (const std::byte byte : bytes) {
    out.push_back(static_cast<char>(byte));
  }
  return out;
}

std::vector<std::string_view> sensitive_parts(const CommandRequest& command) {
  std::vector<std::string_view> parts;
  for (const CommandArgument& argument : command.arguments()) {
    for (const std::string& part : argument.sensitive_parts()) {
      if (!part.empty() &&
          std::ranges::find(parts, std::string_view{part}) == parts.end()) {
        parts.push_back(part);
      }
    }
  }
  return parts;
}

constexpr std::string_view redaction_marker{"[REDACTED]"};

std::string replace_sensitive_parts(std::string_view text,
                                    const std::vector<std::string_view>& parts,
                                    std::string_view marker) {
  std::string result;
  result.reserve(text.size());
  std::size_t cursor = 0U;
  while (cursor < text.size()) {
    std::size_t match = std::string_view::npos;
    std::size_t length = 0U;
    for (const std::string_view part : parts) {
      const std::size_t candidate = text.find(part, cursor);
      if (candidate < match || (candidate == match && part.size() > length)) {
        match = candidate;
        length = part.size();
      }
    }
    if (match == std::string_view::npos) {
      result.append(text.substr(cursor));
      break;
    }
    result.append(text.substr(cursor, match - cursor));
    result.append(marker);
    cursor = match + length;
  }
  return result;
}

std::string redacted_text(std::string_view text,
                          const std::vector<std::string_view>& parts) {
  std::string_view marker = redaction_marker;
  if (std::ranges::any_of(parts, [](std::string_view part) {
        return redaction_marker.find(part) != std::string_view::npos;
      })) {
    marker = {};
  }
  auto result = replace_sensitive_parts(text, parts, marker);
  if (std::ranges::any_of(parts, [&result](const std::string_view part) {
        return result.find(part) != std::string::npos;
      })) {
    return std::string{marker};
  }
  return result;
}

#if defined(_WIN32)
std::optional<std::string> psmux_session(const std::vector<std::string>& connection,
                                         std::string_view session) {
  if (session.empty()) {
    return std::nullopt;
  }
  if (connection.empty()) {
    return std::string{session};
  }
  if (connection.size() == 2U && connection.front() == "-L") {
    return connection.back() + "__" + std::string{session};
  }
  return std::nullopt;
}

#endif

} // namespace

namespace {

// Back up over a UTF-8 continuation byte (`10xxxxxx`) so a fixed byte budget
// never cuts a multi-byte character in half. At most three steps, since no
// valid UTF-8 sequence is longer than four bytes; a longer run of
// continuation bytes is not valid UTF-8 to begin with, and this still bounds
// how much the cut moves for it.
std::size_t utf8_safe_cut(std::string_view text, std::size_t maximum) {
  std::size_t cut = maximum;
  for (std::size_t back = 0;
       cut > 0 && back < 3U && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U;
       ++back) {
    --cut;
  }
  return cut;
}

} // namespace

std::vector<std::string> wire_argv(const CommandRequest& command) {
  std::vector<std::string> argv;
  argv.reserve(command.size());
  for (const CommandArgument& argument : command.arguments()) {
    argv.push_back(escaped_argument(argument));
  }
  return argv;
}

std::string rendered_command(const CommandRequest& command) {
  constexpr std::size_t maximum = 300U;
  const std::vector<std::string_view> parts = sensitive_parts(command);
  std::string rendered;
  // A `-F` argument's value is a machine format string, backslash-escaped
  // for tmux and often long - naming it as `<format>` reads better in a
  // diagnostic than dumping the whole escaped thing.
  bool previous_was_format_flag = false;
  for (const CommandArgument& argument : command.arguments()) {
    if (!rendered.empty()) {
      rendered.push_back(' ');
    }
    rendered += previous_was_format_flag ? std::string{"<format>"}
                                         : redacted_text(argument.value(), parts);
    previous_was_format_flag = argument.value() == "-F";
    if (rendered.size() > maximum) {
      rendered.resize(utf8_safe_cut(rendered, maximum));
      rendered += "...";
      break;
    }
  }
  return rendered;
}

std::vector<std::string> redacted_argv(const CommandRequest& command) {
  const std::vector<std::string_view> parts = sensitive_parts(command);
  std::vector<std::string> argv;
  argv.reserve(command.size());
  for (const CommandArgument& argument : command.arguments()) {
    // Structured argv keeps `[REDACTED]` even on marker-substring secrets
    // (commit 6a34db12); free-form command/diagnostic text suppresses it.
    argv.push_back(parts.empty() ? argument.value()
                                 : replace_sensitive_parts(argument.value(), parts,
                                                           redaction_marker));
  }
  return argv;
}

namespace {
// Per thread, not per Backend: a Backend is shared between threads, and this
// marks where one thread is in one command.
thread_local std::optional<std::chrono::steady_clock::time_point> dispatch_started;
} // namespace

Backend::Dispatching::Dispatching() noexcept : previous_{dispatch_started} {
  dispatch_started = std::chrono::steady_clock::now();
}

Backend::Dispatching::~Dispatching() noexcept { dispatch_started = previous_; }

std::optional<std::chrono::nanoseconds> Backend::dispatch_elapsed() {
  if (!dispatch_started.has_value()) {
    return std::nullopt;
  }
  return std::chrono::steady_clock::now() - *dispatch_started;
}

namespace {
thread_local bool observer_muted{false};
} // namespace

Backend::SuppressObserver::SuppressObserver() noexcept : previous_{observer_muted} {
  observer_muted = true;
}

Backend::SuppressObserver::~SuppressObserver() noexcept { observer_muted = previous_; }

bool Backend::observer_suppressed() noexcept { return observer_muted; }

void Backend::observe(const CommandRequest& command, const CommandFailure* failure,
                      std::optional<std::chrono::nanoseconds> elapsed) const {
  if (!observer_ || observer_suppressed()) {
    return;
  }
  const std::vector<std::string> argv = redacted_argv(command);
  // `not_started` is this library's own word for nothing having been
  // dispatched, so there is no duration to report however far into the
  // dispatch the refusal happened.
  const bool ran =
      failure == nullptr || failure->delivery != DeliveryStatus::not_started;
  observer_(CommandReport{.command = rendered_command(command),
                          .argv = argv,
                          .failure = failure,
                          .elapsed =
                              ran ? (elapsed.has_value() ? elapsed : dispatch_elapsed())
                                  : std::nullopt});
}

CommandFailure Backend::redact(CommandFailure failure,
                               const CommandRequest& command) const {
  failure.diagnostic = redacted_text(failure.diagnostic, sensitive_parts(command));
  return failure;
}

expected<std::string, CommandFailure>
Backend::report_failure(const CommandRequest& command, CommandFailure failure,
                        std::optional<std::chrono::nanoseconds> elapsed) const {
  failure = redact(std::move(failure), command);
  observe(command, &failure, elapsed);
  return unexpected(std::move(failure));
}

expected<PreparedAttach, CommandFailure>
Backend::prepare_attach(std::string_view target) const {
#if defined(_WIN32)
  static_cast<void>(target);
  return unexpected(CommandFailure{
      .kind = FailureKind::unsupported,
      .delivery = DeliveryStatus::not_started,
      .exit_code = 0,
      .diagnostic =
          "psmux cannot bind an attach command to a captured session safely"});
#else
  auto route = socket_alias();
  if (route == nullptr) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic = "this backend cannot retain an exact attach route"});
  }
  std::vector<std::string> command{policy().tmux_binary.string()};
  const auto& selector = connection();
  command.insert(command.end(), selector.begin(), selector.end());
  // The server this was prepared for may be gone by the time a terminal runs
  // it, and attach-session would otherwise start another in its place.
  command.emplace_back("-N");
  command.emplace_back("attach-session");
  command.emplace_back("-t");
  command.emplace_back(target);
  return PreparedAttach{.argv = std::move(command), .route = std::move(route)};
#endif
}

SubprocessBackend::SubprocessBackend(std::vector<std::string> connection,
                                     std::string socket_path,
                                     std::string selected_socket_path,
                                     std::string identity,
                                     std::shared_ptr<const SocketAlias> socket_alias,
                                     bool socket_missing, bool startable,
                                     std::optional<std::string> startup_configuration,
                                     CommandObserver observer, ExecutionPolicy policy)
    : Backend{std::move(observer), std::move(policy)},
      connection_{std::move(connection)}, identity_{std::move(identity)},
      socket_path_{std::move(socket_path)},
      selected_socket_path_{std::move(selected_socket_path)},
      socket_alias_{std::move(socket_alias)}, socket_missing_{socket_missing},
      startable_{startable}, startup_configuration_{std::move(startup_configuration)} {}

expected<std::shared_ptr<const SubprocessBackend>, CommandFailure>
SubprocessBackend::open(const std::vector<std::string>& connection,
                        CommandObserver observer, ExecutionPolicy policy) {
  const std::string selected = resolved_socket_path(connection).value_or(std::string{});
  auto endpoint = bind_socket_endpoint(connection);
  if (!endpoint.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::pipe,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(endpoint.error())});
  }
  auto backend = std::shared_ptr<SubprocessBackend>{new SubprocessBackend{
      std::move(endpoint->connection), std::move(endpoint->socket_path), selected,
      std::move(endpoint->identity), std::move(endpoint->alias), endpoint->missing,
      false, std::nullopt, std::move(observer), std::move(policy)}};
  return std::shared_ptr<const SubprocessBackend>{std::move(backend)};
}

expected<std::shared_ptr<const SubprocessBackend>, CommandFailure>
SubprocessBackend::open_startable(const std::vector<std::string>& connection,
                                  std::optional<std::string> configuration,
                                  CommandObserver observer, ExecutionPolicy policy) {
  const std::string selected = resolved_socket_path(connection).value_or(std::string{});
  auto endpoint = bind_socket_endpoint(connection);
  if (!endpoint.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::pipe,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(endpoint.error())});
  }
  if (endpoint->missing) {
    const auto resolved = resolved_socket_path(connection);
    if (!resolved.has_value()) {
      return unexpected(CommandFailure{
          .kind = FailureKind::validation,
          .delivery = DeliveryStatus::not_started,
          .exit_code = 0,
          .diagnostic = "the startable tmux socket path could not be resolved"});
    }
    // Keep the caller's own selector, not a `-S <resolved path>` of our own:
    // tmux only creates the missing `tmux-<uid>` directory a socket lives
    // under when *it* resolves the path (no `-S`, or `-L`), and does not
    // when handed one by `-S`. Forcing `-S` here made the first command
    // this backend ever ran — the `start-server`/`new-session` that has to
    // create that directory — the one command guaranteed to skip the step
    // that creates it. tmux's own client then reports "error creating
    // <path>" on stderr but still exits 0, so nothing here saw it fail.
    endpoint->connection = connection;
    endpoint->socket_path = *resolved;
    endpoint->identity = "pending:" + *resolved;
    endpoint->alias.reset();
  }
  auto backend = std::shared_ptr<SubprocessBackend>{new SubprocessBackend{
      std::move(endpoint->connection), std::move(endpoint->socket_path), selected,
      std::move(endpoint->identity), std::move(endpoint->alias), endpoint->missing,
      true, std::move(configuration), std::move(observer), std::move(policy)}};
  return std::shared_ptr<const SubprocessBackend>{std::move(backend)};
}

expected<PreparedAttach, CommandFailure>
SubprocessBackend::prepare_attach(std::string_view target) const {
  if (socket_missing_.load(std::memory_order_acquire)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::missing,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic =
            "this handle predates the socket; reopen it after the server starts"});
  }
  return Backend::prepare_attach(target);
}

expected<std::string, CommandFailure>
SubprocessBackend::run(const CommandRequest& command,
                       std::optional<std::chrono::milliseconds> timeout,
                       std::optional<std::size_t> output_limit) const {
  return run_scoped(command, std::nullopt, timeout, output_limit);
}

Backend::Answer
SubprocessBackend::answer(const CommandRequest& command,
                          std::optional<std::chrono::milliseconds> timeout,
                          std::optional<std::size_t> output_limit) const {
  std::string printed;
  auto reply = run_scoped(command, std::nullopt, timeout, output_limit, &printed);
  if (reply.has_value()) {
    return Answer{.output = *std::move(reply), .failure = std::nullopt};
  }
  return Answer{.output = std::move(printed), .failure = std::move(reply.error())};
}

expected<std::string, CommandFailure>
SubprocessBackend::run_unobserved(const CommandRequest& command,
                                  std::optional<std::chrono::milliseconds> timeout,
                                  std::optional<std::size_t> output_limit) const {
  const bool version_query =
      command.size() == 1U && command.arguments().front().value() == "-V";
  if (socket_missing_.load() && !version_query) {
    return interpret_failure_unobserved(
        command,
        CommandFailure{
            .kind = FailureKind::missing,
            .delivery = DeliveryStatus::not_started,
            .exit_code = 0,
            .diagnostic =
                "this handle predates the socket; reopen it after the server starts"});
  }
  auto prepared = prepare_request(command, std::nullopt, timeout, output_limit);
  if (!prepared.has_value()) {
    return interpret_failure_unobserved(command, std::move(prepared.error()));
  }
  if (prepared->absent_noop) {
    return std::string{};
  }
  ProcessRequest request = std::move(prepared->request);
  const auto allowed_bytes = request.capture_limit;
  auto reply = run_process(request);
  if (!reply.has_value()) {
    return interpret_failure_unobserved(
        command, CommandFailure{.kind = kind_of(reply.error().kind),
                                .delivery = reply.error().delivery,
                                .exit_code = -1,
                                .diagnostic = std::move(reply.error().diagnostic)});
  }
  return interpret_unobserved(command, allowed_bytes, *std::move(reply));
}

#if defined(_WIN32)
expected<std::string, CommandFailure> SubprocessBackend::run_cancellable(
    const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit, const CancellationProbe& cancelled) const {
  const bool version_query =
      command.size() == 1U && command.arguments().front().value() == "-V";
  if (socket_missing_.load() && !version_query) {
    return report_failure(
        command,
        CommandFailure{
            .kind = FailureKind::missing,
            .delivery = DeliveryStatus::not_started,
            .exit_code = 0,
            .diagnostic =
                "this handle predates the socket; reopen it after the server starts"});
  }
  ProcessRequest request = build_request(command, std::nullopt, timeout, output_limit);
  const auto allowed_bytes = request.capture_limit;
  auto reply = run_process(request, cancelled);
  if (!reply.has_value()) {
    return report_failure(command,
                          CommandFailure{.kind = kind_of(reply.error().kind),
                                         .delivery = reply.error().delivery,
                                         .exit_code = -1,
                                         .diagnostic = reply.error().diagnostic});
  }
  return interpret(command, allowed_bytes, *std::move(reply));
}

expected<std::string, CommandFailure> SubprocessBackend::run_cancellable_unobserved(
    const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit, const CancellationProbe& cancelled,
    ProcessTransportEntry entry) const {
  const bool version_query =
      command.size() == 1U && command.arguments().front().value() == "-V";
  if (socket_missing_.load() && !version_query) {
    return interpret_failure_unobserved(
        command,
        CommandFailure{
            .kind = FailureKind::missing,
            .delivery = DeliveryStatus::not_started,
            .exit_code = 0,
            .diagnostic =
                "this handle predates the socket; reopen it after the server starts"});
  }
  ProcessRequest request = build_request(command, std::nullopt, timeout, output_limit);
  const auto allowed_bytes = request.capture_limit;
  auto reply = run_process(request, cancelled, entry);
  if (!reply.has_value()) {
    return interpret_failure_unobserved(
        command, CommandFailure{.kind = kind_of(reply.error().kind),
                                .delivery = reply.error().delivery,
                                .exit_code = -1,
                                .diagnostic = std::move(reply.error().diagnostic)});
  }
  return interpret_unobserved(command, allowed_bytes, *std::move(reply));
}
#endif

expected<std::string, CommandFailure> SubprocessBackend::run_in_session(
    const CommandRequest& command, std::string_view session_id,
    std::string_view session_name, std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit) const {
#if defined(_WIN32)
  const auto reported = [this, &command](CommandFailure failure) {
    return report_failure(command, std::move(failure));
  };
  for (const CommandArgument& argument : command.arguments()) {
    if (libtmux_psmux::unsafe_command_argument(argument.value())) {
      CommandFailure failure{
          .kind = FailureKind::validation,
          .delivery = DeliveryStatus::not_started,
          .exit_code = 0,
          .diagnostic =
              "psmux cannot preserve semicolons or newlines in typed arguments"};
      return reported(std::move(failure));
    }
  }
  if (session_id.empty() || session_name.empty()) {
    CommandFailure failure{.kind = FailureKind::validation,
                           .delivery = DeliveryStatus::not_started,
                           .exit_code = 0,
                           .diagnostic =
                               "psmux cannot route an entity without its session"};
    return reported(std::move(failure));
  }

  const auto started = std::chrono::steady_clock::now();
  auto belongs = session_belongs(session_id, session_name, timeout);
  if (!belongs.has_value()) {
    return unexpected(belongs.error());
  }
  if (!*belongs) {
    CommandFailure failure{.kind = FailureKind::missing,
                           .delivery = DeliveryStatus::replied,
                           .exit_code = 0,
                           .diagnostic =
                               "tmux has no session " + std::string{session_name}};
    return reported(std::move(failure));
  }
  if (timeout.has_value()) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    if (elapsed >= *timeout) {
      CommandFailure failure{.kind = FailureKind::timeout,
                             .delivery = DeliveryStatus::not_started,
                             .exit_code = 0,
                             .diagnostic = "psmux session validation exhausted the "
                                           "command deadline"};
      return reported(std::move(failure));
    }
    timeout = *timeout - elapsed;
  }
  return run_scoped(command, session_name, timeout, output_limit);
#else
  static_cast<void>(session_id);
  static_cast<void>(session_name);
  return run_scoped(command, std::nullopt, timeout, output_limit);
#endif
}

expected<bool, CommandFailure> SubprocessBackend::session_belongs(
    std::string_view session_id, std::string_view session_name,
    std::optional<std::chrono::milliseconds> timeout) const {
#if defined(_WIN32)
  auto reply = run_scoped({"display-message", "-p", "-t", ":", "#{session_id}"},
                          session_name, timeout, std::nullopt);
  if (!reply.has_value()) {
    if (reply.error().kind == FailureKind::missing ||
        (reply.error().kind == FailureKind::refused &&
         libtmux_psmux::missing_session(reply.error().diagnostic))) {
      return false;
    }
    return unexpected(reply.error());
  }
  while (!reply->empty() && (reply->back() == '\n' || reply->back() == '\r')) {
    reply->pop_back();
  }
  return *reply == session_id;
#else
  static_cast<void>(session_id);
  static_cast<void>(session_name);
  static_cast<void>(timeout);
  return true;
#endif
}

expected<void, CommandFailure> SubprocessBackend::async_preflight() const {
  if (!socket_missing_.load(std::memory_order_acquire)) {
    return {};
  }
  return unexpected(CommandFailure{
      .kind = FailureKind::missing,
      .delivery = DeliveryStatus::not_started,
      .exit_code = 0,
      .diagnostic =
          "this handle predates the socket; reopen it after the server starts"});
}

ProcessRequest SubprocessBackend::build_request(
    const CommandRequest& command, std::optional<std::string_view> session,
    std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit, const EndpointVersion* checked) const {
  ProcessRequest request;
  const auto& active_connection = connection();
  request.executable = policy().tmux_binary;
  request.timeout = timeout;
#if defined(_WIN32)
  // Warm claiming reserializes the caller's cwd into psmux's line protocol.
  request.environment = libtmux_env::psmux_child_environment();
  if (session.has_value()) {
    if (auto target = psmux_session(active_connection, *session); target.has_value()) {
      request.environment.emplace_back("PSMUX_TARGET_SESSION", std::move(*target));
    }
  }
#else
  static_cast<void>(session);
#endif
  if (output_limit.has_value()) {
    request.capture_limit = *output_limit;
  }
  request.arguments.reserve(active_connection.size() + command.size() + 1U);
  // Force UTF-8. The field separator this library asks tmux to print between
  // format values is U+241E, and a tmux that has decided the terminal is not
  // UTF-8 replaces it with an underscore — at which point every row fails to
  // split and every listing on the server fails. The control transport has
  // always passed this flag; the subprocess one is the reason a caller in a C
  // locale sees a library that cannot read anything.
  request.arguments.push_back(Argument{"-u"});
  if (socket_missing_.load(std::memory_order_acquire) && startable_ &&
      startup_configuration_.has_value()) {
    request.arguments.push_back(Argument{"-f"});
    request.arguments.push_back(Argument{*startup_configuration_});
  }
  for (const std::string& argument : active_connection) {
    request.arguments.push_back(Argument{argument});
  }
  if (checked != nullptr) {
    // A daemon that has gone is never restarted by this client binary, which
    // may be older than the one that was checked. Only a handle that exists
    // to start a server, and found none, lets the command start one.
    if (checked->live || !startable_) {
      request.arguments.push_back(Argument{"-N"});
    }
    if (checked->live) {
      for (Argument& argument : version_fence(checked->token, fence_marker_)) {
        request.arguments.push_back(std::move(argument));
      }
    }
  }
  for (const CommandArgument& argument : command.arguments()) {
    request.arguments.push_back(Argument{
        escaped_argument(argument), static_cast<Sensitivity>(argument.sensitivity())});
  }

  return request;
}

expected<void, CommandFailure>
SubprocessBackend::publish_started_endpoint(std::string_view start_stderr) const {
  auto endpoint = bind_socket_endpoint(connection_);
  if (!endpoint.has_value()) {
    return unexpected(CommandFailure{
        .kind = FailureKind::pipe,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "tmux started but its exact endpoint could not be retained: " +
                      std::move(endpoint.error())});
  }
  if (endpoint->missing || endpoint->identity.empty()) {
    // tmux can print its own reason (e.g. "error creating <path>: No such
    // file or directory" for a `-S` selector under a missing parent
    // directory) and still exit 0 - the same stderr-but-exit-0 quirk guarded
    // against elsewhere in this file. Surface it instead of a causeless
    // message when tmux gave one; say plainly that it gave none rather than
    // inventing one.
    std::string diagnostic =
        "tmux started but its exact endpoint was not available to retain";
    if (start_stderr.empty()) {
      diagnostic += ": tmux gave no reason";
    } else {
      diagnostic += ": " + std::string{start_stderr};
    }
    return unexpected(CommandFailure{.kind = FailureKind::missing,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = std::move(diagnostic)});
  }

  auto published = std::make_shared<const PublishedEndpoint>(PublishedEndpoint{
      .connection = std::move(endpoint->connection),
      .socket_path = std::move(endpoint->socket_path),
      .identity = std::move(endpoint->identity),
      .alias = std::move(endpoint->alias),
  });
  started_endpoint_ = std::move(published);
  // Release last: every reader acquires this flag before touching the pointer
  // above, so this store is what makes the endpoint visible to them.
  socket_missing_.store(false, std::memory_order_release);
  return {};
}

expected<std::string, CommandFailure> SubprocessBackend::run_scoped(
    const CommandRequest& command, std::optional<std::string_view> session,
    std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit, std::string* printed) const {
  const auto deadline = Deadline::within(timeout);
  std::unique_lock startup_lock{startup_mutex_, std::defer_lock};
  if (socket_missing_.load(std::memory_order_acquire) &&
      !startup_lock.try_lock_until(deadline.time_point())) {
    return report_failure(command, Deadline::exhausted("waiting for server startup"));
  }
  const bool version_query =
      command.size() == 1U && command.arguments().front().value() == "-V";
  const bool starts_server =
      !command.empty() && (command.arguments().front().value() == "new-session" ||
                           command.arguments().front().value() == "start-server");
  const bool publishes_started_endpoint =
      socket_missing_.load(std::memory_order_acquire) && startable_ && starts_server;
  if (socket_missing_.load(std::memory_order_acquire) && !version_query &&
      (!startable_ || !starts_server)) {
    return report_failure(
        command,
        CommandFailure{
            .kind = FailureKind::missing,
            .delivery = DeliveryStatus::not_started,
            .exit_code = 0,
            .diagnostic =
                "this handle predates the socket; reopen it after the server starts"});
  }
  auto prepared = prepare_request(command, session, deadline.remaining(), output_limit);
  if (!prepared.has_value()) {
    return report_failure(command, std::move(prepared.error()));
  }
  if (prepared->absent_noop) {
    observe(command, nullptr);
    return std::string{};
  }
  ProcessRequest request = std::move(prepared->request);
  // From here down the command is actually dispatched, so this is what its
  // duration means. Everything refused above it never ran, and reports none.
  const Dispatching dispatching;

  // `CommandObserver` is told about every command, and these two are the
  // commands most worth seeing: one where tmux never started, and one where
  // the answer was too big to keep. Returning without a word left exactly the
  // failures a caller is debugging out of the log they turned on to debug them.
  const auto reported = [this, &command](CommandFailure failure) {
    return report_failure(command, std::move(failure));
  };

  // Read before the request is handed over, because the engine takes it.
  const auto allowed_bytes = request.capture_limit;
  auto reply = run_process(request);
  if (!reply.has_value()) {
    return reported(CommandFailure{.kind = kind_of(reply.error().kind),
                                   .delivery = reply.error().delivery,
                                   .exit_code = -1,
                                   .diagnostic = std::move(reply.error().diagnostic)});
  }

  // Captured before the reply's bytes are consumed below: a successful
  // (exit 0) first-start command still discards its stdout-only text, and
  // publish_started_endpoint's own diagnostic is the only place this stderr
  // is still wanted.
  std::string start_stderr =
      publishes_started_endpoint ? text(reply->stderr_bytes) : std::string{};
  while (!start_stderr.empty() &&
         (start_stderr.back() == '\n' || start_stderr.back() == '\r')) {
    start_stderr.pop_back();
  }

  std::string output;
  auto interpreted = interpret_reply(command, allowed_bytes, *reply,
                                     !publishes_started_endpoint, &output);
  const bool answered_and_failed = !interpreted.has_value() && !output.empty();
  if (printed != nullptr) {
    *printed = std::move(output);
  }
  if (!publishes_started_endpoint) {
    return interpreted;
  }
  if (!interpreted.has_value()) {
    // A hook can fail the command after it made its session, and the server
    // then runs on. A command that made nothing prints nothing.
    if (answered_and_failed) {
      if (const auto published = publish_started_endpoint(start_stderr);
          !published.has_value()) {
        interpreted.error().diagnostic += "; " + published.error().diagnostic;
      }
    }
    observe(command, &interpreted.error());
    return interpreted;
  }
  if (auto published = publish_started_endpoint(start_stderr); !published.has_value()) {
    return reported(std::move(published.error()));
  }
  observe(command, nullptr);
  return interpreted;
}

expected<std::string, CommandFailure>
SubprocessBackend::interpret_failure(const CommandRequest& command,
                                     CommandFailure failure) const {
  return report_failure(command, std::move(failure));
}

expected<std::string, CommandFailure>
SubprocessBackend::interpret_failure_unobserved(const CommandRequest& command,
                                                CommandFailure failure) const {
  return unexpected(redact(std::move(failure), command));
}

expected<std::string, CommandFailure>
SubprocessBackend::interpret(const CommandRequest& command, std::size_t allowed_bytes,
                             const ProcessReply& reply) const {
  return interpret_reply(command, allowed_bytes, reply, true);
}

expected<std::string, CommandFailure>
SubprocessBackend::interpret_unobserved(const CommandRequest& command,
                                        std::size_t allowed_bytes,
                                        const ProcessReply& reply) const {
  return interpret_reply(command, allowed_bytes, reply, false);
}

expected<std::string, CommandFailure>
SubprocessBackend::interpret_reply(const CommandRequest& command,
                                   std::size_t allowed_bytes, const ProcessReply& reply,
                                   bool notify_observer, std::string* printed) const {
  const auto reported = [this, &command](CommandFailure failure) {
    return report_failure(command, std::move(failure));
  };
  const auto failed = [this, &command, notify_observer,
                       &reported](CommandFailure failure) {
    if (notify_observer) {
      return reported(std::move(failure));
    }
    return interpret_failure_unobserved(command, std::move(failure));
  };
  const ProcessReply* const reply_ptr = &reply;
  if (reply_ptr->output_truncated) {
    // The runner bounds what it will hold. Returning the prefix as a complete
    // answer is the one outcome a caller cannot detect: the last line is cut
    // mid-way and looks like data.
    return failed(CommandFailure{.kind = FailureKind::truncated,
                                 .delivery = DeliveryStatus::replied,
                                 .exit_code = 0,
                                 .diagnostic = "tmux produced more output than the " +
                                               std::to_string(allowed_bytes) +
                                               " byte limit this call allowed for"});
  }

  std::string out = text(reply_ptr->stdout_bytes);
  // A signalled tmux is a failure with no exit code of its own.
  const auto* exited = std::get_if<Exited>(&reply_ptr->termination);
  if (exited != nullptr && exited->code != 0 &&
      fence_fired(text(reply_ptr->stderr_bytes), fence_marker_)) {
    // The daemon at this endpoint is no longer the one checked, and tmux
    // stopped the command list before the command ran.
    {
      const std::lock_guard cached{version_cache_mutex_};
      version_cache_.reset();
    }
    return failed(replaced_daemon());
  }
  if (exited != nullptr && exited->code != 0 &&
      endpoint_is_absent(text(reply_ptr->stderr_bytes))) {
    // The daemon checked earlier is gone, so the next command must ask again
    // rather than trust it. Stopping a server that is already stopped is not
    // a failure.
    {
      const std::lock_guard cached{version_cache_mutex_};
      version_cache_.reset();
    }
    if (command.size() == 1U && command.arguments().front().value() == "kill-server") {
      if (notify_observer) {
        observe(command, nullptr);
      }
      return std::string{};
    }
  }
  if (exited == nullptr || exited->code != 0) {
    // tmux reports why it refused on stderr, so a diagnostic built from
    // stdout alone is empty for every ordinary failure.
    std::string diagnostic = text(reply_ptr->stderr_bytes);
    if (diagnostic.empty()) {
      diagnostic = out;
    }
    if (printed != nullptr) {
      *printed = std::move(out);
    }
    // tmux ends its message with a newline, and a caller putting the
    // diagnostic into a field of its own does not want one.
    while (!diagnostic.empty() &&
           (diagnostic.back() == '\n' || diagnostic.back() == '\r')) {
      diagnostic.pop_back();
    }
    // tmux was invoked with the private hard-link alias `pin_under`
    // substitutes for `-S`, so a message tmux builds from its own
    // arguments (e.g. "no server running on <socket>") names that alias
    // rather than the path the operator configured. Name theirs.
    const std::string_view alias = socket_path();
    const std::string_view operator_path = selected_socket_path();
    if (!alias.empty() && !operator_path.empty() && alias != operator_path) {
      std::size_t position = diagnostic.find(alias);
      while (position != std::string::npos) {
        diagnostic.replace(position, alias.size(), operator_path);
        position = diagnostic.find(alias, position + operator_path.size());
      }
    }
    // And which command it was: on its own, "can't find session: work" leaves
    // the reader to work out where in their program it came from.
    diagnostic += " (running: " + rendered_command(command) + ")";
    return failed(CommandFailure{.kind = FailureKind::refused,
                                 .delivery = DeliveryStatus::replied,
                                 .exit_code = exited == nullptr ? -1 : exited->code,
                                 .diagnostic = std::move(diagnostic)});
  }
  if (notify_observer) {
    observe(command, nullptr);
  }
  return out;
}

expected<EndpointVersion, CommandFailure> SubprocessBackend::check_version(
    std::optional<std::chrono::milliseconds> timeout) const {
  {
    const std::lock_guard cached{version_cache_mutex_};
    if (version_cache_.has_value()) {
      return *version_cache_;
    }
  }
  auto endpoint = query_endpoint(policy().tmux_binary, connection(),
                                 timeout.value_or(std::chrono::seconds{30}));
  if (!endpoint.has_value()) {
    return unexpected(std::move(endpoint.error()));
  }
  if (auto supported = require_supported(*endpoint); !supported.has_value()) {
    return unexpected(std::move(supported.error()));
  }
  if (endpoint->live) {
    const std::lock_guard cached{version_cache_mutex_};
    version_cache_ = *endpoint;
  }
  return *std::move(endpoint);
}

expected<std::optional<EndpointVersion>, CommandFailure>
SubprocessBackend::check_command(
    const CommandRequest& command,
    std::optional<std::chrono::milliseconds> timeout) const {
#if defined(_WIN32)
  static_cast<void>(command);
  static_cast<void>(timeout);
  return std::optional<EndpointVersion>{};
#else
  if (command.empty()) {
    return unexpected(version_check_failure(
        FailureKind::validation, "a tmux command needs at least a command name"));
  }
  const std::string& name = command.arguments().front().value();
  // The executable's own diagnostics answer without a daemon and authorize
  // nothing.
  if (command.size() == 1U && (name == "-V" || name == "-h")) {
    return std::optional<EndpointVersion>{};
  }
  if (name.starts_with('-')) {
    return unexpected(version_check_failure(
        FailureKind::validation,
        "'" + name + "' is a tmux client flag; commands are dispatched by name"));
  }
  auto checked = check_version(timeout);
  if (!checked.has_value()) {
    return unexpected(std::move(checked.error()));
  }
  // A command written by hand meets the gates the typed calls meet, before the
  // call, and in whatever spelling and position tmux would accept it.
  if (auto refusal = support::commands::refuse_literal(
          wire_argv(command), checked->version, checked->live)) {
    return unexpected(std::move(*refusal));
  }
  return std::optional<EndpointVersion>{*std::move(checked)};
#endif
}

SubprocessBackend::PreparedRequest SubprocessBackend::assemble_request(
    const CommandRequest& command, std::optional<std::string_view> session,
    std::optional<std::chrono::milliseconds> timeout,
    std::optional<std::size_t> output_limit,
    const std::optional<EndpointVersion>& checked, bool allow_noop) const {
  if (!checked.has_value()) {
    return PreparedRequest{build_request(command, session, timeout, output_limit),
                           false};
  }
  if (allow_noop && !checked->live && command.size() == 1U &&
      command.arguments().front().value() == "kill-server") {
    return PreparedRequest{{}, true};
  }
  return PreparedRequest{
      build_request(command, session, timeout, output_limit, &*checked), false};
}

expected<SubprocessBackend::PreparedRequest, CommandFailure>
SubprocessBackend::prepare_request(const CommandRequest& command,
                                   std::optional<std::string_view> session,
                                   std::optional<std::chrono::milliseconds> timeout,
                                   std::optional<std::size_t> output_limit,
                                   bool allow_noop) const {
  // The version check and the command are paid out of one budget: the probe
  // takes what it needs, and the command gets what is left.
  const auto deadline = Deadline::within(timeout);
  auto checked = check_command(command, deadline.remaining());
  if (!checked.has_value()) {
    return unexpected(std::move(checked.error()));
  }
  if (deadline.expired()) {
    return unexpected(Deadline::exhausted("the version check"));
  }
  return assemble_request(command, session, deadline.remaining(), output_limit,
                          *checked, allow_noop);
}

expected<void, CommandFailure> SubprocessBackend::check_release() const {
#if defined(_WIN32)
  return {};
#else
  auto checked = check_version(policy().timeout.value_or(std::chrono::seconds{30}));
  if (!checked.has_value()) {
    return unexpected(std::move(checked.error()));
  }
  return {};
#endif
}

expected<Version, CommandFailure> SubprocessBackend::version() const {
#if !defined(_WIN32)
  // A daemon checked earlier is remembered until a fence finds it replaced or
  // a command finds it gone, so the version of one daemon is read once.
  {
    const std::lock_guard cached{version_cache_mutex_};
    if (version_cache_.has_value()) {
      return version_cache_->version;
    }
  }
  auto endpoint = query_endpoint(policy().tmux_binary, connection(),
                                 policy().timeout.value_or(std::chrono::seconds{30}));
  if (!endpoint.has_value()) {
    return unexpected(std::move(endpoint.error()));
  }
  if (endpoint->live && require_supported(*endpoint).has_value()) {
    const std::lock_guard cached{version_cache_mutex_};
    version_cache_ = *endpoint;
  }
  return endpoint->version;
#else
  {
    const std::lock_guard cached{version_mutex_};
    if (version_.has_value()) {
      return *version_;
    }
  }
  auto output = run({"-V"}, policy().timeout, policy().output_limit);
  if (!output.has_value()) {
    return unexpected(output.error());
  }
  const auto version = parse_version(*output);
  if (!version.has_value()) {
    return unexpected(CommandFailure{.kind = FailureKind::refused,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "tmux -V printed " + *output});
  }
  const std::lock_guard cached{version_mutex_};
  version_ = *version;
  return *version;
#endif
}

} // namespace detail
LIBTMUX_NAMESPACE_END
