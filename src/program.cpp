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

// What tmux gets to read the last of a program's output when something else
// holds the terminal open, which can be for good.
constexpr std::chrono::milliseconds kDrain{500};

// The option that keeps the command line tmux started the program from, to
// compare the pane's own with: a respawn with another command changes that one.
constexpr std::string_view kStartCommand{"@libtmux-program"};

// How a pane stands. The comparison comes before a field that is plain, so an
// answer that holds that field holds a comparison tmux had the time for.
struct Standing {
  std::string server;
  std::string started;
  std::string terminal;
  std::string process;
  std::string dead;
  std::string exit_status;
  std::string signal;
};
constexpr std::string_view kStandingOpening{"libtmux-program␞"};
constexpr std::array<std::string_view, 9> kStandingFields{
    "libtmux-program",
    "#{pane_id}",
    "#{pid}",
    "#{==:#{@libtmux-program},#{pane_start_command}}",
    "#{pane_tty}",
    "#{pane_pid}",
    "#{pane_dead}",
    "#{pane_dead_status}",
    "#{pane_dead_signal}"};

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

// Nothing listens on the socket. One that is not there says less: a server
// whose socket somebody removed runs on.
[[nodiscard]] bool server_ended(const CommandFailure& failure) {
  return failure.kind == FailureKind::refused &&
         failure.diagnostic.find("no server running on ") != std::string::npos;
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
  return Standing{.server = std::string{values[2]},
                  .started = std::string{values[3]},
                  .terminal = std::string{values[4]},
                  .process = std::string{values[5]},
                  .dead = std::string{values[6]},
                  .exit_status = std::string{values[7]},
                  .signal = std::string{values[8]}};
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

} // namespace

// What the pane held when the program started, to tell it from what somebody
// puts there later.
struct Program::Origin {
  std::shared_ptr<const detail::Backend> backend;
  std::string pane;
  std::string server;
  std::string process;

  // The failure for a pane that holds something else. tmux 3.8 prints no
  // process id once a pane's terminal is closed, and the command line is then
  // all there is to compare. From 3.8a a pane somebody emptied has no terminal
  // name, and how its program ended is lost.
  [[nodiscard]] std::optional<CommandFailure> replaced(const Standing& seen) const {
    const bool same_process = seen.process.empty() || seen.process == process;
    const bool emptied = seen.terminal.empty();
    if (seen.server == server && seen.started == "1" && !emptied && same_process) {
      return std::nullopt;
    }
    std::string now{"something else was started in it"};
    if (seen.server != server) {
      now = "another tmux server answers, process " + seen.server;
    } else if (emptied) {
      now = "it was emptied";
    } else if (!same_process) {
      now = "tmux reports process " + seen.process;
    }
    return CommandFailure{.kind = FailureKind::missing,
                          .delivery = DeliveryStatus::replied,
                          .exit_code = 0,
                          .diagnostic = "pane " + pane +
                                        " no longer runs the program started in it "
                                        "as process " +
                                        process + ": " + now};
  }

  // How the pane stands, while the program is what it holds.
  [[nodiscard]] expected<Standing, CommandFailure> seen() const {
    auto now = standing(*backend, pane);
    if (now.has_value()) {
      if (auto other = replaced(*now); other.has_value()) {
        return unexpected(std::move(*other));
      }
    }
    return now;
  }

  // True while the pane holds the program, on the terms of `replaced()`, for a
  // command that tmux judges and acts on in one step. One comparison with the
  // process last: tmux out of time cuts it short, and then it does not hold.
  [[nodiscard]] std::string holds() const {
    std::string format{"#{?#{==:#{pane_id} #{pid} "
                       "#{==:#{@libtmux-program},#{pane_start_command}} "
                       "#{?#{pane_tty},1,0} "};
    format += "#{?#{pane_pid},#{pane_pid}," + process + "},";
    format += pane + " " + server + " 1 1 " + process + "},1,}";
    return format;
  }

  // The program's process id where tmux still shows this pane, on this server,
  // with `shown` for its process and that process not collected. Nothing
  // otherwise: whatever runs out of time expands to nothing as well.
  [[nodiscard]] std::string signalled(std::string_view shown) const {
    std::string format{
        "#{?#{&&:#{==:#{pane_id} #{pid} #{pane_dead_status}#{pane_dead_signal},"};
    format += pane + " " + server + " },#{==:#{pane_pid},";
    format += shown;
    format += "}}," + process + ",}";
    return format;
  }
};

namespace {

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
  // tmux says how a program ended before it calls the pane dead, and never calls
  // it that while a process the program left there holds the terminal.
  const bool over = !seen.exit_status.empty() || !seen.signal.empty();
  if (seen.dead == "0" && !over) {
    return ProgramStatus{};
  }
  if (!over || (seen.dead != "0" && seen.dead != "1")) {
    return unexpected(malformed(seen));
  }
  if (!seen.exit_status.empty()) {
    const auto returned = whole_number(seen.exit_status);
    if (!returned.has_value()) {
      return unexpected(malformed(seen));
    }
    return ProgramStatus{.state = ProgramState::exited, .exit_status = returned};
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

[[nodiscard]] expected<ProgramStatus, CommandFailure>
status_of(const expected<Standing, CommandFailure>& seen) {
  if (!seen.has_value()) {
    return unexpected(seen.error());
  }
  return parsed_status(*seen);
}

[[nodiscard]] std::optional<CommandFailure>
invalid_program(const ProgramOptions& options) {
  if (options.argv.empty() || options.argv.front().empty()) {
    return rejected("a program needs an executable to run");
  }
  const auto holds_nul = [](const std::string& text) {
    return text.find('\0') != std::string::npos;
  };
  if (std::ranges::any_of(options.argv, holds_nul)) {
    return rejected("a program argument cannot hold a NUL byte");
  }
  if (std::ranges::any_of(options.environment, [&holds_nul](const auto& variable) {
        return holds_nul(variable.first) || holds_nul(variable.second);
      })) {
    return rejected("a program's environment cannot hold a NUL byte");
  }
  if (options.start_directory.has_value() && holds_nul(*options.start_directory)) {
    return rejected("a program's start directory cannot hold a NUL byte");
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
  CommandBatch description;
  description.add({"display-message", "-p", "-t", pane, "--",
                   detail::format_request(detail::entity_fields<Pane>())});
  description.add({"set-option", "-p", "-F", "-t", pane, std::string{kStartCommand},
                   "#{pane_start_command}"});
  description.add(standing_request(pane));
  for (const CommandRequest& command : description.commands()) {
    start.add(command);
  }
  auto answer = ask(*backend_, start.request());
  auto started = started_pane(backend_, pane, answer);
  auto seen = standing_in(answer, pane);
  // An option set from a format tmux gave up on holds nothing, so both are
  // asked for again.
  for (int attempt = 1; attempt < kAttempts; ++attempt) {
    const bool cut =
        (!started.has_value() && is_cut_short(started.error())) ||
        (seen.has_value() ? seen->started != "1" : is_cut_short(seen.error()));
    if (!cut) {
      break;
    }
    answer = ask(*backend_, description.request());
    if (!started.has_value()) {
      started = started_pane(backend_, pane, answer);
    }
    seen = standing_in(answer, pane);
  }
  if (started.has_value() && (!seen.has_value() || seen->started != "1")) {
    started = unexpected(seen.has_value() ? cut_short(pane) : seen.error());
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
  const long long process = started->pid();
  return Program{*std::move(started),
                 std::make_shared<const Program::Origin>(
                     Program::Origin{.backend = backend_,
                                     .pane = pane,
                                     .server = std::move(seen->server),
                                     .process = std::to_string(process)})};
}

Program::Program(Pane pane, std::shared_ptr<const Origin> origin) noexcept
    : pane_{std::move(pane)}, origin_{std::move(origin)} {}

Program::Program(Program&& other) noexcept
    : pane_{other.pane_}, origin_{other.origin_},
      open_{std::exchange(other.open_, false)} {}

Program& Program::operator=(Program&& other) noexcept {
  if (this != &other) {
    try {
      const auto closed = close();
      static_cast<void>(closed);
    } catch (...) {
    }
    pane_ = other.pane_;
    origin_ = other.origin_;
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
  return status_of(origin_->seen());
}

expected<ProgramStatus, CommandFailure>
Program::wait(const ProgramWaitOptions& options) const {
  const auto deadline = detail::Deadline::within(options.timeout);
  const auto pause = std::max(options.poll_interval, std::chrono::milliseconds{1});
  std::optional<detail::Deadline> drained;
  for (;;) {
    if (options.cancel.stop_requested()) {
      return unexpected(CommandFailure{.kind = FailureKind::cancelled,
                                       .delivery = DeliveryStatus::not_started,
                                       .exit_code = 0,
                                       .diagnostic = "the wait was cancelled"});
    }
    const auto seen = origin_->seen();
    auto current = status_of(seen);
    if (!current.has_value() && !is_cut_short(current.error())) {
      return current;
    }
    if (current.has_value() && current->ended()) {
      if (!drained.has_value()) {
        drained = detail::Deadline::within(kDrain);
      }
      if (seen->dead == "1" || drained->expired()) {
        return current;
      }
    }
    if (deadline.expired()) {
      return current;
    }
    auto nap = std::min(pause, deadline.remaining().value_or(pause));
    if (drained.has_value()) {
      nap = std::min(nap, drained->remaining().value_or(nap));
    }
    std::this_thread::sleep_for(nap);
  }
}

expected<std::string, CommandFailure> Program::capture(CaptureOptions options) const {
  auto screen = pane_.capture(std::move(options));
  if (!screen.has_value()) {
    return screen;
  }
  // Asked after the screen was read: a program that is still there was there
  // when the screen was read.
  if (const auto seen = origin_->seen(); !seen.has_value()) {
    return unexpected(seen.error());
  }
  return screen;
}

expected<void, CommandFailure> Program::terminate(ProgramSignal signal) const {
  const std::string& pane = origin_->pane;
  const std::string& process = origin_->process;
  // A closed or moved-from owner still names the pane: the program there may
  // be another owner's by now.
  if (!open_) {
    return unexpected(CommandFailure{
        .kind = FailureKind::missing,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic = "the program in pane " + pane +
                      " is not signalled for an owner that was closed or moved from"});
  }
  const std::string kill = "kill -s " + std::string{kill_name(signal)} + " ";
  // tmux expands a target it cannot find against an attached client's pane, so
  // the format names the pane. Given no process, `kill` fails.
  std::string command = kill + origin_->signalled(process);
  for (int attempt = 1;; ++attempt) {
    // A job tmux waits for and runs in `/bin/sh`. The last word is no command, so
    // the call fails when the job does.
    const auto asked = ask(*origin_->backend, {"if-shell", "-t", pane, "--", command,
                                               "", "libtmux-program-not-signalled"});
    if (!asked.failure.has_value()) {
      return {};
    }
    if (asked.failure->kind != FailureKind::refused) {
      return unexpected(*asked.failure);
    }
    const auto seen = origin_->seen();
    if (!seen.has_value()) {
      return unexpected(seen.error());
    }
    if (!seen->exit_status.empty() || !seen->signal.empty()) {
      return {};
    }
    if (attempt == kAttempts) {
      return unexpected(CommandFailure{
          .kind = FailureKind::refused,
          .delivery = DeliveryStatus::replied,
          .exit_code = asked.failure->exit_code,
          .diagnostic = "process " + process + " of the program in pane " + pane +
                        " was not signalled: " +
                        (seen->process.empty()
                             ? "`ps` does not show it as the tmux server's, or `kill` "
                               "failed"
                             : "`kill` failed")});
    }
    if (seen->process.empty()) {
      // tmux prints no process id here, and a respawn it does not show may have
      // ended the program and freed the number. The server's own child has it
      // for as long as the server has not collected it.
      command = "test \"$(ps -o ppid= -p " + process + ")\" -eq " + origin_->server +
                " && " + kill + origin_->signalled("");
    }
  }
}

expected<void, CommandFailure> Program::close() {
  if (!open_) {
    return {};
  }
  // What somebody else put in the pane is not this owner's to remove, nor is a
  // pane with the same id on a server that took this one's place.
  const std::string& pane = origin_->pane;
  const CommandRequest remove{"if-shell",
                              "-F",
                              "-t",
                              pane,
                              "--",
                              origin_->holds(),
                              "kill-pane -t " + pane,
                              "libtmux-program-not-removed"};
  for (int attempt = 1;; ++attempt) {
    const auto removed = ask(*origin_->backend, remove);
    bool gone = !removed.failure.has_value() || server_ended(*removed.failure);
    if (!gone) {
      // Somebody else may have removed the pane or taken it over, or a hook failed
      // the call once it was gone.
      const auto still = standing(*origin_->backend, pane);
      gone = still.has_value() ? origin_->replaced(*still).has_value()
                               : still.error().kind == FailureKind::missing ||
                                     server_ended(still.error());
    }
    if (gone) {
      open_ = false;
      return {};
    }
    // tmux answered, and may have run out of time for the comparison.
    const bool answered = removed.failure->kind == FailureKind::refused ||
                          removed.failure->kind == FailureKind::unsupported;
    if (!answered || attempt == kAttempts) {
      return unexpected(*removed.failure);
    }
  }
}

LIBTMUX_NAMESPACE_END
