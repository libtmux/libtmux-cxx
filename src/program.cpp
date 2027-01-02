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
#include <mutex>
#include <optional>
#include <span>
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
#include "support_versions.hpp"

LIBTMUX_NAMESPACE_BEGIN

namespace {

// tmux gives up on a format after 100 ms, and a busy machine can use that up.
constexpr int kAttempts{3};

// What tmux gets to read the last of a program's output when something else
// holds the terminal open, which can be for good.
constexpr std::chrono::milliseconds kDrain{500};

// What the command of a user's `pipe-pane` gets to take the rest of the output in
// a wait without a deadline. tmux calls the pane dead only once it has.
constexpr std::chrono::seconds kPiped{30};

// The option that keeps what tmux started: the start's mark, the process id in a
// fixed width, and the command line behind it. A respawn with another command
// changes the pane's own command line, and one while the program runs the
// process id.
constexpr std::string_view kOption{"@libtmux-program"};
constexpr std::size_t kProcessWidth{10};
constexpr std::string_view kStarted{"#{p10:pane_pid}#{pane_start_command}"};

// The first `width` characters of that option.
[[nodiscard]] std::string kept(std::size_t width) {
  return "#{=" + std::to_string(width) + ":" + std::string{kOption} + "}";
}

// 1 while the pane holds what the start with `mark` put in it. Every program's
// pane holds what its own option keeps, so the mark says whose it is. tmux 3.8
// prints no process id once the pane's terminal is closed, and the option's own
// stands in for it. From 3.8a a pane somebody emptied has no terminal name.
[[nodiscard]] std::string held_by(const std::string& mark) {
  return "#{&&:#{?#{pane_tty},1,0},#{==:" + kept(mark.size()) + "," + mark +
         "},#{==:#{" + std::string{kOption} + "},#{?#{pane_pid}," + kept(mark.size()) +
         "#{p10:pane_pid}," + kept(mark.size() + kProcessWidth) +
         "}#{pane_start_command}}}";
}

// What a failed `respawn-pane` leaves, which is no process: 0, or 0-1 on 3.7.
constexpr std::string_view kUnforked{"#{pane_dead}#{pane_pid}#{@libtmux-program}"
                                     "#{pane_dead_status}#{pane_dead_signal}"};

// Commands no tmux has. tmux gets to one only when the check before it did not
// hold, and drops the commands that follow. The last one is printed instead.
constexpr std::string_view kNotStarted{"libtmux-program-not-started"};
constexpr std::string_view kNotRemoved{"libtmux-program-not-removed"};
constexpr std::string_view kNotSignalled{"libtmux-program-not-signalled"};

// The pane a start made, and the random mark of that start. The mark is in the
// command line of the placeholder the pane is made with, around each record tmux
// prints and in the pane's option, so that nothing of a user's or of another
// start's is taken for any of them.
struct Place {
  std::shared_ptr<const detail::Backend> backend;
  std::string pane;
  std::string server;
  std::string mark;
};

// How a pane stands.
struct Standing {
  std::string server;
  std::string recorded;
  // What the option keeps has no command line: tmux ran out of time for it.
  bool partial{};
  std::string holds;
  std::string placeholder;
  std::string terminal;
  std::string process;
  std::string dead;
  std::string pipe;
  std::string exit_status;
  std::string signal;
};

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

// A record tmux prints on a line of its own. It opens and closes with the
// start's mark: from 3.7 tmux gives up on a format after 100 ms, prints what it
// has and exits 0, and such a record has no end. A user's hook can print the
// format itself, whose opening reads differently before tmux expands it.
[[nodiscard]] std::string record_request(const std::string& mark, std::string_view kind,
                                         std::string_view fields) {
  std::string format{"#{l:" + mark + "}-"};
  format += kind;
  format += kFormatSeparator;
  format += fields;
  format += mark + "-";
  format += kind;
  format += "-end";
  return format;
}

[[nodiscard]] std::string fields_of(std::span<const std::string_view> fields) {
  std::string format;
  for (const std::string_view field : fields) {
    format += field;
    format += kFormatSeparator;
  }
  return format;
}

// The values of the record in `output`, or nothing when it is not whole.
[[nodiscard]] std::optional<std::vector<std::string_view>>
record_in(std::string_view output, const std::string& mark, std::string_view kind,
          std::size_t fields) {
  std::string opening{mark + "-"};
  opening += kind;
  const std::string closing{opening + "-end"};
  opening += kFormatSeparator;
  while (!output.starts_with(opening)) {
    const std::size_t line = output.find('\n');
    if (line == std::string_view::npos) {
      return std::nullopt;
    }
    output.remove_prefix(line + 1U);
  }
  output.remove_prefix(opening.size());
  const std::size_t end = output.find(closing);
  std::vector<std::string_view> values;
  if (end == std::string_view::npos ||
      !detail::split_row(output.substr(0, end), fields, values)) {
    return std::nullopt;
  }
  return values;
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

// The same once the program may have been started, so that nobody starts it a
// second time without knowing.
[[nodiscard]] CommandFailure cut_short_after_start(std::string_view pane) {
  CommandFailure failure = cut_short(pane);
  failure.diagnostic += "; the program may have run in it";
  return failure;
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

[[nodiscard]] std::optional<int> whole_number(std::string_view text) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped, code] = std::from_chars(text.data(), end, value);
  if (text.empty() || code != std::errc{} || stopped != end || value < 0) {
    return std::nullopt;
  }
  return value;
}

// 1 while the pane still holds the placeholder it was made with.
[[nodiscard]] std::string placeholder(const std::string& mark) {
  return "#{m:*" + mark + ",#{pane_start_command}}";
}

// True while `condition` expands to `wanted` in the pane that was made, on the
// server it was made on. For a command that tmux judges and acts on in one
// step. tmux out of time cuts it short, and then it does not hold.
[[nodiscard]] std::string only_if(const Place& place, std::string_view condition,
                                  std::string_view wanted) {
  std::string format{"#{?#{==:#{pane_id} #{pid} "};
  format += condition;
  format += "," + place.pane + " " + place.server + " ";
  format += wanted;
  format += "},1,}";
  return format;
}

[[nodiscard]] CommandRequest standing_request(const Place& place) {
  const std::string recorded = kept(place.mark.size() + kProcessWidth);
  const std::string holds_ours = held_by(place.mark);
  const std::string made_with = placeholder(place.mark);
  const std::array<std::string_view, 12> fields{"#{pane_id}",
                                                "#{pid}",
                                                recorded,
                                                "#{n:@libtmux-program}",
                                                holds_ours,
                                                made_with,
                                                "#{pane_tty}",
                                                "#{pane_pid}",
                                                "#{pane_dead}",
                                                "#{pane_pipe}",
                                                "#{pane_dead_status}",
                                                "#{pane_dead_signal}"};
  return {
      "display-message", "-p", "-t",
      place.pane,        "--", record_request(place.mark, "state", fields_of(fields))};
}

// tmux answers for some other pane, or with nothing, when `pane` has gone. A
// user's hook can fail a command whose answer is there, and also cut short.
[[nodiscard]] expected<Standing, CommandFailure>
standing_in(const detail::Backend::Answer& answer, const Place& place) {
  const auto values = record_in(answer.output, place.mark, "state", 12U);
  if (!values.has_value()) {
    const bool begun = answer.output.starts_with(place.mark) ||
                       answer.output.find("\n" + place.mark) != std::string::npos;
    return unexpected(answer.failure.has_value() && !begun ? *answer.failure
                                                           : cut_short(place.pane));
  }
  if (values->front() != place.pane) {
    return unexpected(missing_pane(place.pane));
  }
  // Behind the mark, which `holds` compares.
  std::string_view recorded = (*values)[2];
  recorded.remove_prefix(std::min(recorded.size(), place.mark.size()));
  recorded = recorded.substr(0, recorded.find(' '));
  // tmux out of time for the command line leaves the process id alone, and out
  // of time for the id's width as well, without the blanks behind it.
  const auto length = whole_number((*values)[3]);
  const bool alone = length.has_value() && static_cast<std::size_t>(*length) <=
                                               place.mark.size() + kProcessWidth;
  return Standing{.server = std::string{(*values)[1]},
                  .recorded = std::string{recorded},
                  .partial = alone && !recorded.empty(),
                  .holds = std::string{(*values)[4]},
                  .placeholder = std::string{(*values)[5]},
                  .terminal = std::string{(*values)[6]},
                  .process = std::string{(*values)[7]},
                  .dead = std::string{(*values)[8]},
                  .pipe = std::string{(*values)[9]},
                  .exit_status = std::string{(*values)[10]},
                  .signal = std::string{(*values)[11]}};
}

[[nodiscard]] expected<Standing, CommandFailure> standing(const Place& place) {
  for (int attempt = 1;; ++attempt) {
    auto seen = standing_in(ask(*place.backend, standing_request(place)), place);
    if (seen.has_value() || attempt == kAttempts) {
      return seen;
    }
    // A failed hook hides that tmux had no time for a single value.
    const bool again =
        is_cut_short(seen.error()) ||
        (seen.error().kind == FailureKind::refused && !server_ended(seen.error()));
    if (!again) {
      return seen;
    }
  }
}

// The failure for a pane that holds something else than the program that started
// in it as `process`. tmux 3.8 prints no process id once a pane's terminal is
// closed, and the command line is then all there is to compare. From 3.8a a
// pane somebody emptied has no terminal name, and how its program ended is lost.
[[nodiscard]] std::optional<CommandFailure>
replaced(const Place& place, const std::string& process, const Standing& seen) {
  if (seen.server == place.server && seen.holds == "1" && seen.recorded == process) {
    return std::nullopt;
  }
  std::string now{"something else was started in it"};
  if (seen.server != place.server) {
    now = "another tmux server answers, process " + seen.server;
  } else if (seen.terminal.empty()) {
    now = "it was emptied";
  } else if (!seen.process.empty() && seen.process != process) {
    now = "tmux reports process " + seen.process;
  }
  return CommandFailure{.kind = FailureKind::missing,
                        .delivery = DeliveryStatus::replied,
                        .exit_code = 0,
                        .diagnostic = "pane " + place.pane +
                                      " no longer runs the program started in it "
                                      "as process " +
                                      process + ": " + now};
}

// Removes the pane while `condition` holds, in the step that tests it. True when
// the pane has gone, and false when it holds something that `ours` disowns.
//
// A window with one pane goes as a window, which is all `kill-pane` does with it.
// A user's `after-kill-pane` hook runs for that command alone, and the client
// waits for it. tmux 3.5 to 3.7c end with every session when such a hook prints
// after its client was ended for taking too long.
template <typename Ours>
[[nodiscard]] expected<bool, CommandFailure>
remove_pane(const Place& place, const std::string& condition, const Ours& ours) {
  const CommandRequest remove{"if-shell",
                              "-F",
                              "-t",
                              place.pane,
                              "--",
                              condition,
                              "if-shell -F -t " + place.pane +
                                  " '#{==:#{window_panes},1}' 'kill-window -t " +
                                  place.pane + "' 'kill-pane -t " + place.pane + "'",
                              std::string{kNotRemoved}};
  for (int attempt = 1;; ++attempt) {
    const auto removed = ask(*place.backend, remove);
    if (!removed.failure.has_value() || server_ended(*removed.failure)) {
      return true;
    }
    // Somebody else may have removed the pane or taken it over, or a hook failed
    // the call once it was gone.
    const auto still = standing(place);
    if (still.has_value()) {
      if (still->server != place.server) {
        return true;
      }
      if (!ours(*still)) {
        return false;
      }
    } else if (still.error().kind == FailureKind::missing ||
               server_ended(still.error())) {
      return true;
    }
    // tmux answered, and may have run out of time for the comparison.
    const bool answered = removed.failure->kind == FailureKind::refused ||
                          removed.failure->kind == FailureKind::unsupported;
    if (!answered || attempt == kAttempts) {
      return unexpected(*removed.failure);
    }
  }
}

} // namespace

// The pane, and the process the program started as, to tell it from what
// somebody puts there later.
struct Program::Origin {
  Place place;
  std::string process;

  Origin(Place where, std::string started)
      : place{std::move(where)}, process{std::move(started)} {}

  // Why the pane is no longer the program's. That is for good: on tmux 3.8 what
  // replaced the program can look like it again once it has ended as well.
  [[nodiscard]] std::optional<CommandFailure> lost() const {
    const std::scoped_lock lock{mutex_};
    return lost_;
  }

  // Whether `now` shows something else than the program in the pane.
  [[nodiscard]] std::optional<CommandFailure> lost(const Standing& now) const {
    const std::scoped_lock lock{mutex_};
    if (!lost_.has_value()) {
      lost_ = replaced(place, process, now);
    }
    return lost_;
  }

  // How the pane stands, while the program is what it holds.
  [[nodiscard]] expected<Standing, CommandFailure> seen() const {
    if (auto before = lost(); before.has_value()) {
      return unexpected(std::move(*before));
    }
    auto now = standing(place);
    if (now.has_value()) {
      if (auto other = lost(*now); other.has_value()) {
        return unexpected(std::move(*other));
      }
    }
    return now;
  }

  // True while the pane holds the program, on the terms of `replaced()`.
  [[nodiscard]] std::string holds() const {
    std::string recorded{process};
    recorded.resize(kProcessWidth, ' ');
    return only_if(place, kept(place.mark.size() + kProcessWidth) + held_by(place.mark),
                   place.mark + recorded + "1");
  }

  // The program's process id where tmux still shows this pane, on this server,
  // with this start's mark, `shown` for its process and that process not
  // collected. Nothing otherwise: whatever runs out of time expands to nothing
  // as well.
  [[nodiscard]] std::string signalled(std::string_view shown) const {
    std::string format{"#{?#{&&:#{==:#{pane_id} #{pid} " + kept(place.mark.size()) +
                       " #{pane_dead_status}#{pane_dead_signal},"};
    format += place.pane + " " + place.server + " " + place.mark;
    format += " },#{==:#{pane_pid},";
    format += shown;
    format += "}}," + process + ",}";
    return format;
  }

private:
  mutable std::mutex mutex_{};
  mutable std::optional<CommandFailure> lost_{};
};

namespace {

// `TERM`, `term` and `SIGTERM` are one name: tmux prints `sys_signame[signo]`
// where `HAVE_SYS_SIGNAME` is defined
// (https://github.com/tmux/tmux/blob/3.7/tmux.c#L320-L331), which is lower case
// on macOS and upper case on OpenBSD. Read as ASCII, whatever the locale.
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

// Holds the pane open until `remain-on-exit` is set on it: a program started
// first could end before the option exists, and its status would go with it. It
// outlasts the commands before the program's own, each of which has the
// command timeout, and ends by itself should this call lose its pane.
[[nodiscard]] std::string
placeholder_command(std::optional<std::chrono::milliseconds> timeout) {
  constexpr std::chrono::hours day{24};
  const auto one = std::min<std::chrono::milliseconds>(timeout.value_or(day), day);
  const auto held = std::chrono::minutes{1} + 4 * one;
  return "exec sleep " +
         std::to_string(std::chrono::ceil<std::chrono::seconds>(held).count());
}

// The pane in the record, which also says whether that pane holds the
// placeholder. A user's hook can print the record for a pane of its choice, when
// tmux refused to make one or had no time for the record of the one it made.
[[nodiscard]] std::optional<Place>
place_in(std::string_view output, const std::string& mark,
         const std::shared_ptr<const detail::Backend>& backend) {
  const auto values = record_in(output, mark, "made", 3U);
  if (!values.has_value() || values->back() != "1") {
    return std::nullopt;
  }
  return Place{.backend = backend,
               .pane = std::string{(*values)[0]},
               .server = std::string{(*values)[1]},
               .mark = mark};
}

[[nodiscard]] std::string place_request(const std::string& mark) {
  const std::string made_with = placeholder(mark);
  const std::array<std::string_view, 3> fields{"#{pane_id}", "#{pid}", made_with};
  return record_request(mark, "made", fields_of(fields));
}

// The pane whose id tmux did not get to say. A hook that repeats the
// placeholder's command line opens its pane after that one, and tmux lists
// panes by window, so the lowest id is the one.
[[nodiscard]] expected<std::optional<Place>, CommandFailure>
find_place(const std::shared_ptr<const detail::Backend>& backend,
           const std::string& mark) {
  const auto listed = ask(*backend, {"list-panes", "-a", "-f", placeholder(mark), "-F",
                                     place_request(mark)});
  std::optional<Place> found;
  std::string_view rest{listed.output};
  while (!rest.empty()) {
    const std::string_view line = rest.substr(0, rest.find('\n'));
    if (auto place = place_in(line, mark, backend);
        place.has_value() &&
        (!found.has_value() || std::pair{place->pane.size(), place->pane} <
                                   std::pair{found->pane.size(), found->pane})) {
      found = std::move(place);
    }
    rest.remove_prefix(std::min(rest.size(), line.size() + 1U));
  }
  if (!found.has_value() && listed.failure.has_value() &&
      listed.failure->kind != FailureKind::missing && !server_ended(*listed.failure)) {
    return unexpected(*listed.failure);
  }
  return found;
}

[[nodiscard]] CommandRequest record_start(const Place& place) {
  return {"set-option",
          "-p",
          "-F",
          "-t",
          place.pane,
          std::string{kOption},
          place.mark + std::string{kStarted}};
}

[[nodiscard]] CommandRequest pane_request(const Place& place) {
  return {"display-message",
          "-p",
          "-t",
          place.pane,
          "--",
          record_request(place.mark, "pane",
                         detail::format_request(detail::entity_fields<Pane>()))};
}

// The pane as tmux described it, with the program running in it as `process`.
// tmux 3.8 prints no process id for one that has ended since.
[[nodiscard]] expected<Pane, CommandFailure>
pane_in(const detail::Backend::Answer& answer, const Place& place,
        const std::string& process) {
  const auto fields = detail::entity_fields<Pane>();
  auto values = record_in(answer.output, place.mark, "pane", fields.size());
  if (!values.has_value()) {
    return unexpected(cut_short(place.pane));
  }
  std::string_view& shown = (*values)[static_cast<std::size_t>(Pane::Field::pid)];
  if (shown.empty()) {
    shown = process;
  }
  auto snapshot =
      detail::SnapshotFactory::from_output(place.backend, fields, fields_of(*values));
  if (!snapshot.has_value()) {
    return unexpected(std::move(snapshot.error()));
  }
  if (auto wrong = detail::malformed_number<Pane>(**snapshot); wrong.has_value()) {
    return unexpected(std::move(*wrong));
  }
  return Pane{*std::move(snapshot), 0};
}

[[nodiscard]] std::string_view kill_name(ProgramSignal signal) noexcept {
  return signal == ProgramSignal::kill ? "KILL" : "TERM";
}

// Starts the program with `start` and answers the pane and the process. Each
// command in it that changes the pane directly follows a check that the pane
// still holds the placeholder, so that asking again cannot start it twice.
[[nodiscard]] expected<std::pair<Pane, std::string>, CommandFailure>
start_in(const Place& place, const CommandRequest& start) {
  auto answer = ask(*place.backend, start);
  for (int attempt = 1;; ++attempt) {
    if (answer.failure.has_value() && answer.failure->kind == FailureKind::timeout) {
      return unexpected(*std::move(answer.failure));
    }
    auto seen = standing_in(answer, place);
    if (!seen.has_value() && seen.error().kind != FailureKind::missing) {
      seen = standing(place);
    }
    // The failure repeats the command, so the word alone says nothing.
    const bool unchecked =
        answer.failure.has_value() &&
        answer.failure->diagnostic.find("unknown command: " +
                                        std::string{kNotStarted}) != std::string::npos;
    // An option's name is a format too. tmux calls an empty one either of these.
    const bool unnamed =
        answer.failure.has_value() &&
        (answer.failure->diagnostic.starts_with("ambiguous option: ") ||
         answer.failure->diagnostic.starts_with("invalid option: "));
    if (!seen.has_value()) {
      if (answer.failure.has_value() && !unchecked) {
        return unexpected(*std::move(answer.failure));
      }
      // A check that failed because there is no pane says less than that.
      return unexpected(!unchecked && is_cut_short(seen.error())
                            ? cut_short_after_start(place.pane)
                            : std::move(seen.error()));
    }
    CommandBatch again;
    if (seen->holds == "1") {
      const auto process = whole_number(seen->recorded);
      // A signal to process 0 or 1 is a signal to something else.
      if (!process.has_value() || *process < 2) {
        return unexpected(CommandFailure{
            .kind = FailureKind::refused,
            .delivery = DeliveryStatus::replied,
            .exit_code = 0,
            .diagnostic =
                "tmux did not say which process it started in pane " + place.pane});
      }
      auto pane = pane_in(answer, place, seen->recorded);
      if (pane.has_value()) {
        return std::pair{*std::move(pane), std::move(seen->recorded)};
      }
      if (!is_cut_short(pane.error())) {
        return unexpected(std::move(pane.error()));
      }
      again.add(pane_request(place));
    } else if (seen->placeholder == "1" && (unchecked || unnamed)) {
      // tmux ran out of time before it started anything.
      if (attempt < kAttempts) {
        answer = ask(*place.backend, start);
        continue;
      }
    } else if (seen->partial && seen->recorded == seen->process) {
      again.add({"if-shell", "-F", "-t", place.pane, "--",
                 only_if(place, "#{pane_pid}", seen->recorded), "",
                 std::string{kNotStarted}});
      again.add(record_start(place));
      again.add(pane_request(place));
    } else if (!seen->partial && !seen->recorded.empty()) {
      return unexpected(
          replaced(place, seen->recorded, *seen).value_or(cut_short(place.pane)));
    } else if (unchecked && !seen->partial) {
      return unexpected(CommandFailure{
          .kind = FailureKind::missing,
          .delivery = DeliveryStatus::replied,
          .exit_code = 0,
          .diagnostic = "pane " + place.pane +
                        " was made for the program and held something else before "
                        "it was started"});
    } else {
      // Started, and tmux did not get to record it. From 3.8 it may also have
      // ended since, and tmux then no longer shows its process id.
      return unexpected(answer.failure.has_value() && !unnamed && !unchecked
                            ? *std::move(answer.failure)
                            : cut_short_after_start(place.pane));
    }
    if (attempt == kAttempts) {
      return unexpected(seen->placeholder == "1" ? cut_short(place.pane)
                                                 : cut_short_after_start(place.pane));
    }
    again.add(standing_request(place));
    answer = ask(*place.backend, again.request());
  }
}

// Removes the pane of a start that failed, if it holds what the start put in it,
// and adds to the failure what is left.
[[nodiscard]] CommandFailure abandoned(const Place& place, CommandFailure failure) {
  const bool unforked =
      failure.diagnostic.find("respawn pane failed") != std::string::npos;
  std::string condition{"#{||:" + placeholder(place.mark) + "," + held_by(place.mark)};
  if (unforked) {
    for (const std::string_view nothing : {"0", "0-1"}) {
      condition += ",#{==:";
      condition += kUnforked;
      condition += ",";
      condition += nothing;
      condition += "}";
    }
  }
  condition += "}";
  const auto removed = remove_pane(
      place, only_if(place, condition, "1"), [unforked](const Standing& seen) {
        return seen.placeholder == "1" || seen.holds == "1" ||
               (unforked && seen.recorded.empty() && seen.dead == "0" &&
                (seen.process.empty() || seen.process == "-1"));
      });
  if (!removed.has_value()) {
    failure.diagnostic += "; the pane made for it, " + place.pane +
                          ", could not be removed: " + removed.error().diagnostic;
  } else if (!*removed) {
    failure.diagnostic += "; the pane made for it, " + place.pane +
                          ", was left: tmux does not show that it holds what this "
                          "call started";
  }
  return failure;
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

  const std::string mark = support::versions::unique_marker("libtmux-program-");
  std::optional<Place> owned_place;
  try {
    CommandRequest create{"new-session", "-d", "-P", "-F", place_request(mark)};
    if (options.width.has_value()) {
      create.emplace_back("-x");
      create.push_back(std::to_string(*options.width));
    }
    if (options.height.has_value()) {
      create.emplace_back("-y");
      create.push_back(std::to_string(*options.height));
    }
    for (const std::string_view word : {"--", "sh", "-c"}) {
      create.emplace_back(word);
    }
    create.push_back(placeholder_command(backend_->policy().timeout));
    create.push_back(mark);
    // A user's hook can fail a command after tmux did its work, so what tmux
    // printed says whether there is a pane, not how the command ended.
    const auto made = ask(*backend_, create);
    auto place = place_in(made.output, mark, backend_);
    if (!place.has_value()) {
      CommandFailure failure = made.failure.value_or(CommandFailure{
          .kind = FailureKind::refused,
          .delivery = DeliveryStatus::replied,
          .exit_code = 0,
          .diagnostic = "tmux did not name the pane it made for the program"});
      if (failure.delivery == DeliveryStatus::not_started) {
        return unexpected(std::move(failure));
      }
      auto found = find_place(backend_, mark);
      std::optional<Place> there;
      if (found.has_value()) {
        there = *std::move(found);
      } else if (!made.failure.has_value() ||
                 made.failure->delivery != DeliveryStatus::replied ||
                 made.output.find(mark) != std::string::npos) {
        failure.diagnostic += "; tmux may have made a pane for it all the same, which "
                              "runs as " +
                              mark + " and ends by itself";
      }
      if (!there.has_value()) {
        if (found.has_value() && !made.failure.has_value()) {
          // A later command of a user's `command-error` hook can hide the refusal.
          failure.diagnostic = "tmux made no pane for the program and did not say why";
        }
        return unexpected(std::move(failure));
      }
      place = *std::move(there);
    }
    owned_place = *place;
    if (made.failure.has_value() && made.failure->delivery != DeliveryStatus::replied) {
      auto failed = abandoned(*place, *made.failure);
      owned_place.reset();
      return unexpected(std::move(failed));
    }

    const std::string& pane = place->pane;
    const CommandRequest check{"if-shell", "-F",
                               "-t",       pane,
                               "--",       only_if(*place, placeholder(mark), "1"),
                               "",         std::string{kNotStarted}};
    // One invocation, so the program cannot end between being started and
    // being read: tmux runs the list through before it looks at its children. A
    // user's hook on `set-option` or `display-message` can hold it up in between,
    // and `respawn-pane` runs none, so what it started is recorded right behind it.
    CommandBatch start;
    start.add(check);
    start.add({"set-option", "-p", "-t", pane, "remain-on-exit", "on"});
    // tmux otherwise scrolls the program's last screen to write its own line.
    start.add(check);
    start.add({"set-option", "-p", "-t", pane, "remain-on-exit-format", ""});
    CommandRequest launch{"respawn-pane", "-k", "-t", pane};
    for (const CommandArgument& argument : where.arguments()) {
      launch.push_back(argument);
    }
    append_argv(launch, std::move(options.argv));
    start.add(check);
    start.add(std::move(launch));
    start.add(record_start(*place));
    start.add(pane_request(*place));
    start.add(standing_request(*place));
    auto started = start_in(*place, start.request());
    if (!started.has_value()) {
      auto failed = abandoned(*place, std::move(started.error()));
      owned_place.reset();
      return unexpected(std::move(failed));
    }
    auto origin = std::make_shared<const Program::Origin>(*std::move(place),
                                                          std::move(started->second));
    owned_place.reset();
    return Program{std::move(started->first), std::move(origin)};
  } catch (...) {
    // A throwing CommandObserver or allocation failure must not orphan the pane.
    const detail::Backend::SuppressObserver quiet;
    try {
      if (!owned_place.has_value()) {
        auto found = find_place(backend_, mark);
        if (found.has_value()) {
          owned_place = *std::move(found);
        }
      }
      if (owned_place.has_value()) {
        static_cast<void>(abandoned(
            *owned_place, CommandFailure{.kind = FailureKind::refused,
                                         .delivery = DeliveryStatus::replied,
                                         .exit_code = 0,
                                         .diagnostic = "starting the program threw"}));
      }
    } catch (...) {
    }
    throw;
  }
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
  // How long the end may be known before the pane is dead, without and with a pipe.
  struct Rest {
    detail::Deadline drained;
    detail::Deadline piped;
  };
  std::optional<Rest> rest;
  // How the program ended, once a look has said so. No later one takes it back:
  // the pane may go or change hands while the rest of the output is awaited.
  std::optional<ProgramStatus> known;
  bool piped = false;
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
      return known.has_value() ? *known : std::move(current);
    }
    if (current.has_value() && current->ended()) {
      known = *current;
      piped = seen->pipe == "1";
      if (seen->dead == "1") {
        return current;
      }
    }
    auto nap = pause;
    if (known.has_value()) {
      if (!rest.has_value()) {
        rest = Rest{.drained = detail::Deadline::within(kDrain),
                    .piped = options.timeout.has_value()
                                 ? deadline
                                 : detail::Deadline::within(kPiped)};
      }
      const detail::Deadline& last = piped ? rest->piped : rest->drained;
      if (last.expired()) {
        return *known;
      }
      nap = std::min(nap, last.remaining().value_or(nap));
    }
    if (deadline.expired()) {
      return known.has_value() ? *known : std::move(current);
    }
    std::this_thread::sleep_for(std::min(nap, deadline.remaining().value_or(nap)));
  }
}

expected<std::string, CommandFailure> Program::capture(CaptureOptions options) const {
  if (auto other = origin_->lost(); other.has_value()) {
    return unexpected(std::move(*other));
  }
  auto screen = pane_.capture(std::move(options));
  if (!screen.has_value()) {
    if (screen.error().kind == FailureKind::refused) {
      if (const auto seen = origin_->seen(); !seen.has_value()) {
        return unexpected(seen.error());
      }
    }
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
  const std::string& pane = origin_->place.pane;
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
  if (auto other = origin_->lost(); other.has_value()) {
    return unexpected(std::move(*other));
  }
  const std::string kill = "kill -s " + std::string{kill_name(signal)} + " " + process;
  std::string shown = process;
  std::string command = kill;
  for (int attempt = 1;; ++attempt) {
    // Check the target with `if-shell -F` before running the job. If tmux runs
    // out of time expanding a format it returns empty, which `sh -c` exits 0
    // for whereas `if-shell -F` treats as false. The job itself holds no format
    // expansion and prints nothing when it succeeds. What tmux prints when it
    // fails has to be a command it has: an error about one it has not ends tmux
    // 3.5 to 3.7c when this client was ended while the job ran.
    const std::string job{"if-shell -t " + pane + " -- '" + command + "' '' " +
                          "'display-message -p " + std::string{kNotSignalled} + "'"};
    const auto asked = ask(*origin_->place.backend,
                           {"if-shell", "-F", "-t", pane, "--",
                            "#{==:" + origin_->signalled(shown) + "," + process + "}",
                            job, "display-message -p " + std::string{kNotSignalled}});
    if (!asked.failure.has_value() &&
        asked.output.find(kNotSignalled) == std::string::npos) {
      return {};
    }
    if (asked.failure.has_value() && asked.failure->kind != FailureKind::refused) {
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
          .exit_code = 0,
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
      shown.clear();
      command = "test \"$(ps -o ppid= -p " + process + ")\" -eq " +
                origin_->place.server + " && " + kill;
    }
  }
}

expected<void, CommandFailure> Program::close() {
  if (!open_) {
    return {};
  }
  // What somebody else put in the pane is not this owner's to remove, nor is a
  // pane with the same id on a server that took this one's place.
  if (origin_->lost().has_value()) {
    open_ = false;
    return {};
  }
  const auto removed =
      remove_pane(origin_->place, origin_->holds(), [this](const Standing& seen) {
        return !origin_->lost(seen).has_value();
      });
  if (!removed.has_value()) {
    return unexpected(removed.error());
  }
  open_ = false;
  return {};
}

LIBTMUX_NAMESPACE_END
