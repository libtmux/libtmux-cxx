#include "libtmux/program.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/format.hpp"
#include "libtmux/server.hpp"
#include "libtmux/snapshot.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "acquire.hpp"
#include "backend.hpp"
#include "deadline.hpp"
#include "support_capabilities.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace {

// Holds the pane open until `remain-on-exit` is set on it: a program started
// first could end before the option exists, and its status would go with it.
constexpr std::string_view kPlaceholder{"sleep"};
constexpr std::string_view kPlaceholderSeconds{"2147483647"};

// tmux gives up on a format after 100 ms, and a busy machine can use that up.
constexpr int kAttempts{3};

// How a pane stands, in the order `standing` asks for it.
struct Standing {
  std::string process;
  std::string dead;
  std::string exit_status;
  std::string signal;
};
constexpr std::string_view kStandingOpening{"libtmux-program␞"};
constexpr std::array<std::string_view, 6> kStandingFields{
    "libtmux-program", "#{pane_id}",          "#{pane_pid}",
    "#{pane_dead}",    "#{pane_dead_status}", "#{pane_dead_signal}"};

// The signals every POSIX platform numbers alike. Outside this list one
// number is a different signal on a different platform.
struct NamedSignal {
  std::string_view name;
  int number;
};
constexpr std::array<NamedSignal, 12> kPortableSignals{{
    {"HUP", 1},
    {"INT", 2},
    {"QUIT", 3},
    {"ILL", 4},
    {"TRAP", 5},
    {"ABRT", 6},
    {"FPE", 8},
    {"KILL", 9},
    {"SEGV", 11},
    {"PIPE", 13},
    {"ALRM", 14},
    {"TERM", 15},
}};

[[nodiscard]] CommandFailure rejected(std::string diagnostic) {
  return CommandFailure{.kind = FailureKind::validation,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = std::move(diagnostic)};
}

[[nodiscard]] CommandFailure malformed(const Standing& seen) {
  return CommandFailure{.kind = FailureKind::refused,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "tmux answered a program's status as \"" +
                                      seen.dead + "|" + seen.exit_status + "|" +
                                      seen.signal + "\""};
}

[[nodiscard]] detail::Backend::Answer ask(const detail::Backend& backend,
                                          const CommandRequest& command) {
  const ExecutionPolicy& policy = backend.policy();
  return backend.answer(command, policy.timeout, policy.output_limit);
}

// The id tmux printed for a pane it made. The hooks that run after the command
// print after it.
[[nodiscard]] std::optional<std::string> first_pane_id(std::string_view output) {
  while (!output.empty()) {
    const std::string_view line = output.substr(0, output.find('\n'));
    if (line.size() > 1U && line.front() == '%' &&
        std::ranges::all_of(line.substr(1U), [](const char digit) {
          return digit >= '0' && digit <= '9';
        })) {
      return std::string{line};
    }
    output.remove_prefix(std::min(output.size(), line.size() + 1U));
  }
  return std::nullopt;
}

// The `fields` values in `output` from the line that begins with `opening`,
// each followed by the separator. A user's hook can print lines before and
// after them. Nothing when tmux gave up on the format: it then prints what it
// has, without the rest of the text, and exits 0.
[[nodiscard]] std::optional<std::string_view>
record_in(std::string_view output, std::string_view opening, std::size_t fields) {
  std::size_t start = 0;
  while (!output.substr(start).starts_with(opening)) {
    start = output.find('\n', start);
    if (start == std::string_view::npos) {
      return std::nullopt;
    }
    ++start;
  }
  std::size_t end = start;
  for (std::size_t field = 0; field < fields; ++field) {
    end = output.find(kFormatSeparator, end);
    if (end == std::string_view::npos) {
      return std::nullopt;
    }
    end += kFormatSeparator.size();
  }
  return output.substr(start, end - start);
}

// What a call reports when tmux gave up on every answer it was asked for. No
// other failure is a timeout tmux replied to.
[[nodiscard]] CommandFailure cut_short(std::string_view pane) {
  return CommandFailure{.kind = FailureKind::timeout,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "tmux ran out of time to describe pane " +
                                      std::string{pane}};
}

[[nodiscard]] bool is_cut_short(const CommandFailure& failure) {
  return failure.kind == FailureKind::timeout &&
         failure.delivery == DeliveryStatus::replied;
}

[[nodiscard]] CommandFailure missing_pane(std::string_view pane) {
  return CommandFailure{.kind = FailureKind::missing,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "tmux has no pane " + std::string{pane}};
}

[[nodiscard]] CommandRequest standing_request(const std::string& pane) {
  std::string format;
  for (const std::string_view field : kStandingFields) {
    format += field;
    format += kFormatSeparator;
  }
  return {"display-message", "-p", "-t", pane, "--", std::move(format)};
}

// tmux answers for some other pane, or with nothing, when `pane` has gone.
[[nodiscard]] expected<Standing, CommandFailure>
standing_in(const detail::Backend::Answer& answer, const std::string& pane) {
  const auto record =
      record_in(answer.output, kStandingOpening, kStandingFields.size());
  if (!record.has_value()) {
    return unexpected(answer.failure.value_or(cut_short(pane)));
  }
  std::vector<std::string_view> values;
  if (!detail::split_row(*record, kStandingFields.size(), values) ||
      values[1] != pane) {
    return unexpected(missing_pane(pane));
  }
  return Standing{.process = std::string{values[2]},
                  .dead = std::string{values[3]},
                  .exit_status = std::string{values[4]},
                  .signal = std::string{values[5]}};
}

[[nodiscard]] expected<Standing, CommandFailure>
standing(const detail::Backend& backend, const std::string& pane) {
  for (int attempt = 1;; ++attempt) {
    auto seen = standing_in(ask(backend, standing_request(pane)), pane);
    if (seen.has_value() || !is_cut_short(seen.error()) || attempt == kAttempts) {
      return seen;
    }
  }
}

// A pane somebody respawned holds a process this did not start. tmux 3.8
// answers no process id for a pane whose process has ended, which says nothing.
[[nodiscard]] std::optional<CommandFailure> replaced(const Pane& pane,
                                                     std::string_view process) {
  const std::string started = std::to_string(pane.pid());
  if (process.empty() || process == started) {
    return std::nullopt;
  }
  return CommandFailure{.kind = FailureKind::missing,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "pane " + pane.id().str() +
                                      " no longer runs the program started in it "
                                      "as process " +
                                      started + ": tmux reports process " +
                                      std::string{process}};
}

[[nodiscard]] std::optional<int> whole_number(std::string_view text) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped, code] = std::from_chars(text.data(), end, value);
  if (text.empty() || code != std::errc{} || stopped != end || value < 0) {
    return std::nullopt;
  }
  return value;
}

// `TERM`, `term` and `SIGTERM` are one name: sys_signame is lower case on
// macOS and upper case on OpenBSD. Read as ASCII, whatever the locale.
[[nodiscard]] std::optional<std::string> signal_name(std::string_view text) {
  std::string name;
  name.reserve(text.size());
  for (const char character : text) {
    const bool lower = character >= 'a' && character <= 'z';
    const bool kept = (character >= 'A' && character <= 'Z') ||
                      (character >= '0' && character <= '9') || character == '+' ||
                      character == '-';
    if (!lower && !kept) {
      return std::nullopt;
    }
    name.push_back(lower ? static_cast<char>(character - 'a' + 'A') : character);
  }
  if (name.starts_with("SIG")) {
    name.erase(0, 3U);
  }
  if (name.empty()) {
    return std::nullopt;
  }
  return name;
}

[[nodiscard]] expected<ProgramStatus, CommandFailure>
parsed_status(const Standing& seen) {
  if (seen.dead == "0") {
    return ProgramStatus{};
  }
  if (seen.dead != "1") {
    return unexpected(malformed(seen));
  }
  if (!seen.exit_status.empty()) {
    const auto returned = whole_number(seen.exit_status);
    if (!returned.has_value()) {
      return unexpected(malformed(seen));
    }
    return ProgramStatus{.state = ProgramState::exited, .exit_status = returned};
  }
  if (seen.signal.empty()) {
    return unexpected(malformed(seen));
  }
  ProgramStatus ended{.state = ProgramState::signalled};
  if (const auto number = whole_number(seen.signal); number.has_value()) {
    ended.signal = number;
    const auto known =
        std::ranges::find(kPortableSignals, *number, &NamedSignal::number);
    if (known != kPortableSignals.end()) {
      ended.signal_name = std::string{known->name};
    }
    return ended;
  }
  auto name = signal_name(seen.signal);
  if (!name.has_value()) {
    return unexpected(malformed(seen));
  }
  const auto known =
      std::ranges::find(kPortableSignals, std::string_view{*name}, &NamedSignal::name);
  if (known != kPortableSignals.end()) {
    ended.signal = known->number;
  }
  ended.signal_name = *std::move(name);
  return ended;
}

[[nodiscard]] std::optional<CommandFailure>
invalid_program(const ProgramOptions& options) {
  if (options.argv.empty() || options.argv.front().empty()) {
    return rejected("a program needs an executable to run");
  }
  for (const std::string& argument : options.argv) {
    if (argument.find('\0') != std::string::npos) {
      return rejected("a program argument cannot hold a NUL byte");
    }
  }
  if ((options.width.has_value() && *options.width < 1) ||
      (options.height.has_value() && *options.height < 1)) {
    return rejected("a program's terminal needs at least one column and one row");
  }
  return std::nullopt;
}

// tmux runs two or more words with `execvp` and hands a lone word to the
// user's shell as a command line. `nice` with nothing to add makes it more than
// one: it execs what follows, whatever its name holds, and touches neither the
// environment nor the terminal.
void append_argv(CommandRequest& command, std::vector<std::string> argv) {
  command.emplace_back("--");
  if (argv.size() == 1U) {
    for (const std::string_view word : {"nice", "-n", "0", "--"}) {
      command.emplace_back(word);
    }
  }
  for (std::string& argument : argv) {
    command.push_back(CommandArgument::sensitive(std::move(argument)));
  }
}

// The pane as tmux described it, with the program running in it.
[[nodiscard]] expected<Pane, CommandFailure>
started_pane(const std::shared_ptr<const detail::Backend>& backend,
             const std::string& pane, const detail::Backend::Answer& answer) {
  const auto fields = detail::entity_fields<Pane>();
  const auto record =
      record_in(answer.output, pane + std::string{kFormatSeparator}, fields.size());
  if (!record.has_value()) {
    return unexpected(answer.failure.value_or(cut_short(pane)));
  }
  auto snapshot =
      detail::SnapshotFactory::from_output(backend, fields, std::string{*record});
  if (!snapshot.has_value()) {
    return unexpected(std::move(snapshot.error()));
  }
  if (auto wrong = detail::malformed_number<Pane>(**snapshot); wrong.has_value()) {
    return unexpected(std::move(*wrong));
  }
  Pane started{*std::move(snapshot), 0};
  // A signal to process 0 or 1 is a signal to something else.
  if (started.pid() < 2) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "tmux did not say which process it started in pane " + pane});
  }
  return started;
}

[[nodiscard]] std::string_view kill_name(ProgramSignal signal) noexcept {
  return signal == ProgramSignal::kill ? "KILL" : "TERM";
}

} // namespace

expected<Program, CommandFailure>
Server::run_program(std::vector<std::string> argv) const {
  return run_program(ProgramOptions{.argv = std::move(argv)});
}

expected<Program, CommandFailure> Server::run_program(ProgramOptions options) const {
  if (auto invalid = invalid_program(options); invalid.has_value()) {
    return unexpected(std::move(*invalid));
  }
  if (refuses(ServerFeature::session_creation)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic = "psmux cannot prove ownership of a concurrently created "
                      "session, so it cannot own the pane a program runs in"});
  }
  // Built before anything is created, so a refused name costs no pane.
  CommandRequest where;
  if (options.start_directory.has_value() && !options.start_directory->empty()) {
    where.emplace_back("-c");
    where.push_back(escape_literal(*options.start_directory));
  }
  if (const auto env = detail::append_environment(where, options.environment);
      !env.has_value()) {
    return unexpected(env.error());
  }
  const auto& owned = support::capabilities::capability(
      support::capabilities::CapabilityId::program_owned);
  if (auto early =
          detail::refuse_before(*backend_, owned.since.version,
                                "running an owned program", owned.since.text)) {
    return unexpected(std::move(*early));
  }

  // Only the id: from 3.7 tmux cuts an expansion short after 100 ms, and a pane
  // whose id was lost cannot be removed.
  CommandRequest create{"new-session", "-d", "-P", "-F", "#{pane_id}"};
  if (options.width.has_value()) {
    create.emplace_back("-x");
    create.push_back(std::to_string(*options.width));
  }
  if (options.height.has_value()) {
    create.emplace_back("-y");
    create.push_back(std::to_string(*options.height));
  }
  create.emplace_back("--");
  create.emplace_back(kPlaceholder);
  create.emplace_back(kPlaceholderSeconds);
  // A user's hook can fail a command after tmux did its work, so what tmux
  // printed says whether there is a pane, not how the command ended.
  const auto made = ask(*backend_, create);
  const auto named = first_pane_id(made.output);
  if (!named.has_value()) {
    return unexpected(made.failure.value_or(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "tmux did not name the pane it made for the program: \"" +
                      detail::without_trailing_newline(made.output) + "\""}));
  }
  const std::string& pane = *named;

  // One invocation, so the program cannot end between being started and
  // being read: tmux runs the list through before it looks at its children.
  CommandBatch start;
  start.add({"set-option", "-p", "-t", pane, "remain-on-exit", "on"});
  // tmux otherwise scrolls the program's last screen to write its own line.
  start.add({"set-option", "-p", "-t", pane, "remain-on-exit-format", ""});
  CommandRequest launch{"respawn-pane", "-k", "-t", pane};
  for (const CommandArgument& argument : where.arguments()) {
    launch.push_back(argument);
  }
  append_argv(launch, std::move(options.argv));
  start.add(std::move(launch));
  const CommandRequest describe{"display-message",
                                "-p",
                                "-t",
                                pane,
                                "--",
                                detail::format_request(detail::entity_fields<Pane>())};
  start.add(describe);
  auto started = started_pane(backend_, pane, ask(*backend_, start.request()));
  for (int attempt = 1;
       attempt < kAttempts && !started.has_value() && is_cut_short(started.error());
       ++attempt) {
    started = started_pane(backend_, pane, ask(*backend_, describe));
  }
  if (!started.has_value()) {
    CommandFailure failure = std::move(started.error());
    // Nothing else has seen this pane's id, so it is this call's to remove.
    if (const auto removed = ask(*backend_, {"kill-pane", "-t", pane});
        removed.failure.has_value()) {
      const auto still = standing(*backend_, pane);
      if (still.has_value() || still.error().kind != FailureKind::missing) {
        failure.diagnostic += "; the pane made for it, " + pane +
                              ", could not be removed: " + removed.failure->diagnostic;
      }
    }
    return unexpected(std::move(failure));
  }
  return Program{backend_, *std::move(started)};
}

Program::Program(std::shared_ptr<const detail::Backend> backend, Pane pane) noexcept
    : backend_{std::move(backend)}, pane_{std::move(pane)} {}

Program::Program(Program&& other) noexcept
    : backend_{other.backend_}, pane_{other.pane_},
      open_{std::exchange(other.open_, false)} {}

Program& Program::operator=(Program&& other) noexcept {
  if (this != &other) {
    try {
      const auto closed = close();
      static_cast<void>(closed);
    } catch (...) {
    }
    backend_ = other.backend_;
    pane_ = other.pane_;
    open_ = std::exchange(other.open_, false);
  }
  return *this;
}

Program::~Program() noexcept {
  try {
    const auto closed = close();
    static_cast<void>(closed);
  } catch (...) {
  }
}

expected<ProgramStatus, CommandFailure> Program::status() const {
  const auto seen = standing(*backend_, pane_.id().str());
  if (!seen.has_value()) {
    return unexpected(seen.error());
  }
  if (auto other = replaced(pane_, seen->process); other.has_value()) {
    return unexpected(std::move(*other));
  }
  return parsed_status(*seen);
}

expected<ProgramStatus, CommandFailure>
Program::wait(const ProgramWaitOptions& options) const {
  const auto deadline = detail::Deadline::within(options.timeout);
  const auto pause = std::max(options.poll_interval, std::chrono::milliseconds{1});
  for (;;) {
    if (options.cancel.stop_requested()) {
      return unexpected(CommandFailure{.kind = FailureKind::cancelled,
                                       .delivery = DeliveryStatus::not_started,
                                       .exit_code = 0,
                                       .diagnostic = "the wait was cancelled"});
    }
    auto current = status();
    if (current.has_value() ? current->ended() : !is_cut_short(current.error())) {
      return current;
    }
    const auto left = deadline.remaining();
    if (left.has_value() && *left <= std::chrono::milliseconds::zero()) {
      return current;
    }
    std::this_thread::sleep_for(left.has_value() ? std::min(*left, pause) : pause);
  }
}

expected<std::string, CommandFailure> Program::capture(CaptureOptions options) const {
  auto screen = pane_.capture(std::move(options));
  if (!screen.has_value()) {
    return screen;
  }
  // Asked after the screen was read: a respawn changes the process id for
  // good, so one that still matches was in the pane when the screen was read.
  const auto seen = standing(*backend_, pane_.id().str());
  if (!seen.has_value()) {
    return unexpected(seen.error());
  }
  if (auto other = replaced(pane_, seen->process); other.has_value()) {
    return unexpected(std::move(*other));
  }
  return screen;
}

expected<void, CommandFailure> Program::terminate(ProgramSignal signal) const {
  // A closed or moved-from owner still names the pane: the program there may
  // be another owner's by now.
  if (!open_) {
    return {};
  }
  const auto server = pane_.server();
  if (!server.has_value()) {
    return unexpected(server.error());
  }
  // tmux expands a target it cannot find against an attached client's pane,
  // so the command names this pane and this process and signals nothing else.
  const std::string pane = pane_.id().str();
  const std::string process = std::to_string(pane_.pid());
  std::string command{"#{?#{&&:#{==:#{pane_id},"};
  command += pane;
  command += "},#{&&:#{==:#{pane_pid},";
  command += process;
  command += "},#{?pane_dead,0,1}}},kill -s ";
  command += kill_name(signal);
  command += " ";
  command += process;
  // Silent and successful: tmux shows a job's output, or its failed status, in
  // a pane.
  command += " 2>/dev/null,true}; true";
  const auto asked = server->run({"run-shell", "-t", pane, "--", std::move(command)});
  if (!asked.has_value()) {
    return unexpected(asked.error());
  }
  return {};
}

expected<void, CommandFailure> Program::close() {
  if (!open_) {
    return {};
  }
  auto killed = pane_.kill();
  if (!killed.has_value()) {
    // Somebody else removing the pane, or the server ending, leaves nothing
    // to close. Anything else leaves the pane owned, so a caller can retry.
    const auto still = standing(*backend_, pane_.id().str());
    if (still.has_value() || still.error().kind != FailureKind::missing) {
      return killed;
    }
  }
  open_ = false;
  return {};
}

LIBTMUX_NAMESPACE_END
