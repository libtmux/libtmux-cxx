#include "libtmux/program.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/format.hpp"
#include "libtmux/server.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "acquire.hpp"
#include "deadline.hpp"
#include "server_internal.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace {

using detail::server_internal::run_with_policy;

// Holds the pane open until `remain-on-exit` is set on it: a program started
// first could end before the option exists, and its status would go with it.
constexpr std::string_view kPlaceholder{"sleep"};
constexpr std::string_view kPlaceholderSeconds{"2147483647"};

// The process in the pane, then how it ended. None of them can hold the bar.
constexpr std::string_view kProcessFormat{"#{pane_pid}"};
constexpr std::string_view kStatusFormat{
    "#{pane_pid}|#{pane_dead}|#{pane_dead_status}|#{pane_dead_signal}"};

// tmux-uncollected-exit-status: a pane that closed, a child not collected.
// Before 3.6 a tmux built with libutempter stays so until another child ends.
constexpr std::string_view kUncollected{"1||"};
constexpr Version kCollectsEveryChild{.major = 3, .minor = 6};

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

[[nodiscard]] CommandFailure malformed(std::string_view answer) {
  return CommandFailure{.kind = FailureKind::refused,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "tmux answered a program's status as \"" +
                                      std::string{answer} + "\""};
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
parsed_status(std::string_view answer) {
  const std::size_t first = answer.find('|');
  const std::size_t second =
      first == std::string_view::npos ? first : answer.find('|', first + 1U);
  if (second == std::string_view::npos) {
    return unexpected(malformed(answer));
  }
  const std::string_view dead = answer.substr(0, first);
  const std::string_view status = answer.substr(first + 1U, second - first - 1U);
  const std::string_view signal = answer.substr(second + 1U);
  if (dead == "0") {
    return ProgramStatus{};
  }
  if (dead != "1") {
    return unexpected(malformed(answer));
  }
  if (!status.empty()) {
    const auto returned = whole_number(status);
    if (!returned.has_value()) {
      return unexpected(malformed(answer));
    }
    return ProgramStatus{.state = ProgramState::exited, .exit_status = returned};
  }
  if (signal.empty()) {
    // The terminal closed and the process is not collected yet. A program
    // that closes its terminal and carries on stays like this while it runs.
    return ProgramStatus{};
  }
  ProgramStatus ended{.state = ProgramState::signalled};
  if (const auto number = whole_number(signal); number.has_value()) {
    ended.signal = number;
    const auto known =
        std::ranges::find(kPortableSignals, *number, &NamedSignal::number);
    if (known != kPortableSignals.end()) {
      ended.signal_name = std::string{known->name};
    }
    return ended;
  }
  auto name = signal_name(signal);
  if (!name.has_value()) {
    return unexpected(malformed(answer));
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
  if (options.argv.size() == 1U && options.argv.front().front() == '-') {
    return rejected("a program run with no arguments cannot have a name starting "
                    "with '-'; name it by path, such as ./" +
                    options.argv.front());
  }
  if ((options.width.has_value() && *options.width < 1) ||
      (options.height.has_value() && *options.height < 1)) {
    return rejected("a program's terminal needs at least one column and one row");
  }
  return std::nullopt;
}

// tmux runs two or more words with `execvp` and hands a lone word to the
// user's shell as a command line, so `sh` execs the lone word from its argv.
void append_argv(CommandRequest& command, std::vector<std::string> argv) {
  command.emplace_back("--");
  if (argv.size() == 1U) {
    command.emplace_back("sh");
    command.emplace_back("-c");
    command.emplace_back("exec \"$@\"");
    command.emplace_back("sh");
  }
  for (std::string& argument : argv) {
    command.push_back(CommandArgument::sensitive(std::move(argument)));
  }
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

  CommandRequest create{"new-session", "-d", "-P"};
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
  const auto held = detail::one_entity<Pane>(
      backend_, std::move(create), detail::FormatArgument::flag, "for the program");
  if (!held.has_value()) {
    return unexpected(held.error());
  }
  const std::string pane = held->id().str();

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
  start.add({"display-message", "-p", "-t", pane});
  auto started = detail::one_entity<Pane>(backend_, start.request(),
                                          detail::FormatArgument::message, pane, pane);
  if (!started.has_value()) {
    CommandFailure failure = std::move(started.error());
    // Nothing else has seen this pane's id, so it is this call's to remove.
    if (const auto removed = run_with_policy(backend_, {"kill-pane", "-t", pane});
        !removed.has_value()) {
      failure.diagnostic += "; the pane made for it, " + pane +
                            ", could not be removed: " + removed.error().diagnostic;
    }
    return unexpected(std::move(failure));
  }
  const auto running = backend_->version();
  return Program{*std::move(started),
                 !running.has_value() || *running < kCollectsEveryChild};
}

Program::Program(Program&& other) noexcept
    : pane_{other.pane_}, open_{std::exchange(other.open_, false)},
      prompts_{other.prompts_} {}

Program& Program::operator=(Program&& other) noexcept {
  if (this != &other) {
    try {
      const auto closed = close();
      static_cast<void>(closed);
    } catch (...) {
    }
    pane_ = other.pane_;
    open_ = std::exchange(other.open_, false);
    prompts_ = other.prompts_;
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
  const auto answer = pane_.expand(kStatusFormat);
  if (!answer.has_value()) {
    return unexpected(answer.error());
  }
  const std::size_t bar = answer->find('|');
  if (bar == std::string::npos) {
    return unexpected(malformed(*answer));
  }
  if (auto other = replaced(pane_, std::string_view{*answer}.substr(0, bar));
      other.has_value()) {
    return unexpected(std::move(*other));
  }
  const std::string_view ending = std::string_view{*answer}.substr(bar + 1U);
  if (prompts_ && ending == kUncollected) {
    // tmux collects every child when one ends, so one is started and not
    // waited for. A later read has what this one could not.
    const auto server = pane_.server();
    if (!server.has_value()) {
      return unexpected(server.error());
    }
    if (const auto prompted = server->run({"run-shell", "-b", "true"});
        !prompted.has_value()) {
      return unexpected(prompted.error());
    }
  }
  return parsed_status(ending);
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
    if (!current.has_value() || current->ended()) {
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
  const auto process = pane_.expand(kProcessFormat);
  if (!process.has_value()) {
    return unexpected(process.error());
  }
  if (auto other = replaced(pane_, *process); other.has_value()) {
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
  std::string command{"sh -c '#{?#{&&:#{==:#{pane_id},"};
  command += pane;
  command += "},#{&&:#{==:#{pane_pid},";
  command += process;
  command += "},#{?pane_dead,0,1}}},kill -s ";
  command += kill_name(signal);
  command += " ";
  command += process;
  // Silent and successful: tmux shows a job's output, or its failed status, in
  // a pane. `sh -c` keeps `2>` from a default shell that spells it otherwise.
  command += " 2>/dev/null,true}; true'";
  // Not waited for: tmux before 3.6 can miss the job's own exit while it
  // closes the pane of the program the job just ended.
  const auto asked =
      server->run({"run-shell", "-b", "-t", pane, "--", std::move(command)});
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
    const auto still = pane_.expand("");
    if (still.has_value() || still.error().kind != FailureKind::missing) {
      return killed;
    }
  }
  open_ = false;
  return {};
}

LIBTMUX_NAMESPACE_END
