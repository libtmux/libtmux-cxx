// A program started from its argument vector, and owned until it is closed.
//
// Where a screen is read after the program ends, the program stays until its
// output has been seen: tmux can close a pane without reading the end of it.

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <gtest/gtest.h>

#include "libtmux/cancellation.hpp"
#include "libtmux/command.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/program.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/environment_guard.hpp"
#include "libtmux/testing/scoped_server.hpp"
#include "libtmux/version.hpp"
#include "support/rejected_daemon.hpp"
#include "support/standin.hpp"

namespace {

using libtmux::CommandFailure;
using libtmux::CommandRequest;
using libtmux::DeliveryStatus;
using libtmux::FailureKind;
using libtmux::Program;
using libtmux::ProgramOptions;
using libtmux::ProgramSignal;
using libtmux::ProgramState;
using libtmux::ProgramStatus;
using libtmux::Server;
using libtmux::test::rejected::PrivateDirectory;
using libtmux::test::rejected::shell_quote;
using libtmux::test::rejected::slurp;

static_assert(!std::is_copy_constructible_v<Program>);
static_assert(!std::is_copy_assignable_v<Program>);
static_assert(std::is_nothrow_move_constructible_v<Program>);
static_assert(std::is_nothrow_move_assignable_v<Program>);
static_assert(!std::is_default_constructible_v<Program>);

constexpr std::chrono::seconds kPatience{20};
constexpr libtmux::Version kNeeded{.major = 3, .minor = 7};
// The first release that names no terminal for a pane somebody emptied.
constexpr libtmux::Version kSaysEmptied{.major = 3, .minor = 8, .revision = 1};

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

// Every pane the server has, as one sorted line, to compare before and after.
std::string panes_of(const Server& server) {
  const auto listed =
      server.run({"list-panes", "-a", "-F", "#{session_name} #{pane_id}"});
  EXPECT_TRUE(listed.has_value()) << (listed ? "" : listed.error().diagnostic);
  return listed.value_or("unreadable");
}

std::string sessions_of(const Server& server) {
  const auto listed = server.run({"list-sessions", "-F", "#{session_id}"});
  EXPECT_TRUE(listed.has_value()) << (listed ? "" : listed.error().diagnostic);
  return listed.value_or("unreadable");
}

ProgramStatus ended(const Program& program) {
  const auto status = program.wait({.timeout = kPatience});
  EXPECT_TRUE(status.has_value()) << (status ? "" : status.error().diagnostic);
  return status.value_or(ProgramStatus{});
}

// Polls the screen, because `Pane::wait_for_text` credits only output it can
// tell apart from input and these cases send none before they look.
template <typename Captured>
bool shows(const Captured& program, std::string_view wanted) {
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (std::chrono::steady_clock::now() < give_up) {
    const auto screen = program.capture();
    if (!screen.has_value()) {
      ADD_FAILURE() << screen.error().diagnostic;
      return false;
    }
    if (screen->find(wanted) != std::string::npos) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  return false;
}

bool process_is_gone(long long pid) {
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (std::chrono::steady_clock::now() < give_up) {
    if (::kill(static_cast<pid_t>(pid), 0) != 0) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  return false;
}

std::filesystem::path script(const std::filesystem::path& path, std::string_view body) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream{path} << "#!/bin/sh\n" << body << '\n';
  EXPECT_EQ(::chmod(path.c_str(), 0700), 0);
  return path;
}

// A transport that hands every command to a real server, counts them, and
// lets a case answer one itself.
class Forwarding final : public libtmux::CommandExecutor {
public:
  using Answer = libtmux::expected<std::string, CommandFailure>;
  using Intercept =
      std::function<std::optional<Answer>(const CommandRequest&, const Server&)>;

  explicit Forwarding(Server real, Intercept intercept = {})
      : real_{std::move(real)}, intercept_{std::move(intercept)} {}

  Answer run(const CommandRequest& command, std::optional<std::chrono::milliseconds>,
             std::optional<std::size_t>) const override {
    ++calls;
    if (intercept_) {
      if (auto answered = intercept_(command, real_); answered.has_value()) {
        return *std::move(answered);
      }
    }
    return real_.run(command);
  }

  mutable int calls{};

private:
  Server real_;
  Intercept intercept_;
};

bool names(const CommandRequest& command, std::string_view word) {
  for (const libtmux::CommandArgument& argument : command.arguments()) {
    if (argument.value().find(word) != std::string::npos) {
      return true;
    }
  }
  return false;
}

// `command` with the arguments that hold `word` passed through `change`.
CommandRequest rewritten(const CommandRequest& command, std::string_view word,
                         const std::function<std::string(const std::string&)>& change) {
  CommandRequest changed;
  for (const libtmux::CommandArgument& argument : command.arguments()) {
    const std::string value{argument.value()};
    changed.push_back(value.find(word) == std::string::npos
                          ? argument
                          : libtmux::CommandArgument{change(value)});
  }
  return changed;
}

// Rewrites the single-quoted job passed to the inner `if-shell` inside
// `Program::terminate`'s `if-shell -F` guard.
CommandRequest
rewritten_kill(const CommandRequest& command,
               const std::function<std::string(const std::string&)>& change) {
  return rewritten(command, "kill -s", [&change](const std::string& value) {
    const std::size_t start = value.find("'kill -s");
    if (start == std::string::npos) {
      return value;
    }
    const std::size_t end = value.find('\'', start + 1U);
    if (end == std::string::npos) {
      return value;
    }
    const std::string job = value.substr(start + 1U, end - start - 1U);
    return value.substr(0, start) + "\"" + change(job) + "\"" + value.substr(end + 1U);
  });
}

Server over(const std::shared_ptr<Forwarding>& executor, libtmux::Version version) {
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = version});
  EXPECT_TRUE(server.has_value());
  return server.value();
}

libtmux::Version running(const Server& server);

std::string replaced_in(std::string text, std::string_view from,
                        const std::string& to) {
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size())) {
    text.replace(at, from.size(), to);
  }
  return text;
}

// `real`, whose tmux prints `process` for the pane while a start is under way.
Server starting_as(const Server& real, const std::string& process) {
  return over(
      std::make_shared<Forwarding>(
          real,
          [&process](const CommandRequest& command,
                     const Server& forward) -> std::optional<Forwarding::Answer> {
            if (!names(command, "respawn-pane") && !names(command, "kill-pane")) {
              return std::nullopt;
            }
            return forward.run(
                rewritten(command, "pane_pid}", [&process](std::string format) {
                  format = replaced_in(std::move(format), "#{pane_pid}", process);
                  format = replaced_in(std::move(format), "#{p10:pane_pid}",
                                       "#{p10:#{l:" + process + "}}");
                  return replaced_in(std::move(format), ":pane_pid}",
                                     ":#{l:" + process + "}}");
                }));
          }),
      running(real));
}

libtmux::Version running(const Server& server) {
  const auto version = server.tmux_version();
  EXPECT_TRUE(version.has_value());
  return version.value_or(libtmux::kMinimumSupported);
}

// A private server of whichever tmux is on PATH. One that is too old to run a
// program skips here and is held to its refusal by `ProgramRefusal`.
class ProgramRun : public testing::Test {
protected:
  void SetUp() override {
    auto started = libtmux::test::ScopedTmuxServer::start();
    ASSERT_TRUE(started.has_value()) << started.error();
    fixture_.emplace(*std::move(started));
    if (running(connected()) < kNeeded) {
      GTEST_SKIP() << "run_program is refused before 3.7";
    }
  }

  [[nodiscard]] const libtmux::test::ScopedTmuxServer& fixture() const {
    return fixture_.value();
  }
  [[nodiscard]] Server connected() const { return connect(fixture()); }

private:
  std::optional<libtmux::test::ScopedTmuxServer> fixture_;
};

// A process that proves it was not signalled: it repeats a line typed at it.
constexpr std::string_view kAnswering{"read line; echo \"pong:$line\"; exec sleep 600"};

bool answers(const libtmux::Pane& pane) {
  if (!pane.send_text("ping").has_value() || !pane.send_key("Enter").has_value()) {
    return false;
  }
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (std::chrono::steady_clock::now() < give_up) {
    const auto screen = pane.capture();
    if (!screen.has_value()) {
      return false;
    }
    if (screen->find("pong:ping") != std::string::npos) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  return false;
}

TEST_F(ProgramRun, AnExitStatusIsWhatTheProgramReturned) {
  const Server server = connected();

  auto program = server.run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const ProgramStatus status = ended(*program);
  EXPECT_EQ(status.state, ProgramState::exited);
  EXPECT_EQ(status.exit_status, 7);
  EXPECT_FALSE(status.signal.has_value());
  EXPECT_TRUE(status.signal_name.empty());
  EXPECT_TRUE(status.exited());
  EXPECT_TRUE(status.ended());
}

TEST_F(ProgramRun, ASignalIsReportedAsTheSignalThatEndedIt) {
  const Server server = connected();

  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const auto before = program->status();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  EXPECT_EQ(before->state, ProgramState::running);
  EXPECT_FALSE(before->ended());

  const auto asked = program->terminate();
  ASSERT_TRUE(asked.has_value()) << asked.error().diagnostic;
  const ProgramStatus status = ended(*program);
  EXPECT_EQ(status.state, ProgramState::signalled);
  EXPECT_FALSE(status.exit_status.has_value());
  // SIGTERM is 15 on every platform, so the number is known even where tmux
  // reports the name.
  EXPECT_EQ(status.signal, 15);
  EXPECT_EQ(status.signal_name, "TERM");

  // Asking again is not a failure: the program is already over.
  EXPECT_TRUE(program->terminate().has_value());
  EXPECT_TRUE(program->terminate(ProgramSignal::kill).has_value());
  EXPECT_EQ(ended(*program), status);
}

// tmux keeps a pane alive when output was still unread as the program ended and
// another process holds the terminal. This server always answers like that.
TEST_F(ProgramRun, AProcessLeftOnTheTerminalDoesNotHideTheEnd) {
  const Server real = connected();
  int reads = 0;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&reads](const CommandRequest& command,
                        const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!names(command, "#{pane_dead}")) {
                   return std::nullopt;
                 }
                 ++reads;
                 return forward.run(
                     rewritten(command, "#{pane_dead}", [](std::string format) {
                       return format.replace(format.find("#{pane_dead}"), 12U, "0");
                     }));
               }),
           running(real));
  for (const std::string left :
       {"sleep 2 &", "for i in 1 2 3 4; do echo more; sleep 0.5; done &"}) {
    SCOPED_TRACE(left);
    auto program = server.run_program(
        {"sh", "-c", "trap '' HUP; " + left + " seq 1 5000; exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const ProgramStatus status = ended(*program);
    EXPECT_EQ(status.state, ProgramState::exited);
    EXPECT_EQ(status.exit_status, 7);

    // tmux gets the time to read the rest: one look does not end the wait.
    reads = 0;
    EXPECT_EQ(ended(*program), status);
    EXPECT_GT(reads, 1);
    const auto asked = program->terminate();
    EXPECT_TRUE(asked.has_value()) << asked.error().diagnostic;
    const auto closed = program->close();
    EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  }
}

// tmux keeps what a pipe's command has not taken, and drops it with the pane.
TEST_F(ProgramRun, AUsersPipeGetsTheWholeOutput) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto log = directory.path() / "log";
  const auto go = directory.path() / "go";
  const auto piped_to = [&server](const std::string& command) {
    // More than the system holds for a command that does not read.
    auto program =
        server.run_program({"sh", "-c", "read line; seq 1 100000; sleep 0.3; exit 7"});
    EXPECT_TRUE(program.has_value()) << program.error().diagnostic;
    if (program.has_value()) {
      const std::string pane = program->pane().id().str();
      EXPECT_TRUE(server.run({"pipe-pane", "-t", pane, command}).has_value());
      EXPECT_TRUE(server.run({"send-keys", "-t", pane, "Enter"}).has_value());
    }
    return program;
  };
  {
    // Reads nothing until tmux has known the end for a while.
    auto program =
        piped_to("for i in $(seq 600); do [ -e '" + go.string() +
                 "' ] && break; sleep 0.1; done; exec cat >'" + log.string() + "'");
    ASSERT_TRUE(program.has_value());
    std::thread reader{[&server, &go, pane = program->pane().id().str()] {
      const auto give_up = std::chrono::steady_clock::now() + kPatience;
      while (!server.run({"display-message", "-p", "-t", pane, "#{pane_dead_status}"})
                  .value_or("")
                  .starts_with('7') &&
             std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{1500});
      std::ofstream{go} << "go\n";
    }};
    EXPECT_EQ(ended(*program).exit_status, 7);
    EXPECT_TRUE(program->close().has_value());
    reader.join();
  }
  const auto logged = [&log] {
    std::ifstream file{log};
    std::string last;
    for (std::string line; std::getline(file, line);) {
      last = line;
    }
    return last.substr(0, last.find('\r'));
  };
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (logged() != "100000" && std::chrono::steady_clock::now() < give_up) {
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  EXPECT_EQ(logged(), "100000") << "the user's log was cut off";

  // One that never reads holds up the wait until its deadline, and no longer.
  auto program = piped_to("exec sleep 30");
  ASSERT_TRUE(program.has_value());
  const auto status = program->wait({.timeout = std::chrono::seconds{4}});
  ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
  EXPECT_EQ(status->exit_status, 7) << "the deadline hid an end that was known";
}

// A wait goes on after the program's end, to let tmux read what is left.
TEST_F(ProgramRun, AnEndThatWasReadIsReportedWhateverComesNext) {
  const Server real = connected();
  bool known = false;
  int reads_after = 0;
  std::function<std::optional<Forwarding::Answer>(const std::string&)> next;
  const Server server = over(
      std::make_shared<Forwarding>(
          real,
          [&known, &reads_after,
           &next](const CommandRequest& command,
                  const Server& forward) -> std::optional<Forwarding::Answer> {
            if (!names(command, "#{pane_dead}") || names(command, "respawn-pane")) {
              return std::nullopt;
            }
            const std::string pane{command.arguments()[3].value()};
            if (known) {
              ++reads_after;
              if (auto answered = next(pane); answered.has_value()) {
                return answered;
              }
            }
            known =
                forward
                    .run({"display-message", "-p", "-t", pane, "#{pane_dead_status}"})
                    .value_or("")
                    .starts_with('7');
            // As if a process the program left there still held its terminal.
            return forward.run(
                rewritten(command, "#{pane_dead}", [](const std::string& format) {
                  return replaced_in(format, "#{pane_dead}", "0");
                }));
          }),
      running(real));
  const auto fails = [](DeliveryStatus delivery) {
    return [delivery](const std::string&) -> std::optional<Forwarding::Answer> {
      return libtmux::unexpected(CommandFailure{.kind = FailureKind::timeout,
                                                .delivery = delivery,
                                                .exit_code = 0,
                                                .diagnostic = "no answer"});
    };
  };
  const auto runs = [&real](std::vector<std::string> words) {
    return
        [&real, words](const std::string& pane) -> std::optional<Forwarding::Answer> {
          CommandRequest command;
          for (const std::string& word : words) {
            command.push_back(word == "PANE" ? pane : word);
          }
          const auto ran = real.run(command);
          static_cast<void>(ran);
          return std::nullopt;
        };
  };
  const auto cut = [](const std::string&) -> std::optional<Forwarding::Answer> {
    return "\n";
  };
  for (const auto& [what, happens] :
       {std::pair<std::string, decltype(next)>{"killed",
                                               runs({"kill-pane", "-t", "PANE"})},
        std::pair<std::string, decltype(next)>{
            "respawned", runs({"respawn-pane", "-k", "-t", "PANE", "sleep 30"})},
        std::pair<std::string, decltype(next)>{"unanswered",
                                               fails(DeliveryStatus::indeterminate)},
        std::pair<std::string, decltype(next)>{"cut short", cut}}) {
    for (const bool limited : {false, true}) {
      SCOPED_TRACE(what + (limited ? ", with a deadline" : ""));
      known = false;
      reads_after = 0;
      next = happens;
      auto program = server.run_program({"sh", "-c", "exit 7"});
      ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
      const std::string pane = program->pane().id().str();
      const auto give_up = std::chrono::steady_clock::now() + kPatience;
      while (!real.run({"display-message", "-p", "-t", pane, "#{pane_dead_status}"})
                  .value_or("")
                  .starts_with('7') &&
             std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
      }
      const auto status =
          limited ? program->wait({.timeout = std::chrono::milliseconds{300}})
                  : program->wait();
      ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
      EXPECT_EQ(status->state, ProgramState::exited);
      EXPECT_EQ(status->exit_status, 7);
      if (!limited) {
        EXPECT_GT(reads_after, 0) << "nothing came after the end";
      }
      known = false;
      EXPECT_TRUE(program->close().has_value());
      const auto left = real.run({"kill-pane", "-t", pane});
      EXPECT_EQ(left.has_value(), what == "respawned");
    }
  }
}

// The terminal never runs dry then, and the end is known all the same.
TEST_F(ProgramRun, AProcessThatNeverStopsWritingDoesNotHoldUpTheWait) {
  const Server server = connected();
  // What it leaves running is ended after 15 seconds, closed or not.
  auto program =
      server.run_program({"sh", "-c",
                          "trap '' HUP; yes more & writer=$!; "
                          "(sleep 15; kill -KILL $writer) >/dev/null 2>&1 </dev/null & "
                          "sleep 0.3; exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const auto began = std::chrono::steady_clock::now();
  const ProgramStatus status = ended(*program);
  EXPECT_EQ(status.exit_status, 7);
  EXPECT_LT(std::chrono::steady_clock::now() - began, std::chrono::seconds{8})
      << "the wait went on for as long as the other process wrote";
}

TEST_F(ProgramRun, AProgramThatIgnoresTerminateIsKilled) {
  const Server server = connected();

  auto program =
      server.run_program({"sh", "-c", "trap '' TERM; echo ready; exec sleep 600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "ready"));

  ASSERT_TRUE(program->terminate().has_value());
  const auto ignored = program->wait({.timeout = std::chrono::milliseconds{300}});
  ASSERT_TRUE(ignored.has_value()) << ignored.error().diagnostic;
  EXPECT_EQ(ignored->state, ProgramState::running);

  ASSERT_TRUE(program->terminate(ProgramSignal::kill).has_value());
  const ProgramStatus status = ended(*program);
  EXPECT_EQ(status.state, ProgramState::signalled);
  EXPECT_EQ(status.signal, 9);
  EXPECT_EQ(status.signal_name, "KILL");
}

// A control client, attached until this goes away.
class AttachedClient {
public:
  AttachedClient(const Server& server, const std::filesystem::path& socket,
                 std::string_view session) {
    const std::string command = "tmux -S " + shell_quote(socket.string()) +
                                " -C attach-session -t " +
                                shell_quote(std::string{session}) + " >/dev/null 2>&1";
    client_ = ::popen(command.c_str(), "w");
    const auto give_up = std::chrono::steady_clock::now() + kPatience;
    while (client_ != nullptr && std::chrono::steady_clock::now() < give_up) {
      const auto clients = server.clients();
      if (clients.has_value() && !clients->empty()) {
        attached_ = true;
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
  }
  AttachedClient(const AttachedClient&) = delete;
  AttachedClient& operator=(const AttachedClient&) = delete;
  ~AttachedClient() {
    if (client_ != nullptr) {
      ::pclose(client_);
    }
  }
  [[nodiscard]] bool attached() const noexcept { return attached_; }

private:
  FILE* client_{nullptr};
  bool attached_{false};
};

// A program can hang up its own terminal and carry on. tmux 3.8 then prints no
// process id for its pane, so the program writes it down.
constexpr std::string_view kDetached{
    "trap '' HUP; exec <&- >&- 2>&-; echo $$ >\"$0\"; exec sleep 600"};

// Runs one, and waits until tmux has seen its terminal close.
libtmux::expected<Program, CommandFailure>
without_a_terminal(const Server& server, const std::filesystem::path& ready) {
  auto program =
      server.run_program({"sh", "-c", std::string{kDetached}, ready.string()});
  if (!program.has_value()) {
    return program;
  }
  const bool says_so = running(server) >= libtmux::Version{.major = 3, .minor = 8};
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (!std::filesystem::exists(ready) ||
         (says_so && program->pane().expand("#{pane_pid}").value_or("?") != "")) {
    if (std::chrono::steady_clock::now() > give_up) {
      ADD_FAILURE() << "the program still has its terminal";
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  std::this_thread::sleep_for(std::chrono::milliseconds{100});
  return program;
}

TEST_F(ProgramRun, AProgramThatClosedItsTerminalIsStillReadAndSignalled) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  for (const auto& [signal, number] : {std::pair{ProgramSignal::terminate, SIGTERM},
                                       std::pair{ProgramSignal::kill, SIGKILL}}) {
    SCOPED_TRACE(number);
    auto program =
        without_a_terminal(server, directory.path() / std::to_string(number));
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const auto process = static_cast<pid_t>(program->pane().pid());
    const auto before = program->status();
    ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
    EXPECT_EQ(before->state, ProgramState::running);
    ASSERT_EQ(::kill(process, 0), 0);

    const auto asked = program->terminate(signal);
    EXPECT_TRUE(asked.has_value()) << asked.error().diagnostic;
    const auto after = program->wait({.timeout = std::chrono::seconds{5}});
    ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
    EXPECT_EQ(after->signal, number) << "the program was not signalled";
    if (!after->ended()) {
      EXPECT_EQ(::kill(process, SIGKILL), 0);
    }
  }
}

void expect_missing(const libtmux::expected<void, CommandFailure>& answer) {
  ASSERT_FALSE(answer.has_value()) << "nothing was signalled, and it was not said";
  EXPECT_EQ(answer.error().kind, FailureKind::missing) << answer.error().diagnostic;
}

template <typename Value>
std::optional<CommandFailure>
failure_of(const libtmux::expected<Value, CommandFailure>& answer) {
  return answer.has_value() ? std::nullopt : std::optional{answer.error()};
}

// Closing gives up a pane that no longer holds the program, and leaves it.
void expect_left_by_close(const Server& server, Program& program) {
  const auto closed = program.close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program.open());
  EXPECT_TRUE(server.pane(program.pane().id()).has_value())
      << "a pane that holds somebody else's process was removed";
}

TEST_F(ProgramRun, ASignalThatCouldNotBeSentIsReported) {
  const Server real = connected();
  bool fail = true;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&fail](const CommandRequest& command,
                       const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!fail) {
                   return std::nullopt;
                 }
                 // As `kill` does for a program of another user's.
                 return forward.run(rewritten_kill(command, [](const auto&) {
                   return std::string{"exit 1"};
                 }));
               }),
           running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;

  const auto asked = program->terminate();
  ASSERT_FALSE(asked.has_value()) << "nothing was signalled, and it was not said";
  EXPECT_EQ(asked.error().kind, FailureKind::refused) << asked.error().diagnostic;
  EXPECT_NE(asked.error().diagnostic.find(std::to_string(program->pane().pid())),
            std::string::npos)
      << asked.error().diagnostic;
  const auto status = program->status();
  ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
  EXPECT_EQ(status->state, ProgramState::running);

  fail = false;
  EXPECT_TRUE(program->terminate().has_value());
  EXPECT_EQ(ended(*program).signal, SIGTERM);
}

// What replaced it runs the same command, and on 3.8 it looks like the program
// again once it has ended as well.
TEST_F(ProgramRun, AProgramThatWasReplacedStaysReplaced) {
  const Server server = connected();
  for (const std::string first : {"status", "wait", "capture", "terminate"}) {
    SCOPED_TRACE(first);
    auto program = server.run_program({"sh", "-c", "read line; exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const std::string pane = program->pane().id().str();
    ASSERT_TRUE(server.run({"respawn-pane", "-k", "-t", pane}).has_value());
    const auto failed = [&program](const std::string& call) {
      if (call == "terminate") {
        const auto sent = program->terminate();
        return sent.has_value() ? std::optional<CommandFailure>{}
                                : std::optional{sent.error()};
      }
      if (call == "capture") {
        const auto screen = program->capture();
        return screen.has_value() ? std::optional<CommandFailure>{}
                                  : std::optional{screen.error()};
      }
      const auto status =
          call == "wait" ? program->wait({.timeout = kPatience}) : program->status();
      return status.has_value() ? std::optional<CommandFailure>{}
                                : std::optional{status.error()};
    };
    const auto told = failed(first);
    ASSERT_TRUE(told.has_value()) << "another process was taken for the program";
    EXPECT_EQ(told->kind, FailureKind::missing) << told->diagnostic;

    ASSERT_TRUE(server.run({"send-keys", "-t", pane, "Enter"}).has_value());
    const auto give_up = std::chrono::steady_clock::now() + kPatience;
    while (server.run({"display-message", "-p", "-t", pane, "#{pane_dead}"})
                   .value_or("")
                   .substr(0, 1) != "1" &&
           std::chrono::steady_clock::now() < give_up) {
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
    for (const std::string call : {"status", "wait", "capture", "terminate"}) {
      SCOPED_TRACE("then " + call);
      const auto again = failed(call);
      ASSERT_TRUE(again.has_value()) << "the other process is read as the program now";
      EXPECT_EQ(again->kind, FailureKind::missing);
      EXPECT_EQ(again->diagnostic, told->diagnostic);
    }
    expect_left_by_close(server, *program);
    EXPECT_TRUE(server.run({"kill-pane", "-t", pane}).has_value());
  }
}

// tmux 3.5 to 3.7c end with every session when they have something to say to a
// client that was ended while it waited for a job or for a user's hook.
TEST_F(ProgramRun, ACallThatRunsOutOfTimeLeavesTheUsersServerRunning) {
  const Server real = connected();
  const auto hurried = Server::at_socket_path(
      fixture().socket_path().string(), {},
      libtmux::ExecutionPolicy{.timeout = std::chrono::milliseconds{400}});
  ASSERT_TRUE(hurried.has_value()) << hurried.error().diagnostic;
  const std::string panes_before = panes_of(real);
  bool hurry = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&hurry, &hurried](const CommandRequest& command,
                                  const Server&) -> std::optional<Forwarding::Answer> {
                 if (!hurry) {
                   return std::nullopt;
                 }
                 // The job outlasts its client, and then fails.
                 return hurried->run(rewritten_kill(command, [](const auto&) {
                   return std::string{"sleep 0.8; exit 1"};
                 }));
               }),
           running(real));
  const auto still_up = [&real] {
    std::this_thread::sleep_for(std::chrono::milliseconds{1200});
    const auto said = real.run({"display-message", "-p", "#{pid}"});
    return said.has_value();
  };
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;

  hurry = true;
  const auto asked = program->terminate();
  ASSERT_FALSE(asked.has_value());
  EXPECT_EQ(asked.error().kind, FailureKind::timeout) << asked.error().diagnostic;
  hurry = false;
  ASSERT_TRUE(still_up()) << "a signal ended the tmux server";

  ASSERT_TRUE(real.run({"set-hook", "-g", "after-kill-pane",
                        "run-shell 'sleep 0.8; echo saved'"})
                  .has_value());
  hurry = true;
  // On a busy machine the limit can pass before tmux has answered at all.
  const auto rushed = program->close();
  hurry = false;
  ASSERT_TRUE(still_up()) << "closing a program ended the tmux server";
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_TRUE(rushed.has_value() || rushed.error().kind == FailureKind::timeout)
      << rushed.error().diagnostic;
  EXPECT_EQ(panes_of(real), panes_before);
}

// 3.7 still prints the process id of a program that has ended, and the system
// may have given that number to somebody else.
TEST_F(ProgramRun, AProgramThatHasEndedIsNotSignalledByItsNumber) {
  const Server real = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const std::string log = (directory.path() / "log").string();
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&log](const CommandRequest& command,
                      const Server& forward) -> std::optional<Forwarding::Answer> {
                 return forward.run(
                     rewritten_kill(command, [&log](const std::string& job) {
                       return "echo " + job + " >>" + log + "; " + job;
                     }));
               }),
           running(real));

  auto live = server.run_program({"sleep", "600"});
  ASSERT_TRUE(live.has_value()) << live.error().diagnostic;
  ASSERT_TRUE(live->terminate().has_value());
  ASSERT_EQ(slurp(log), "kill -s TERM " + std::to_string(live->pane().pid()) + "\n");

  auto over = server.run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(over.has_value()) << over.error().diagnostic;
  ASSERT_EQ(ended(*over).exit_status, 7);
  EXPECT_TRUE(over->terminate().has_value());
  EXPECT_EQ(slurp(log).find(std::to_string(over->pane().pid())), std::string::npos)
      << slurp(log);
}

// From 3.8 tmux prints no process id for a pane whose terminal is closed, and a
// respawn it does not show may have ended the program. The system may have given
// the number to somebody else by then.
TEST_F(ProgramRun, AProcessThatIsNotTheServersIsNotSignalledForAnEmptyPane) {
  const Server real = connected();
  if (running(real) < libtmux::Version{.major = 3, .minor = 8}) {
    GTEST_SKIP() << "tmux prints the process id of every pane before 3.8";
  }
  auto elsewhere = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(elsewhere.has_value()) << elsewhere.error();
  auto somebodys = connect(*elsewhere).run_program({"sleep", "600"});
  ASSERT_TRUE(somebodys.has_value()) << somebodys.error().diagnostic;
  const std::string process = std::to_string(somebodys->pane().pid());

  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const std::filesystem::path ready = directory.path() / "ready";
  auto program = without_a_terminal(starting_as(real, process), ready);
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  pid_t held{};
  ASSERT_TRUE(std::ifstream{ready} >> held);
  ASSERT_GT(held, 1);

  for (const ProgramSignal signal : {ProgramSignal::terminate, ProgramSignal::kill}) {
    const auto asked = program->terminate(signal);
    ASSERT_FALSE(asked.has_value()) << "nothing was signalled, and it was not said";
    EXPECT_EQ(asked.error().kind, FailureKind::refused) << asked.error().diagnostic;
  }
  EXPECT_EQ(::kill(held, SIGKILL), 0);
  const auto untouched = somebodys->wait({.timeout = std::chrono::milliseconds{300}});
  ASSERT_TRUE(untouched.has_value()) << untouched.error().diagnostic;
  EXPECT_EQ(untouched->state, ProgramState::running)
      << "a process that is not the server's was signalled";
}

// tmux expands a target it cannot find against an attached client's pane, so
// a signal for a pane that has gone would otherwise land on that one.
TEST_F(ProgramRun, TerminatingAProgramWhosePaneIsGoneSignalsNothingElse) {
  const Server server = connected();
  const auto bystander = server.new_session(libtmux::NewSessionOptions{
      .name = "bystander", .shell_command = "sh -c '" + std::string{kAnswering} + "'"});
  ASSERT_TRUE(bystander.has_value()) << bystander.error().diagnostic;
  const auto watched = bystander->active_pane();
  ASSERT_TRUE(watched.has_value()) << watched.error().diagnostic;
  const AttachedClient client{server, fixture().socket_path(), "bystander"};
  ASSERT_TRUE(client.attached());

  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(server.run({"kill-pane", "-t", program->pane().id().str()}).has_value());

  expect_missing(program->terminate());
  expect_missing(program->terminate(ProgramSignal::kill));
  EXPECT_TRUE(answers(*watched))
      << "the pane the attached client was looking at was signalled";
}

TEST_F(ProgramRun, AProcessSomebodyElseStartedInThePaneIsNotSignalled) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const std::string pane = program->pane().id().str();
  ASSERT_TRUE(server
                  .run({"respawn-pane", "-k", "-t", pane, "--", "sh", "-c",
                        std::string{kAnswering}})
                  .has_value());
  const auto replaced = server.pane(program->pane().id());
  ASSERT_TRUE(replaced.has_value()) << replaced.error().diagnostic;
  ASSERT_NE(replaced->pid(), program->pane().pid());

  expect_missing(program->terminate());
  expect_missing(program->terminate(ProgramSignal::kill));
  EXPECT_TRUE(answers(*replaced)) << "the process somebody else started was signalled";
}

// A pane somebody respawned holds their process. Read as this program, it
// would hand back that process's state, exit status and screen.
TEST_F(ProgramRun, AProcessSomebodyElseStartedInThePaneIsNotReadAsTheProgram) {
  const Server server = connected();
  auto program = server.run_program({"sh", "-c", "echo ours; exec sleep 600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "ours"));
  const libtmux::Pane started = program->pane();
  ASSERT_TRUE(server
                  .run({"respawn-pane", "-k", "-t", started.id().str(), "--", "sh",
                        "-c", "echo theirs; exec sleep 601"})
                  .has_value());
  const auto replaced = server.pane(started.id());
  ASSERT_TRUE(replaced.has_value()) << replaced.error().diagnostic;
  ASSERT_NE(replaced->pid(), started.pid());
  ASSERT_TRUE(shows(*replaced, "theirs"));

  const auto status = program->status();
  ASSERT_FALSE(status.has_value()) << "another process was read as this program";
  EXPECT_EQ(status.error().kind, FailureKind::missing) << status.error().diagnostic;
  EXPECT_NE(status.error().diagnostic.find(std::to_string(replaced->pid())),
            std::string::npos)
      << status.error().diagnostic;
  // A wait reports it rather than watching a process that is not the program.
  const auto waited = program->wait({.timeout = kPatience});
  ASSERT_FALSE(waited.has_value());
  EXPECT_EQ(waited.error().kind, FailureKind::missing);
  const auto screen = program->capture();
  ASSERT_FALSE(screen.has_value()) << *screen;
  EXPECT_EQ(screen.error().kind, FailureKind::missing) << screen.error().diagnostic;
}

// tmux 3.8 prints no process id for these panes, and the command they were
// started with is what tells them from the program.
TEST_F(ProgramRun, AReplacementWithNoProcessIdIsNotReadAsTheProgram) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const bool newest = running(server) >= libtmux::Version{.major = 3, .minor = 8};

  const auto refuses = [&server](Program& program) {
    const auto status = program.status();
    ASSERT_FALSE(status.has_value()) << "another process was read as this program";
    EXPECT_EQ(status.error().kind, FailureKind::missing) << status.error().diagnostic;
    const auto screen = program.capture();
    ASSERT_FALSE(screen.has_value()) << *screen;
    EXPECT_EQ(screen.error().kind, FailureKind::missing) << screen.error().diagnostic;
    expect_missing(program.terminate(ProgramSignal::kill));
    expect_left_by_close(server, program);
  };
  const auto in_the_pane_of = [&server](const Program& program,
                                        std::vector<std::string> words) {
    std::vector<std::string> command{"respawn-pane", "-k", "-t",
                                     program.pane().id().str(), "--"};
    command.insert(command.end(), words.begin(), words.end());
    const auto respawned = server.run(command);
    EXPECT_TRUE(respawned.has_value()) << respawned.error().diagnostic;
  };

  {
    SCOPED_TRACE("it has ended");
    auto program = server.run_program({"sleep", "600"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    in_the_pane_of(*program, {"sh", "-c", "exit 9"});
    std::string ended_with;
    const auto give_up = std::chrono::steady_clock::now() + kPatience;
    while (ended_with != "9" && std::chrono::steady_clock::now() < give_up) {
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
      ended_with = program->pane().expand("#{pane_dead_status}").value_or("");
    }
    ASSERT_EQ(ended_with, "9");
    refuses(*program);
  }
  {
    SCOPED_TRACE("it closed its terminal");
    auto program = server.run_program({"sleep", "600"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const auto ready = directory.path() / "ready";
    const auto process = directory.path() / "process";
    in_the_pane_of(*program, {"sh", "-c", "echo $$ >\"$1\"; " + std::string{kDetached},
                              ready.string(), process.string()});
    const auto give_up = std::chrono::steady_clock::now() + kPatience;
    while (!std::filesystem::exists(ready) ||
           (newest && program->pane().expand("#{pane_pid}").value_or("?") != "")) {
      ASSERT_LT(std::chrono::steady_clock::now(), give_up);
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
    const auto theirs = static_cast<pid_t>(std::stol(slurp(process)));
    refuses(*program);
    EXPECT_EQ(::kill(theirs, 0), 0)
        << "the process somebody else started was signalled";
    EXPECT_EQ(::kill(theirs, SIGKILL), 0);
  }
}

// 3.8 still says how the program ended, which was by losing its terminal. Later
// releases lose that, and name no terminal for the pane.
TEST_F(ProgramRun, AnEmptiedPaneReportsTheProgramsOwnEndOrNone) {
  const Server server = connected();
  if (running(server) < libtmux::Version{.major = 3, .minor = 8}) {
    GTEST_SKIP() << "tmux cannot empty a pane before 3.8";
  }
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const std::string pane = program->pane().id().str();
  ASSERT_TRUE(server.run({"respawn-pane", "-k", "-E", "-t", pane}).has_value());
  if (running(server) >= kSaysEmptied) {
    const auto waited = program->wait({.timeout = kPatience});
    ASSERT_FALSE(waited.has_value()) << "an empty pane was read as the program";
    EXPECT_EQ(waited.error().kind, FailureKind::missing) << waited.error().diagnostic;
    expect_missing(program->terminate());
    expect_left_by_close(server, *program);
    return;
  }
  const ProgramStatus status = ended(*program);
  EXPECT_EQ(status.state, ProgramState::signalled);
  EXPECT_EQ(status.signal, SIGHUP);
  EXPECT_TRUE(program->terminate().has_value());
}

// As a release after 3.8 describes a pane somebody emptied, on any release.
TEST_F(ProgramRun, APaneThatNamesNoTerminalNoLongerHoldsTheProgram) {
  const Server real = connected();
  bool emptied = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&emptied](const CommandRequest& command,
                          const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!emptied || !names(command, "#{pane_tty}")) {
                   return std::nullopt;
                 }
                 return forward.run(
                     rewritten(command, "#{pane_tty}", [](std::string format) {
                       return replaced_in(std::move(format), "#{pane_tty}", "");
                     }));
               }),
           running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const auto before = program->status();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  emptied = true;
  const auto waited = program->wait({.timeout = std::chrono::seconds{2}});
  ASSERT_FALSE(waited.has_value()) << "an empty pane was read as the program";
  EXPECT_EQ(waited.error().kind, FailureKind::missing) << waited.error().diagnostic;
  const auto screen = program->capture();
  ASSERT_FALSE(screen.has_value()) << *screen;
  EXPECT_EQ(screen.error().kind, FailureKind::missing) << screen.error().diagnostic;
  expect_left_by_close(server, *program);
}

TEST_F(ProgramRun, AProgramThatEndsAtOnceIsStillObserved) {
  const Server server = connected();
  for (int attempt = 0; attempt < 5; ++attempt) {
    SCOPED_TRACE(attempt);
    auto program = server.run_program({"sh", "-c", "exit 3"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    // Long over by the first read, which is one read and not a wait.
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    const auto status = program->status();
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    EXPECT_EQ(status->state, ProgramState::exited);
    EXPECT_EQ(status->exit_status, 3);
  }
}

TEST_F(ProgramRun, ClosingRemovesThePaneAndLeavesOtherSessionsAlone) {
  const Server server = connected();
  const std::string sessions_before = sessions_of(server);
  const std::string panes_before = panes_of(server);

  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const libtmux::Pane pane = program->pane();
  ASSERT_TRUE(server.pane(pane.id()).has_value());
  EXPECT_NE(sessions_of(server), sessions_before) << "the program has its own session";
  EXPECT_TRUE(program->open());

  const auto closed = program->close();
  ASSERT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());

  const auto gone = server.pane(pane.id());
  ASSERT_FALSE(gone.has_value());
  EXPECT_EQ(gone.error().kind, FailureKind::missing);
  EXPECT_TRUE(server.session(fixture().session_name()).has_value());
  EXPECT_EQ(sessions_of(server), sessions_before);
  EXPECT_EQ(panes_of(server), panes_before);
  EXPECT_TRUE(process_is_gone(pane.pid())) << pane.pid();

  // Closing twice does nothing, and reading a closed program says why.
  EXPECT_TRUE(program->close().has_value());
  const auto status = program->status();
  ASSERT_FALSE(status.has_value());
  EXPECT_EQ(status.error().kind, FailureKind::missing);
}

// The pane was made for the program, and what runs in it now was not.
TEST_F(ProgramRun, AProcessSomebodyElseStartedInThePaneOutlivesTheOwner) {
  const Server server = connected();
  const auto taken_over = [&server](const Program& program) {
    const auto respawned =
        server.run({"respawn-pane", "-k", "-t", program.pane().id().str(), "--", "sh",
                    "-c", std::string{kAnswering}});
    EXPECT_TRUE(respawned.has_value()) << respawned.error().diagnostic;
  };
  const auto expect_untouched = [&server](const libtmux::PaneId& id) {
    const auto pane = server.pane(id);
    ASSERT_TRUE(pane.has_value()) << "their pane was removed";
    EXPECT_TRUE(answers(*pane)) << "their process was ended";
  };

  auto closed = server.run_program({"sleep", "600"});
  ASSERT_TRUE(closed.has_value()) << closed.error().diagnostic;
  taken_over(*closed);
  expect_left_by_close(server, *closed);
  expect_untouched(closed->pane().id());

  // The same command line again is another process all the same.
  auto repeated = server.run_program({"sleep", "600"});
  ASSERT_TRUE(repeated.has_value()) << repeated.error().diagnostic;
  const auto respawned =
      server.run({"respawn-pane", "-k", "-t", repeated->pane().id().str()});
  ASSERT_TRUE(respawned.has_value()) << respawned.error().diagnostic;
  expect_left_by_close(server, *repeated);

  std::optional<libtmux::PaneId> dropped;
  {
    const auto program = server.run_program({"sleep", "600"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    taken_over(*program);
    dropped = program->pane().id();
  }
  expect_untouched(*dropped);

  auto owner = server.run_program({"sleep", "600"});
  ASSERT_TRUE(owner.has_value()) << owner.error().diagnostic;
  const libtmux::PaneId first = owner->pane().id();
  taken_over(*owner);
  auto next = server.run_program({"sleep", "600"});
  ASSERT_TRUE(next.has_value()) << next.error().diagnostic;
  *owner = std::move(*next);
  expect_untouched(first);
}

// tmux shows less of these two, and the pane is still the program's.
TEST_F(ProgramRun, ClosingRemovesAProgramThatClosedItsTerminalOrEnded) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());

  auto detached = without_a_terminal(server, directory.path() / "ready");
  ASSERT_TRUE(detached.has_value()) << detached.error().diagnostic;
  const auto process = static_cast<pid_t>(detached->pane().pid());
  const auto closed = detached->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(server.pane(detached->pane().id()).has_value());
  // It ignores the hangup, and this case started it.
  EXPECT_EQ(::kill(process, SIGKILL), 0);

  auto finished = server.run_program({"sh", "-c", "exit 3"});
  ASSERT_TRUE(finished.has_value()) << finished.error().diagnostic;
  ASSERT_EQ(ended(*finished).exit_status, 3);
  const auto removed = finished->close();
  EXPECT_TRUE(removed.has_value()) << removed.error().diagnostic;
  EXPECT_FALSE(server.pane(finished->pane().id()).has_value());
}

// Removing a pane hangs up its terminal and sends nothing else.
TEST_F(ProgramRun, AProgramThatHandlesHangupOutlivesItsPane) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto hung_up = directory.path() / "hung-up";

  auto program = server.run_program(
      {"sh", "-c",
       // Ends by itself, so a case that fails early leaves nothing running.
       "trap 'echo carried-on >\"$0\"' HUP; echo ready; "
       "i=0; while [ $i -lt 600 ]; do sleep 0.1; i=$((i + 1)); done",
       hung_up.string()});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "ready"));
  const libtmux::Pane pane = program->pane();
  const auto survivor = static_cast<pid_t>(pane.pid());

  ASSERT_TRUE(program->close().has_value());
  EXPECT_FALSE(server.pane(pane.id()).has_value());
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (!std::filesystem::exists(hung_up) || slurp(hung_up).empty()) {
    ASSERT_LT(std::chrono::steady_clock::now(), give_up) << "no hangup reached it";
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  EXPECT_EQ(slurp(hung_up), "carried-on\n");
  EXPECT_EQ(::kill(survivor, 0), 0) << "the program ended with its pane";

  // This case started it, so this case ends it.
  EXPECT_EQ(::kill(survivor, SIGKILL), 0);
  EXPECT_TRUE(process_is_gone(survivor));
}

TEST_F(ProgramRun, TheOwnerClosesItAndAMoveHandsItOn) {
  const Server server = connected();
  const std::string panes_before = panes_of(server);

  std::optional<libtmux::PaneId> first;
  std::optional<libtmux::PaneId> second;
  {
    auto started = server.run_program({"sleep", "600"});
    ASSERT_TRUE(started.has_value()) << started.error().diagnostic;
    first = started->pane().id();
    Program owner = std::move(*started);
    EXPECT_FALSE(started->open());
    EXPECT_TRUE(owner.open());
    // The moved-from value going away takes nothing with it.
    started = libtmux::unexpected(CommandFailure{});
    ASSERT_TRUE(server.pane(*first).has_value());

    auto other = server.run_program({"sleep", "600"});
    ASSERT_TRUE(other.has_value()) << other.error().diagnostic;
    second = other->pane().id();
    // Assigning closes what the target owned and takes over the source's.
    owner = std::move(*other);
    EXPECT_FALSE(server.pane(*first).has_value());
    ASSERT_TRUE(server.pane(*second).has_value());
    EXPECT_EQ(owner.pane().id(), *second);
    Program& itself = owner;
    owner = std::move(itself);
    EXPECT_TRUE(owner.open());
    EXPECT_TRUE(server.pane(*second).has_value());
  }
  EXPECT_FALSE(server.pane(*second).has_value());
  EXPECT_EQ(panes_of(server), panes_before);
}

// A moved-from owner still names the pane, so its signal would land on the
// program the new owner holds.
TEST_F(ProgramRun, AClosedOrMovedFromOwnerSignalsNothing) {
  const Server real = connected();
  const auto executor = std::make_shared<Forwarding>(real);
  const Server server = over(executor, running(real));
  auto started = server.run_program({"sh", "-c", std::string{kAnswering}});
  ASSERT_TRUE(started.has_value()) << started.error().diagnostic;
  Program owner = std::move(*started);
  ASSERT_FALSE(started->open());

  const int before = executor->calls;
  expect_missing(started->terminate());
  expect_missing(started->terminate(ProgramSignal::kill));
  EXPECT_EQ(executor->calls, before) << "a moved-from owner asked tmux to signal";
  EXPECT_TRUE(answers(owner.pane())) << "the new owner's program was signalled";

  ASSERT_TRUE(owner.close().has_value());
  const int closed = executor->calls;
  expect_missing(owner.terminate());
  expect_missing(owner.terminate(ProgramSignal::kill));
  EXPECT_EQ(executor->calls, closed) << "a closed owner asked tmux to signal";
}

TEST_F(ProgramRun, ArgumentsReachTheProgramUnchanged) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto seen = directory.path() / "seen";

  const std::vector<std::string> arguments{
      "a b", "$HOME", "",   "x;", ";",    "y\\;", "\\", "it's", "\"q\"", "#{pane_id}",
      "#H",  "-t",    "--", "*",  "a\tb", "{",    "}",  "~",    "`id`",  "$(id)"};
  std::vector<std::string> argv{"sh", "-c", "printf '<%s>\\n' \"$@\" >\"$0\"",
                                seen.string()};
  argv.insert(argv.end(), arguments.begin(), arguments.end());
  auto program = server.run_program(argv);
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const ProgramStatus status = ended(*program);
  ASSERT_EQ(status.exit_status, 0);

  std::string wanted;
  for (const std::string& argument : arguments) {
    wanted += "<" + argument + ">\n";
  }
  EXPECT_EQ(slurp(seen), wanted);
}

// The program is handed bytes. What tmux captures is its screen, which is UTF-8.
TEST_F(ProgramRun, BytesThatAreNotAsciiReachTheProgramAndComeBackAsUtf8) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto seen = directory.path() / "seen";

  const std::string wide{"\xe6\x97\xa5\xe6\x9c\xac"};
  const std::string combining{"e\xcc\x81"};
  const std::string invalid{"a\xff"
                            "b"};
  auto program = server.run_program(
      {"sh", "-c", "printf '<%s>\\n' \"$@\" | tee \"$0\"; echo done; read hold",
       seen.string(), wide, combining, invalid});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "done"));

  EXPECT_EQ(slurp(seen), "<" + wide + ">\n<" + combining + ">\n<" + invalid + ">\n");
  const auto screen = program->capture();
  ASSERT_TRUE(screen.has_value()) << screen.error().diagnostic;
  EXPECT_TRUE(screen->starts_with("<" + wide + ">\n<" + combining +
                                  ">\n<a\xef\xbf\xbd"
                                  "b>\ndone\n"))
      << *screen;
}

TEST_F(ProgramRun, AnExecutableNamedLikeAFlagIsNotReadAsOne) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  script(directory.path() / "-k", "exit 9");

  // tmux looks the name up on its client's PATH, which is this process's.
  const char* const path = std::getenv("PATH");
  const libtmux::test::EnvironmentGuard found{
      "PATH", directory.path().string() + ":" + (path != nullptr ? path : "/usr/bin")};
  auto program = server.run_program({"-k", "argument"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 9);
  auto lone = server.run_program({"-k"});
  ASSERT_TRUE(lone.has_value()) << lone.error().diagnostic;
  EXPECT_EQ(ended(*lone).exit_status, 9);
}

TEST_F(ProgramRun, AProgramWithNoArgumentsIsNotReadByAShell) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  // A path a shell would split, expand and end a command in.
  const auto lone = script(directory.path() / "two words" / "$HOME;exit 4", "exit 7");

  auto program = server.run_program({lone.string()});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 7);

  auto plain = server.run_program({"true"});
  ASSERT_TRUE(plain.has_value()) << plain.error().diagnostic;
  EXPECT_EQ(ended(*plain).exit_status, 0);
}

// What starts a lone word must not read the program's environment, drop a name
// from it, or write to its terminal.
TEST_F(ProgramRun, AProgramWithNoArgumentsKeepsItsEnvironmentAndItsScreen) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  if (std::filesystem::exists("/bin/bash")) {
    // A `sh` that reports what it does when the environment says so.
    std::filesystem::create_symlink("/bin/bash", directory.path() / "sh");
  }
  const char* const path = std::getenv("PATH");
  const libtmux::test::EnvironmentGuard found{
      "PATH", directory.path().string() + ":" + (path != nullptr ? path : "/usr/bin")};

  auto echo = server.run_program(ProgramOptions{
      .argv = {"cat"},
      .environment = {{"SHELLOPTS", "xtrace"}, {"LC_ALL", "xx_XX.UTF-8"}}});
  ASSERT_TRUE(echo.has_value()) << echo.error().diagnostic;
  ASSERT_TRUE(echo->pane().send_text("typed").has_value());
  ASSERT_TRUE(echo->pane().send_key("Enter").has_value());
  EXPECT_TRUE(shows(*echo, "typed\ntyped\n"));
  const auto screen = echo->capture();
  ASSERT_TRUE(screen.has_value()) << screen.error().diagnostic;
  EXPECT_TRUE(screen->starts_with("typed\ntyped\n")) << *screen;

  // `env` ends at once, which can lose its output, so it is given a few turns.
  bool kept = false;
  for (int attempt = 0; attempt < 10 && !kept; ++attempt) {
    auto listed = server.run_program(
        ProgramOptions{.argv = {"env"}, .environment = {{"my.key", "kept"}}});
    ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
    EXPECT_EQ(ended(*listed).exit_status, 0);
    const auto variables = listed->capture({.whole_history = true});
    ASSERT_TRUE(variables.has_value()) << variables.error().diagnostic;
    kept = variables->find("my.key=kept\n") != std::string::npos;
  }
  EXPECT_TRUE(kept) << "a variable was dropped on the way to the program";
}

TEST_F(ProgramRun, TheDirectoryEnvironmentAndSizeReachTheProgram) {
  const Server server = connected();
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto start = directory.path() / "start #{here}";
  std::filesystem::create_directories(start);
  const auto seen = directory.path() / "seen";

  auto program = server.run_program(ProgramOptions{
      .argv = {"sh", "-c",
               "{ pwd -P; printf '%s\\n' \"$LIBTMUX_PROBE\"; stty size; } >\"$0\"",
               seen.string()},
      .start_directory = start.string(),
      .environment = {{"LIBTMUX_PROBE", "a b $c ; #{d}"}},
      .width = 101,
      .height = 31});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_EQ(ended(*program).exit_status, 0);
  EXPECT_EQ(slurp(seen),
            std::filesystem::canonical(start).string() + "\na b $c ; #{d}\n31 101\n");
  EXPECT_EQ(program->pane().width(), 101);
  EXPECT_EQ(program->pane().height(), 31);
}

TEST_F(ProgramRun, ASideLeftAbsentTakesTmuxDefaultSize) {
  const Server server = connected();
  ASSERT_TRUE(server.run({"set-option", "-g", "default-size", "90x20"}).has_value());

  auto plain = server.run_program({"sleep", "600"});
  ASSERT_TRUE(plain.has_value()) << plain.error().diagnostic;
  EXPECT_EQ(plain->pane().width(), 90);
  EXPECT_EQ(plain->pane().height(), 20);

  auto wide =
      server.run_program(ProgramOptions{.argv = {"sleep", "600"}, .width = 101});
  ASSERT_TRUE(wide.has_value()) << wide.error().diagnostic;
  EXPECT_EQ(wide->pane().width(), 101);
  EXPECT_EQ(wide->pane().height(), 20);
}

TEST_F(ProgramRun, InputReachesItAndItsScreenOutlivesIt) {
  const Server server = connected();

  auto program = server.run_program(
      {"sh", "-c", "echo ready; read line; echo \"got:$line\"; read hold"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "ready"));
  const libtmux::Pane pane = program->pane();
  ASSERT_TRUE(pane.send_text("hello").has_value());
  ASSERT_TRUE(pane.send_key("Enter").has_value());
  ASSERT_TRUE(shows(*program, "got:hello"));

  // A screen that does not fit the caller's limit is refused, not shortened.
  const auto bounded = program->capture({.output_limit = 4U});
  ASSERT_FALSE(bounded.has_value());
  EXPECT_EQ(bounded.error().kind, FailureKind::truncated) << bounded.error().diagnostic;

  ASSERT_TRUE(pane.send_key("Enter").has_value());
  ASSERT_EQ(ended(*program).exit_status, 0);
  const auto screen = program->capture();
  ASSERT_TRUE(screen.has_value()) << screen.error().diagnostic;
  EXPECT_NE(screen->find("ready\n"), std::string::npos) << *screen;
  EXPECT_NE(screen->find("got:hello\n"), std::string::npos) << *screen;
  // The last screen is the program's own, without a line from tmux on it.
  EXPECT_EQ(screen->find("Pane is dead"), std::string::npos) << *screen;
}

TEST_F(ProgramRun, AWaitThatRunsOutLeavesTheProgramRunning) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;

  const auto started = std::chrono::steady_clock::now();
  const auto waited = program->wait({.timeout = std::chrono::milliseconds{150}});
  const auto elapsed = std::chrono::steady_clock::now() - started;
  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
  EXPECT_EQ(waited->state, ProgramState::running);
  EXPECT_GE(elapsed, std::chrono::milliseconds{150});
  EXPECT_LT(elapsed, kPatience);

  const auto still = program->status();
  ASSERT_TRUE(still.has_value()) << still.error().diagnostic;
  EXPECT_EQ(still->state, ProgramState::running);
}

TEST_F(ProgramRun, ACancelledWaitIsAFailureAndLeavesTheProgramRunning) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;

  libtmux::CancellationSource source;
  std::thread canceller{[&source] {
    std::this_thread::sleep_for(std::chrono::milliseconds{150});
    source.request_stop();
  }};
  // The deadline is the control: without the token this would answer
  // `running` once it passed, not fail.
  const auto waited =
      program->wait({.timeout = std::chrono::seconds{5}, .cancel = source.token()});
  canceller.join();
  ASSERT_FALSE(waited.has_value());
  EXPECT_EQ(waited.error().kind, FailureKind::cancelled);

  const auto still = program->status();
  ASSERT_TRUE(still.has_value()) << still.error().diagnostic;
  EXPECT_EQ(still->state, ProgramState::running);
}

TEST_F(ProgramRun, OneThreadWaitsWhileAnotherSignals) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;

  ProgramStatus seen;
  std::thread waiting{[&program, &seen] { seen = ended(*program); }};
  const auto still = program->status();
  const auto screen = program->capture();
  const auto asked = program->terminate();
  waiting.join();
  EXPECT_TRUE(still.has_value()) << still.error().diagnostic;
  EXPECT_TRUE(screen.has_value()) << screen.error().diagnostic;
  EXPECT_TRUE(asked.has_value()) << asked.error().diagnostic;
  EXPECT_EQ(seen.signal, SIGTERM);
}

TEST_F(ProgramRun, APaneSomebodyElseRemovedIsMissingAndCountsAsClosed) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(server.run({"kill-pane", "-t", program->pane().id().str()}).has_value());

  const auto status = program->status();
  ASSERT_FALSE(status.has_value());
  EXPECT_EQ(status.error().kind, FailureKind::missing);
  // A wait reports it rather than watching for a program that cannot end.
  const auto waited = program->wait({.timeout = kPatience});
  ASSERT_FALSE(waited.has_value());
  EXPECT_EQ(waited.error().kind, FailureKind::missing);
  expect_missing(program->terminate());

  EXPECT_TRUE(program->open());
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
}

// With a client attached tmux has a pane to fall back on when the one it is
// asked about has gone, and that pane is not the program's to read or remove.
TEST_F(ProgramRun, AGonePaneIsNotReadAsTheOneAnAttachedClientWatches) {
  const Server server = connected();
  const auto bystander = server.new_session(libtmux::NewSessionOptions{
      .name = "bystander", .shell_command = "sh -c '" + std::string{kAnswering} + "'"});
  ASSERT_TRUE(bystander.has_value()) << bystander.error().diagnostic;
  const auto watched = bystander->active_pane();
  ASSERT_TRUE(watched.has_value()) << watched.error().diagnostic;
  const AttachedClient client{server, fixture().socket_path(), "bystander"};
  ASSERT_TRUE(client.attached());

  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const std::string gone = program->pane().id().str();
  ASSERT_TRUE(server.run({"kill-pane", "-t", gone}).has_value());

  const auto status = program->status();
  ASSERT_FALSE(status.has_value()) << "the watched pane was read as the program";
  EXPECT_EQ(status.error().kind, FailureKind::missing) << status.error().diagnostic;
  const auto waited = program->wait({.timeout = std::chrono::seconds{2}});
  ASSERT_FALSE(waited.has_value()) << "the watched pane was waited for";
  EXPECT_EQ(waited.error().kind, FailureKind::missing) << waited.error().diagnostic;
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
  EXPECT_TRUE(answers(*watched)) << "closing removed the pane the client was watching";
}

TEST_F(ProgramRun, AFailedCloseKeepsThePaneOwned) {
  const Server real = connected();
  bool refuse_kill = true;
  bool refuse_all = false;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&refuse_kill, &refuse_all](const CommandRequest& command,
                                  const Server&) -> std::optional<Forwarding::Answer> {
        if (refuse_all || (refuse_kill && names(command, "kill-pane"))) {
          return libtmux::unexpected(
              CommandFailure{.kind = FailureKind::timeout,
                             .delivery = DeliveryStatus::indeterminate,
                             .exit_code = 0,
                             .diagnostic = "no answer"});
        }
        return std::nullopt;
      });
  const Server server = over(executor, running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const libtmux::PaneId pane = program->pane().id();

  const auto failed = program->close();
  ASSERT_FALSE(failed.has_value());
  EXPECT_EQ(failed.error().kind, FailureKind::timeout);
  EXPECT_TRUE(program->open()) << "the pane is still there, so it is still owned";
  ASSERT_TRUE(real.pane(pane).has_value());

  // Asked whether the pane is there, tmux does not answer that either.
  refuse_all = true;
  const auto unanswered = program->close();
  ASSERT_FALSE(unanswered.has_value()) << "no answer was read as no pane";
  EXPECT_TRUE(program->open());
  ASSERT_TRUE(real.pane(pane).has_value());

  refuse_all = false;
  refuse_kill = false;
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
  EXPECT_FALSE(real.pane(pane).has_value());
}

// A comparison tmux ran out of time for does not say the pane was taken over.
TEST_F(ProgramRun, ACloseTmuxCutShortIsAskedAgain) {
  const Server real = connected();
  int cuts = 0;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&cuts](const CommandRequest& command,
                       const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (cuts == 0 || !names(command, "kill-pane")) {
                   return std::nullopt;
                 }
                 --cuts;
                 return forward.run(rewritten(
                     command, "#{pane_id}", [](const auto&) { return std::string{}; }));
               }),
           running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const libtmux::PaneId pane = program->pane().id();

  cuts = 1 << 20;
  const auto failed = program->close();
  ASSERT_FALSE(failed.has_value()) << "the pane was given up, and the program is in it";
  EXPECT_TRUE(program->open());
  ASSERT_TRUE(real.pane(pane).has_value());

  cuts = 2;
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
  EXPECT_FALSE(real.pane(pane).has_value());
}

// Ends a server that a case started for itself, also if the case gives up.
class EndsServer {
public:
  explicit EndsServer(const Server& server) : server_{server} {}
  ~EndsServer() {
    const auto ended = server_.run({"kill-server"});
    static_cast<void>(ended);
  }
  EndsServer(const EndsServer&) = delete;
  EndsServer& operator=(const EndsServer&) = delete;
  EndsServer(EndsServer&&) = delete;
  EndsServer& operator=(EndsServer&&) = delete;

private:
  const Server& server_;
};

TEST_F(ProgramRun, AServerThatEndedLeavesNothingToClose) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const std::string pane = program->pane().id().str();
  ASSERT_TRUE(server.run({"kill-server"}).has_value());
  ASSERT_TRUE(process_is_gone(program->pane().pid()));
  EXPECT_FALSE(program->status().has_value());
  EXPECT_FALSE(program->terminate().has_value());
  EXPECT_TRUE(program->open());

  // Another server on the socket, with a pane that has the program's id.
  const auto next =
      Server::startable_at_socket_path(fixture().socket_path().string(), "/dev/null");
  ASSERT_TRUE(next.has_value());
  const EndsServer cleanup{*next};
  std::string panes;
  while (panes.find(" " + pane + "\n") == std::string::npos) {
    const auto made = next->run({"new-session", "-d", "sleep", "600"});
    ASSERT_TRUE(made.has_value()) << made.error().diagnostic;
    panes = panes_of(*next);
  }

  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
  EXPECT_EQ(panes_of(*next), panes) << "a pane of another server was removed";
}

// A transport that reaches tmux by path reaches whichever server is there.
TEST_F(ProgramRun, APaneOfAnotherServerIsNotTakenForTheProgram) {
  const Server real = connected();
  auto second = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(second.has_value()) << second.error();
  const Server other = connect(*second);
  bool switched = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&switched, &other](const CommandRequest& command,
                                   const Server&) -> std::optional<Forwarding::Answer> {
                 return switched ? std::optional{other.run(command)} : std::nullopt;
               }),
           running(real));
  // Of the same command, and 3.8 names no process for one that has ended: only
  // the server tells the two apart then. Each call finds out by itself, because
  // an owner remembers what an earlier one saw.
  for (const auto& [command, first] :
       {std::pair<std::string, std::string>{"exec sleep 600", "status"},
        std::pair<std::string, std::string>{"exec sleep 600", "terminate"},
        std::pair<std::string, std::string>{"exec sleep 600", "close"},
        std::pair<std::string, std::string>{"exit 3", "status"},
        std::pair<std::string, std::string>{"exit 3", "terminate"},
        std::pair<std::string, std::string>{"exit 3", "close"}}) {
    SCOPED_TRACE(command + ", first " + first);
    switched = false;
    auto program = server.run_program({"sh", "-c", command});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    auto theirs = other.run_program({"sh", "-c", command});
    ASSERT_TRUE(theirs.has_value()) << theirs.error().diagnostic;
    ASSERT_EQ(program->pane().id(), theirs->pane().id());
    const ProgramStatus before = command == "exit 3" ? ended(*theirs) : ProgramStatus{};
    const std::string pane = theirs->pane().id().str();
    const auto recorded = [&pane](const Server& on) {
      std::string value =
          on.run({"display-message", "-p", "-t", pane, "#{@libtmux-program}"})
              .value_or("");
      return value.substr(0, value.find('\n'));
    };
    const auto record = [&pane, &other](const std::string& value) {
      const auto set =
          other.run({"set-option", "-p", "-t", pane, "@libtmux-program", value});
      EXPECT_TRUE(set.has_value()) << set.error().diagnostic;
    };
    const std::string own = recorded(other);
    // As if both had started under one process id.
    record(recorded(real));

    switched = true;
    if (first == "status") {
      const auto status = program->status();
      ASSERT_FALSE(status.has_value());
      EXPECT_EQ(status.error().kind, FailureKind::missing) << status.error().diagnostic;
    } else if (first == "terminate") {
      expect_missing(program->terminate(ProgramSignal::kill));
    }
    const auto closed = program->close();
    EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
    EXPECT_FALSE(program->open());
    record(own);
    const auto untouched = theirs->status();
    ASSERT_TRUE(untouched.has_value()) << untouched.error().diagnostic;
    EXPECT_EQ(*untouched, before);

    EXPECT_TRUE(real.run({"kill-pane", "-t", program->pane().id().str()}).has_value());
  }
}

TEST_F(ProgramRun, AProgramTmuxCannotStartLeavesNoPaneBehind) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  bool refuse_kill = false;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&refuse_kill](const CommandRequest& command,
                     const Server&) -> std::optional<Forwarding::Answer> {
        if (names(command, "respawn-pane") ||
            (refuse_kill && names(command, "kill-pane"))) {
          return libtmux::unexpected(
              CommandFailure{.kind = FailureKind::refused,
                             .delivery = DeliveryStatus::replied,
                             .exit_code = 1,
                             .diagnostic = "respawn pane failed"});
        }
        return std::nullopt;
      });
  const Server server = over(executor, running(real));

  const auto refused = server.run_program({"sleep", "600"});
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, FailureKind::refused);
  EXPECT_EQ(refused.error().diagnostic, "respawn pane failed");
  EXPECT_EQ(panes_of(real), panes_before) << "the pane made for it was removed";

  // A pane that could not be removed is named, so that it can be found.
  refuse_kill = true;
  const auto stranded = server.run_program({"sleep", "600"});
  ASSERT_FALSE(stranded.has_value());
  const std::string after = panes_of(real);
  ASSERT_NE(after, panes_before);
  const auto listed = real.panes();
  ASSERT_TRUE(listed.has_value());
  bool named = false;
  for (const libtmux::Pane& pane : *listed) {
    if (panes_before.find(pane.id().str() + "\n") == std::string::npos) {
      named = stranded.error().diagnostic.find(
                  "the pane made for it, " + pane.id().str() +
                  ", could not be removed") != std::string::npos;
      EXPECT_TRUE(pane.kill().has_value());
    }
  }
  EXPECT_TRUE(named) << stranded.error().diagnostic;
}

#if defined(__linux__)
// The pane then holds neither the placeholder nor the program, and no process.
TEST_F(ProgramRun, AProgramTmuxCannotForkLeavesNoPaneBehind) {
  if (::geteuid() == 0) {
    GTEST_SKIP() << "the process limit does not hold for root";
  }
  const Server server = connected();
  const std::string panes_before = panes_of(server);
  const auto said = server.run({"display-message", "-p", "#{pid}"});
  ASSERT_TRUE(said.has_value()) << said.error().diagnostic;
  const auto process = static_cast<pid_t>(std::stol(*said));
  rlimit before{};
  ASSERT_EQ(::prlimit(process, RLIMIT_NPROC, nullptr, &before), 0);
  // The start makes its pane first, and then tmux is out of processes.
  const rlimit none{.rlim_cur = 1, .rlim_max = before.rlim_max};
  const Server limited =
      over(std::make_shared<Forwarding>(
               server,
               [process, &none](const CommandRequest& command,
                                const Server&) -> std::optional<Forwarding::Answer> {
                 if (names(command, "respawn-pane")) {
                   EXPECT_EQ(::prlimit(process, RLIMIT_NPROC, &none, nullptr), 0);
                 }
                 return std::nullopt;
               }),
           running(server));
  ASSERT_TRUE(
      server.run({"set-hook", "-g", "command-error", "display-message -p '#{pane_id}'"})
          .has_value());
  const auto refused = limited.run_program({"sleep", "600"});
  ASSERT_EQ(::prlimit(process, RLIMIT_NPROC, &before, nullptr), 0);
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, FailureKind::refused);
  EXPECT_NE(refused.error().diagnostic.find("fork failed"), std::string::npos)
      << refused.error().diagnostic;
  EXPECT_EQ(panes_of(server), panes_before) << refused.error().diagnostic;
}
#endif

// From 3.7 tmux gives up on a format after 100 ms: it prints the values it has
// and exits 0. This keeps `values` of them in the record that opens `kind`, in
// the next `answers` answers that hold one, and leaves the other lines alone.
struct Cut {
  std::string_view kind{"-state"};
  std::size_t values{};
  int answers{};

  [[nodiscard]] std::optional<Forwarding::Answer>
  operator()(const CommandRequest& command, const Server& forward) {
    if (answers == 0 || !names(command, "display-message") ||
        !names(command, std::string{kind} + std::string{libtmux::kFormatSeparator})) {
      return std::nullopt;
    }
    --answers;
    auto answer = forward.run(command);
    // What tmux printed is in the diagnostic when a user's hook failed.
    std::string& printed = answer.has_value() ? *answer : answer.error().diagnostic;
    const std::size_t opening =
        printed.find(std::string{kind} + std::string{libtmux::kFormatSeparator});
    if (opening == std::string::npos) {
      ADD_FAILURE() << "no record to cut in " << printed;
      return answer;
    }
    std::size_t end = values == 0 ? printed.rfind('\n', opening) + 1U : opening;
    for (std::size_t value = 0; value < values; ++value) {
      end = printed.find(libtmux::kFormatSeparator, end) +
            libtmux::kFormatSeparator.size();
    }
    printed.erase(end, printed.find('\n', end) - end);
    return answer;
  }
};

constexpr int kAlways{1 << 20};

void expect_cut_short(const CommandFailure& failure) {
  EXPECT_EQ(failure.kind, FailureKind::timeout) << failure.diagnostic;
  EXPECT_EQ(failure.delivery, DeliveryStatus::replied) << failure.diagnostic;
}

// What a start keeps in its pane's option behind its mark, in the step that
// starts the program.
constexpr std::string_view kRecorded{"#{p10:pane_pid}#{pane_start_command}"};

TEST_F(ProgramRun, AStartTmuxCutShortIsAskedAgainAndLeavesNoPaneBehind) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  Cut cut;
  std::string forgotten;
  std::string nameless;
  const Server server = over(
      std::make_shared<Forwarding>(
          real,
          [&cut, &forgotten,
           &nameless](const CommandRequest& command,
                      const Server& forward) -> std::optional<Forwarding::Answer> {
            if (!nameless.empty() && names(command, nameless)) {
              // tmux expands the name of an option, and gave up on this one.
              const std::string name = std::exchange(nameless, {});
              return forward.run(rewritten(command, name, [&name](const auto& value) {
                return value == name ? std::string{} : value;
              }));
            }
            if (!forgotten.empty() && names(command, "respawn-pane")) {
              // tmux gave up on the format this option is set from.
              const std::string kept = std::exchange(forgotten, {});
              return forward.run(
                  rewritten(command, kRecorded, [&kept](const auto& value) {
                    return replaced_in(value, kRecorded, kept);
                  }));
            }
            return cut(command, forward);
          }),
      running(real));

  // Of a program that runs on, and of one that is over before tmux is asked
  // again and has no process id any more on 3.8.
  // The last round of each cuts nothing but the record's end.
  const std::size_t pane_values = libtmux::Pane::kFields.size() + 2U;
  for (const auto& [kind, count] :
       {std::pair<std::string_view, std::size_t>{"-pane", pane_values},
        std::pair<std::string_view, std::size_t>{"-state", 14U}}) {
    for (std::size_t values = 0; values < count; ++values) {
      for (const std::string command : {"exec sleep 600", "exit 7"}) {
        SCOPED_TRACE(std::string{kind} + " " + std::to_string(values) + " " + command);
        cut = {.kind = kind, .values = values, .answers = 1};
        auto program = server.run_program({"sh", "-c", command});
        ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
        EXPECT_EQ(cut.answers, 0);
        EXPECT_EQ(program->pane().left(), 0);
        EXPECT_EQ(program->pane().top(), 0);
        EXPECT_GT(program->pane().pid(), 1);
        if (command == "exit 7") {
          EXPECT_EQ(ended(*program).exit_status, 7);
        } else {
          EXPECT_EQ(::kill(static_cast<pid_t>(program->pane().pid()), 0), 0);
          const auto status = program->status();
          EXPECT_TRUE(status.has_value()) << status.error().diagnostic;
        }
        EXPECT_TRUE(program->close().has_value());
        EXPECT_EQ(panes_of(real), panes_before);
      }
    }
  }
  for (const std::string kept : {"#{p10:pane_pid}", "#{pane_pid}"}) {
    SCOPED_TRACE(kept);
    forgotten = kept;
    {
      auto program = server.run_program({"sleep", "600"});
      ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
      EXPECT_TRUE(forgotten.empty());
      const auto status = program->status();
      EXPECT_TRUE(status.has_value()) << status.error().diagnostic;
    }
    EXPECT_EQ(panes_of(real), panes_before);
  }
  for (const std::string option : {"remain-on-exit", "remain-on-exit-format"}) {
    SCOPED_TRACE(option);
    nameless = option;
    auto program = server.run_program({"sh", "-c", "exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    EXPECT_TRUE(nameless.empty());
    EXPECT_EQ(ended(*program).exit_status, 7);
    EXPECT_TRUE(program->close().has_value());
    EXPECT_EQ(panes_of(real), panes_before);
  }

  cut = {.kind = "-pane", .values = 1, .answers = kAlways};
  const auto refused = server.run_program({"sleep", "600"});
  ASSERT_FALSE(refused.has_value());
  expect_cut_short(refused.error());
  EXPECT_EQ(panes_of(real), panes_before) << "the pane made for it was left behind";
}

// tmux then reports the hook's failure, with a record that is cut short.
TEST_F(ProgramRun, AHookThatFailsDoesNotHideThatAnAnswerWasCutShort) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  Cut cut;
  const Server server =
      over(std::make_shared<Forwarding>(real, std::ref(cut)), running(real));
  ASSERT_TRUE(
      real.run({"set-hook", "-g", "after-display-message", "run-shell 'exit 1'"})
          .has_value());
  for (const std::string_view kind : {"-pane", "-state"}) {
    for (const std::size_t values : {0U, 1U, 5U}) {
      SCOPED_TRACE(std::string{kind} + " " + std::to_string(values));
      cut = {.kind = kind, .values = values, .answers = 1};
      auto program = server.run_program({"sh", "-c", "read line; exit 7"});
      ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
      EXPECT_EQ(cut.answers, 0);
      cut = {.kind = "-state", .values = values, .answers = 2};
      const auto status = program->status();
      ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
      EXPECT_EQ(status->state, ProgramState::running);
      EXPECT_TRUE(program->close().has_value());
      EXPECT_EQ(panes_of(real), panes_before);
    }
  }
  cut = {};
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  cut = {.kind = "-state", .values = 3, .answers = kAlways};
  const auto began = std::chrono::steady_clock::now();
  const auto waited = program->wait({.timeout = std::chrono::milliseconds{500}});
  EXPECT_GE(std::chrono::steady_clock::now() - began, std::chrono::milliseconds{500});
  ASSERT_FALSE(waited.has_value());
  expect_cut_short(waited.error());
  cut = {};
}

// Nothing then tells the program from what somebody else puts in the pane, so
// the start neither hands it out nor removes it, and says so.
TEST_F(ProgramRun, AStartThatTmuxDidNotRecordIsNotHandedOut) {
  const Server real = connected();
  // Nothing at all, the start's mark alone, the process id alone of a program
  // tmux no longer shows, and an option whose name tmux had no time for.
  const auto keeping = [](std::string_view what) {
    return [what](const std::string& value) {
      return replaced_in(value, kRecorded, std::string{what});
    };
  };
  const auto nothing = [](const std::string& value) {
    return value.ends_with(kRecorded) || value == "@libtmux-program" ? std::string{}
                                                                     : value;
  };
  using Change = std::function<std::string(const std::string&)>;
  for (const auto& [asked, change] :
       {std::pair<std::string_view, Change>{kRecorded, nothing},
        std::pair<std::string_view, Change>{kRecorded, keeping("")},
        std::pair<std::string_view, Change>{kRecorded, keeping("77        ")},
        std::pair<std::string_view, Change>{kRecorded, keeping("77")},
        std::pair<std::string_view, Change>{"@libtmux-program", nothing}}) {
    SCOPED_TRACE(std::string{asked} + ": " + change(std::string{asked}));
    const std::string panes_before = panes_of(real);
    const Server server =
        over(std::make_shared<Forwarding>(
                 real,
                 [&asked, &change](const CommandRequest& command, const Server& forward)
                     -> std::optional<Forwarding::Answer> {
                   if (!names(command, asked)) {
                     return std::nullopt;
                   }
                   return forward.run(rewritten(command, asked, change));
                 }),
             running(real));
    const auto refused = server.run_program({"sleep", "600"});
    ASSERT_FALSE(refused.has_value()) << "a program nothing identifies was handed out";
    expect_cut_short(refused.error());
    EXPECT_NE(refused.error().diagnostic.find("may have run"), std::string::npos)
        << refused.error().diagnostic;
    const auto listed = real.panes();
    ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
    int left = 0;
    for (const libtmux::Pane& pane : *listed) {
      if (panes_before.find(" " + pane.id().str() + "\n") == std::string::npos) {
        ++left;
        EXPECT_NE(refused.error().diagnostic.find(pane.id().str() + ", was left"),
                  std::string::npos)
            << refused.error().diagnostic;
        EXPECT_TRUE(pane.kill().has_value());
      }
    }
    EXPECT_EQ(left, 1);
  }
}

// The pane is found by the start's mark, and no line without one names a pane.
TEST_F(ProgramRun, AStartFindsThePaneTmuxDidNotName) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  const std::string users = panes_before.substr(
      panes_before.find('%'), panes_before.find('\n') - panes_before.find('%') + 1U);
  std::string answered;
  bool refuse_list = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&answered, &refuse_list](
                   const CommandRequest& command,
                   const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (refuse_list && names(command, "list-panes")) {
                   return libtmux::unexpected(
                       CommandFailure{.kind = FailureKind::timeout,
                                      .delivery = DeliveryStatus::indeterminate,
                                      .exit_code = 0,
                                      .diagnostic = "no answer"});
                 }
                 if (!names(command, "new-session")) {
                   return std::nullopt;
                 }
                 EXPECT_TRUE(forward.run(command).has_value());
                 return answered;
               }),
           running(real));
  for (const std::string& answer : {std::string{"\n"}, std::string{"%0x\n"}, users}) {
    SCOPED_TRACE(answer);
    answered = answer;
    auto program = server.run_program({"sh", "-c", "exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    EXPECT_NE(program->pane().id().str() + "\n", users) << "the user's pane was taken";
    EXPECT_EQ(ended(*program).exit_status, 7);
    EXPECT_TRUE(program->close().has_value());
    EXPECT_EQ(panes_of(real), panes_before);
  }

  // Nobody can say where it is then, so the failure names it by its mark.
  refuse_list = true;
  const auto lost = server.run_program({"sleep", "600"});
  ASSERT_FALSE(lost.has_value());
  EXPECT_EQ(lost.error().kind, FailureKind::refused) << lost.error().diagnostic;
  const auto listed = real.panes();
  ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
  int named = 0;
  for (const libtmux::Pane& pane : *listed) {
    if (panes_before.find(" " + pane.id().str() + "\n") == std::string::npos) {
      const std::string command = pane.expand("#{pane_start_command}").value_or("");
      const std::size_t mark = command.find("libtmux-program-");
      ASSERT_NE(mark, std::string::npos) << command;
      EXPECT_NE(lost.error().diagnostic.find(command.substr(mark)), std::string::npos)
          << lost.error().diagnostic;
      ++named;
      EXPECT_TRUE(pane.kill().has_value());
    }
  }
  EXPECT_EQ(named, 1);
}

// tmux runs `command-error` hooks with some pane as their target, the user's or
// that of a program started before, and a hook can name either.
TEST_F(ProgramRun, AHookThatPrintsAPaneWhileTmuxRefusesDoesNotHandItOver) {
  const Server server = connected();
  const std::string panes_before = panes_of(server);
  const std::string users = panes_before.substr(
      panes_before.find('%'), panes_before.find('\n') - panes_before.find('%'));
  const auto earlier = server.run_program({"sh", "-c", std::string{kAnswering}});
  ASSERT_TRUE(earlier.has_value()) << earlier.error().diagnostic;
  const std::string theirs = earlier->pane().id().str();
  const auto processes = [&server] {
    return server.run({"list-panes", "-a", "-F", "#{pane_id} #{pane_pid}"})
        .value_or("unreadable");
  };
  const std::string before = processes();
  for (const std::string& hook : std::vector<std::string>{
           "display-message -p '#{pane_id}'", "list-panes -a -F '#{pane_id}'",
           "display-message -p '#{hook_flag_F}'",
           // The start's own format, mark included, expanded for another pane.
           "display-message -p '#{E:hook_flag_F}'",
           "display-message -p -t " + users + " '#{E:hook_flag_F}'",
           "display-message -p -t " + theirs + " '#{E:hook_flag_F}'",
           // tmux then exits 0, as if it had made what the record names.
           "display-message -p -t " + users + " '#{E:hook_flag_F}' ; run-shell true",
           "display-message -p -t " + theirs +
               " '#{E:hook_flag_F}' ; run-shell true"}) {
    SCOPED_TRACE(hook);
    ASSERT_TRUE(server.run({"set-hook", "-g", "command-error", hook}).has_value());
    {
      // Wider than tmux allows.
      const auto refused = server.run_program(
          ProgramOptions{.argv = {"sh", "-c", "exec sleep 600"}, .width = 100000});
      ASSERT_FALSE(refused.has_value()) << "ran in " << refused->pane().id().str();
      for (const std::string& pane : {users, theirs}) {
        EXPECT_EQ(refused.error().diagnostic.find(pane), std::string::npos)
            << refused.error().diagnostic;
      }
      EXPECT_EQ(processes(), before);
    }
    EXPECT_EQ(processes(), before);
  }
  EXPECT_TRUE(answers(earlier->pane())) << "the program started before was signalled";
}

// The start's own row comes first, and tmux had no time for it.
TEST_F(ProgramRun, AHooksCopyOfTheRecordDoesNotNameThePane) {
  const Server real = connected();
  const std::string panes_first = panes_of(real);
  const std::string users = panes_first.substr(
      panes_first.find('%'), panes_first.find('\n') - panes_first.find('%'));
  const auto earlier = real.run_program({"sh", "-c", std::string{kAnswering}});
  ASSERT_TRUE(earlier.has_value()) << earlier.error().diagnostic;
  const std::string theirs = earlier->pane().id().str();
  const std::string panes_before = panes_of(real);
  std::string copied;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&copied](const CommandRequest& command,
                         const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!names(command, "new-session")) {
                   return std::nullopt;
                 }
                 auto answer = forward.run(command);
                 EXPECT_TRUE(answer.has_value()) << answer.error().diagnostic;
                 copied = answer.has_value() ? answer->substr(answer->find('\n')) : "";
                 return copied;
               }),
           running(real));
  for (const std::string hook : {"after-new-session", "after-list-panes"}) {
    for (const std::string& other : {users, theirs}) {
      SCOPED_TRACE(hook + " printing " + other);
      ASSERT_TRUE(real.run({"set-hook", "-g", hook,
                            "display-message -p -t " + other + " '#{E:hook_flag_F}'"})
                      .has_value());
      auto program = server.run_program({"sh", "-c", "exit 7"});
      EXPECT_TRUE(real.run({"set-hook", "-gu", hook}).has_value());
      ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
      if (hook == "after-new-session") {
        EXPECT_NE(copied.find(other), std::string::npos) << "no copy in " << copied;
      }
      EXPECT_EQ(panes_before.find(" " + program->pane().id().str() + "\n"),
                std::string::npos)
          << "a pane that was there was taken";
      EXPECT_EQ(ended(*program).exit_status, 7);
      EXPECT_TRUE(program->close().has_value());
      EXPECT_EQ(panes_of(real), panes_before);
    }
  }
  EXPECT_TRUE(answers(earlier->pane())) << "the program started before was signalled";
}

// A hook can open a pane with the command line of the one tmux has just made.
TEST_F(ProgramRun, AHookThatRepeatsThePlaceholderKeepsItsPane) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  const std::string users = panes_before.substr(
      panes_before.find('%'), panes_before.find('\n') - panes_before.find('%'));
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [](const CommandRequest& command,
                  const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!names(command, "new-session")) {
                   return std::nullopt;
                 }
                 EXPECT_TRUE(forward.run(command).has_value());
                 return "\n";
               }),
           running(real));
  ASSERT_TRUE(real.run({"set-hook", "-g", "after-new-session",
                        "run-shell \"tmux -S '#{socket_path}' split-window -d -t " +
                            users + " -- sh -c 'exec sleep 77' '#{hook_argument_3}'\""})
                  .has_value());
  auto program = server.run_program({"sleep", "601"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const auto beside =
      real.run({"list-panes", "-t", users, "-F", "#{pane_id} #{pane_start_command}"});
  ASSERT_TRUE(beside.has_value()) << beside.error().diagnostic;
  EXPECT_NE(beside->find("sleep 77"), std::string::npos) << *beside;
  EXPECT_NE(beside->find("libtmux-program-"), std::string::npos) << *beside;
  EXPECT_EQ(beside->find(program->pane().id().str() + " "), std::string::npos)
      << *beside;
}

// A pane says which start it belongs to, as well as what it holds.
TEST_F(ProgramRun, APaneWithTheMarkOfAnotherStartIsNotTheProgram) {
  const Server server = connected();
  for (const std::string first : {"status", "wait", "capture", "terminate", "close"}) {
    SCOPED_TRACE(first);
    auto program = server.run_program({"sh", "-c", std::string{kAnswering}});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const libtmux::Pane pane = program->pane();
    const std::string recorded = pane.expand("#{@libtmux-program}").value_or("");
    const std::string other = std::string{"libtmux-program-"} + std::string(32U, '0');
    ASSERT_TRUE(recorded.starts_with("libtmux-program-")) << recorded;
    ASSERT_TRUE(server
                    .run({"set-option", "-p", "-t", pane.id().str(), "@libtmux-program",
                          other + recorded.substr(other.size())})
                    .has_value());
    if (first == "terminate") {
      expect_missing(program->terminate(ProgramSignal::kill));
    } else if (first != "close") {
      const auto failure = first == "status" ? failure_of(program->status())
                           : first == "wait"
                               ? failure_of(program->wait({.timeout = kPatience}))
                               : failure_of(program->capture());
      ASSERT_TRUE(failure.has_value()) << "another start's pane was read";
      EXPECT_EQ(failure->kind, FailureKind::missing) << failure->diagnostic;
    }
    EXPECT_TRUE(program->close().has_value());
    EXPECT_TRUE(answers(pane)) << "another start's program was ended";
    EXPECT_TRUE(pane.kill().has_value());
  }
}

// tmux has the pane and its hook still holds the client up.
TEST_F(ProgramRun, AStartThatRunsOutOfTimeLeavesNoPaneBehind) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  const auto hurried = Server::at_socket_path(
      fixture().socket_path().string(), {},
      libtmux::ExecutionPolicy{.timeout = std::chrono::milliseconds{700}});
  ASSERT_TRUE(hurried.has_value()) << hurried.error().diagnostic;
  for (const std::string hook :
       {"after-new-session", "after-set-option", "after-display-message"}) {
    SCOPED_TRACE(hook);
    ASSERT_TRUE(
        real.run({"set-hook", "-g", hook, "if-shell 'sleep 2' ''"}).has_value());
    const auto late = hurried->run_program({"sleep", "600"});
    ASSERT_FALSE(late.has_value());
    EXPECT_EQ(late.error().kind, FailureKind::timeout) << late.error().diagnostic;
    EXPECT_TRUE(real.run({"set-hook", "-gu", hook}).has_value());
    EXPECT_EQ(panes_of(real), panes_before) << late.error().diagnostic;
  }
}

// A server that answers nobody may still make the pane once it carries on.
TEST_F(ProgramRun, AStartTheServerDidNotAnswerNamesWhatMayBeLeft) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  const auto hurried = Server::at_socket_path(
      fixture().socket_path().string(), {},
      libtmux::ExecutionPolicy{.timeout = std::chrono::milliseconds{400}});
  ASSERT_TRUE(hurried.has_value()) << hurried.error().diagnostic;
  // Asks for the version, which the stopped server could not give.
  ASSERT_TRUE(hurried->run_program({"true"}).has_value());
  const auto server_id = real.run({"display-message", "-p", "#{pid}"});
  ASSERT_TRUE(server_id.has_value());
  const auto process = static_cast<pid_t>(std::stol(*server_id));
  ASSERT_EQ(::kill(process, SIGSTOP), 0);
  const auto unanswered = hurried->run_program({"sleep", "600"});
  ASSERT_EQ(::kill(process, SIGCONT), 0);
  ASSERT_FALSE(unanswered.has_value());
  EXPECT_EQ(unanswered.error().kind, FailureKind::timeout);
  const std::string& said = unanswered.error().diagnostic;
  const std::size_t mark = said.rfind("libtmux-program-");
  ASSERT_NE(mark, std::string::npos) << said;
  EXPECT_NE(said.find("may have made a pane"), std::string::npos) << said;
  const std::string runs = said.substr(mark, said.find(' ', mark) - mark);

  std::this_thread::sleep_for(std::chrono::milliseconds{300});
  const auto listed = real.panes();
  ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
  for (const libtmux::Pane& pane : *listed) {
    if (panes_before.find(" " + pane.id().str() + "\n") == std::string::npos) {
      EXPECT_NE(pane.expand("#{pane_start_command}").value_or("").find(runs),
                std::string::npos)
          << "left unnamed: " << pane.id().str();
    }
  }
}

// A user's hook on a command of the start can hold it up for as long as it runs.
TEST_F(ProgramRun, AProcessSomebodyElseStartsDuringTheStartIsNotTheProgram) {
  const Server server = connected();
  for (const std::string hook : {"after-set-option", "after-display-message"}) {
    for (const std::string theirs : {"exit 42", "exec sleep 602"}) {
      // The placeholder's name is in the pane first, and then the program's.
      for (const std::string over : {"libtmux-program-", "sleep 601"}) {
        SCOPED_TRACE(hook + ", " + theirs + " over " + over);
        if (hook == "after-display-message" && over == "libtmux-program-") {
          continue;
        }
        const std::string panes_before = panes_of(server);
        ASSERT_TRUE(server.run({"set-hook", "-g", hook, "if-shell 'sleep 0.6' ''"})
                        .has_value());
        std::string taken;
        std::thread other{[&server, &taken, &over, &theirs, &panes_before] {
          const auto give_up = std::chrono::steady_clock::now() + kPatience;
          while (taken.empty() && std::chrono::steady_clock::now() < give_up) {
            const std::string listed =
                server
                    .run({"list-panes", "-a", "-F",
                          "#{session_name} #{pane_id} #{pane_start_command}"})
                    .value_or("");
            std::istringstream lines{listed};
            for (std::string line; std::getline(lines, line);) {
              const std::size_t id = line.find('%');
              const std::string pane = line.substr(id, line.find(' ', id) - id);
              if (line.find(over) != std::string::npos &&
                  panes_before.find(" " + pane + "\n") == std::string::npos) {
                taken = pane;
              }
            }
          }
          const auto respawned =
              server.run({"respawn-pane", "-k", "-t", taken, "--", "sh", "-c", theirs});
          EXPECT_TRUE(respawned.has_value()) << respawned.error().diagnostic;
        }};
        {
          const auto program =
              server.run_program({"sh", "-c", "echo ours; exec sleep 601"});
          other.join();
          ASSERT_FALSE(program.has_value()) << "their process was handed out";
          EXPECT_EQ(program.error().kind, FailureKind::missing)
              << program.error().diagnostic;
        }
        const auto unset = server.run({"set-hook", "-gu", hook});
        EXPECT_TRUE(unset.has_value()) << unset.error().diagnostic;
        const std::string command =
            server.run({"display-message", "-p", "-t", taken, "#{pane_start_command}"})
                .value_or("");
        if (theirs == "exit 42" && over == "libtmux-program-") {
          // It can end before `remain-on-exit` is set, and the pane with it.
          const auto gone = server.run({"kill-pane", "-t", taken});
          static_cast<void>(gone);
          continue;
        }
        EXPECT_NE(command.find(theirs), std::string::npos)
            << "their pane was taken or removed: " << command;
        EXPECT_TRUE(server.run({"kill-pane", "-t", taken}).has_value());
      }
    }
  }
}

// Each command of a start that changes the pane follows a check of its own: a
// user's hook runs between two of them, and another client can act while it does.
TEST_F(ProgramRun, AStartChangesNothingInAPaneThatWasTakenOver) {
  const Server server = connected();
  struct Taken {
    std::string hook;
    std::string when;
    std::string not_set;
  };
  for (const auto& [hook, when, not_set] :
       {Taken{"after-new-session", "1", "remain-on-exit"},
        Taken{"after-set-option", "#{==:#{hook_argument_0},remain-on-exit}",
              "remain-on-exit-format"},
        Taken{"after-set-option", "#{==:#{hook_argument_0},remain-on-exit-format}",
              "@libtmux-program"}}) {
    SCOPED_TRACE(hook + " " + when);
    const std::string respawn = "respawn-pane -k \"exec sleep 602\"";
    ASSERT_TRUE(server
                    .run({"set-hook", "-g", hook,
                          "if-shell -F '" + when + "' '" + respawn + "'"})
                    .has_value());
    const auto program = server.run_program({"sleep", "601"});
    EXPECT_TRUE(server.run({"set-hook", "-gu", hook}).has_value());
    ASSERT_FALSE(program.has_value()) << "their process was handed out";
    EXPECT_EQ(program.error().kind, FailureKind::missing) << program.error().diagnostic;
    EXPECT_EQ(program.error().diagnostic.find("may have run"), std::string::npos)
        << program.error().diagnostic;
    const std::string listed =
        server.run({"list-panes", "-a", "-F", "#{pane_start_command} #{pane_id}"})
            .value_or("");
    const std::size_t theirs = listed.find("sleep 602");
    ASSERT_NE(theirs, std::string::npos) << "their process was ended: " << listed;
    const std::size_t id = listed.find('%', theirs);
    const std::string pane = listed.substr(id, listed.find('\n', id) - id);
    const auto options = server.run({"show-options", "-p", "-t", pane});
    ASSERT_TRUE(options.has_value()) << options.error().diagnostic;
    EXPECT_EQ(options->find(not_set), std::string::npos) << *options;
    EXPECT_TRUE(server.run({"kill-pane", "-t", pane}).has_value());
  }
}

// tmux had no time to record the command line of a program that is over by the
// time it is asked again. From 3.8 it no longer shows the process id then.
TEST_F(ProgramRun, AStartThatLostItsProgramSaysThatItMayHaveRun) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  bool started = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&started](const CommandRequest& command,
                          const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (names(command, "respawn-pane")) {
                   started = true;
                   return forward.run(
                       rewritten(command, kRecorded, [](const std::string& value) {
                         return replaced_in(value, kRecorded, "#{p10:pane_pid}");
                       }));
                 }
                 if (!started || !names(command, kRecorded)) {
                   return std::nullopt;
                 }
                 const auto give_up = std::chrono::steady_clock::now() + kPatience;
                 while (forward.run({"list-panes", "-a", "-F", "over #{pane_dead}"})
                                .value_or("")
                                .find("over 1") == std::string::npos &&
                        std::chrono::steady_clock::now() < give_up) {
                   std::this_thread::sleep_for(std::chrono::milliseconds{20});
                 }
                 return std::nullopt;
               }),
           running(real));
  auto program = server.run_program({"sh", "-c", "exit 7"});
  if (running(real) < libtmux::Version{.major = 3, .minor = 8}) {
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    EXPECT_EQ(ended(*program).exit_status, 7);
    return;
  }
  ASSERT_FALSE(program.has_value());
  expect_cut_short(program.error());
  EXPECT_NE(program.error().diagnostic.find("may have run"), std::string::npos)
      << program.error().diagnostic;
  EXPECT_NE(panes_of(real), panes_before) << "a pane nothing identifies was removed";
}

// A signal to process 0 or 1 is a signal to something else.
TEST_F(ProgramRun, AStartThatNamesNoProcessIsRefused) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  std::string process;
  const Server server = starting_as(real, process);
  for (const std::string_view said : {"", "0", "1"}) {
    SCOPED_TRACE(said);
    process = said;
    const auto refused = server.run_program({"sleep", "600"});
    ASSERT_FALSE(refused.has_value()) << "process " << refused->pane().pid();
    EXPECT_EQ(refused.error().kind, FailureKind::refused) << refused.error().diagnostic;
    EXPECT_EQ(panes_of(real), panes_before);
  }
}

TEST_F(ProgramRun, AnAnswerTmuxCutShortIsAskedAgainAndNeverReadAsAStatus) {
  const Server real = connected();
  Cut cut;
  const Server server =
      over(std::make_shared<Forwarding>(real, std::ref(cut)), running(real));
  auto program = server.run_program({"sh", "-c", "echo ours; exec sleep 600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(shows(*program, "ours"));
  ASSERT_TRUE(program->terminate(ProgramSignal::kill).has_value());
  const ProgramStatus killed = ended(*program);
  ASSERT_EQ(killed.signal, SIGKILL);

  for (std::size_t values = 0; values < 14U; ++values) {
    SCOPED_TRACE(values);
    cut = {.kind = "-state", .values = values, .answers = 2};
    const auto status = program->status();
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    EXPECT_EQ(*status, killed);

    cut = {.kind = "-state", .values = values, .answers = kAlways};
    const auto unanswered = program->status();
    ASSERT_FALSE(unanswered.has_value()) << "a shortened answer was read as a status";
    expect_cut_short(unanswered.error());
    const auto screen = program->capture();
    ASSERT_FALSE(screen.has_value()) << *screen;
    expect_cut_short(screen.error());

    // More than one read gives up on, and fewer than the wait has time for.
    cut = {.kind = "-state", .values = values, .answers = 8};
    const auto waited = program->wait(
        {.timeout = kPatience, .poll_interval = std::chrono::milliseconds{1}});
    ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
    EXPECT_EQ(*waited, killed);
  }
  cut = {.kind = "-state", .values = 1, .answers = kAlways};
  const auto waited = program->wait({.timeout = std::chrono::milliseconds{100}});
  ASSERT_FALSE(waited.has_value());
  expect_cut_short(waited.error());
}

// The hook prints the format a read sends, as it was sent and not expanded.
TEST_F(ProgramRun, AHookThatRepeatsTheReadIsNotItsAnswer) {
  const Server real = connected();
  Cut cut;
  const Server server =
      over(std::make_shared<Forwarding>(real, std::ref(cut)), running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(real.run({"set-hook", "-g", "after-display-message",
                        "display-message -p '#{hook_argument_0}'"})
                  .has_value());
  const auto repeated = real.run({"display-message", "-p", "--", "-state#{l:}"});
  ASSERT_TRUE(repeated.has_value()) << repeated.error().diagnostic;
  ASSERT_NE(repeated->find("-state#{l:}"), std::string::npos) << *repeated;
  for (const std::size_t values : {0U, 3U}) {
    SCOPED_TRACE(values);
    cut = {.kind = "-state", .values = values, .answers = 1};
    const auto status = program->status();
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    EXPECT_EQ(status->state, ProgramState::running);
    EXPECT_EQ(cut.answers, 0);
  }
}

// A hook's lines come before the program's, and do not cost a second question.
TEST_F(ProgramRun, AStartReadsPastWhatAHookPrints) {
  const Server real = connected();
  int asked = 0;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&asked](const CommandRequest& command,
                        const Server&) -> std::optional<Forwarding::Answer> {
                 asked += names(command, "display-message") ? 1 : 0;
                 EXPECT_FALSE(names(command, "list-panes")) << "tmux named the pane";
                 return std::nullopt;
               }),
           running(real));
  ASSERT_TRUE(
      real.run({"set-hook", "-g", "after-set-option", "run-shell 'echo printed'"})
          .has_value());
  // A busy machine can cut an answer short, but hardly every time.
  int fewest = kAlways;
  for (int start = 0; start < 3; ++start) {
    asked = 0;
    const auto program = server.run_program({"sleep", "600"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    fewest = std::min(fewest, asked);
  }
  EXPECT_EQ(fewest, 1);
}

// A respawn that lands between the two questions a capture asks.
TEST_F(ProgramRun, AScreenThatChangedHandsIsNotReturned) {
  const Server real = connected();
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [](const CommandRequest& command,
                  const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!names(command, "capture-pane")) {
                   return std::nullopt;
                 }
                 const std::string pane{command.arguments()[3].value()};
                 const auto taken = forward.run(
                     {"respawn-pane", "-k", "-t", pane, "--", "sleep", "602"});
                 EXPECT_TRUE(taken.has_value()) << taken.error().diagnostic;
                 return forward.run(command);
               }),
           running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const auto screen = program->capture();
  ASSERT_FALSE(screen.has_value()) << *screen;
  EXPECT_EQ(screen.error().kind, FailureKind::missing) << screen.error().diagnostic;
}

// A user's hook runs after the command it names, prints to the same client and
// decides its exit status. tmux has done what it was asked by then.
TEST_F(ProgramRun, AUsersHookThatFailsOrPrintsIsNotTheProgramsFailure) {
  const Server server = connected();
  const std::string panes_before = panes_of(server);
  const std::string sessions_before = sessions_of(server);
  for (const std::string hook :
       {"after-new-session", "after-set-option", "after-set-hook",
        "after-display-message", "after-kill-pane"}) {
    for (const std::string command :
         {"run-shell 'exit 1'", "run-shell 'echo printed'", "run-shell 'echo %4096'",
          "kill-session -t =gone"}) {
      SCOPED_TRACE(hook + ": " + command);
      // Setting `after-set-hook` runs it, so the answer says nothing.
      const auto set = server.run({"set-hook", "-g", hook, command});
      ASSERT_NE(server.run({"show-hooks", "-g", hook}).value_or("").find(" "),
                std::string::npos)
          << (set ? "" : set.error().diagnostic);
      {
        auto program =
            server.run_program({"sh", "-c", "echo ready; read line; exit 7"});
        EXPECT_TRUE(program.has_value()) << program.error().diagnostic;
        if (program.has_value()) {
          EXPECT_TRUE(shows(*program, "ready"));
          EXPECT_EQ(program->status().value_or(ProgramStatus{.exit_status = 1}),
                    ProgramStatus{});
          EXPECT_TRUE(program->pane().send_key("Enter").has_value());
          EXPECT_EQ(ended(*program).exit_status, 7);
          EXPECT_TRUE(program->terminate().has_value());
          const auto closed = program->close();
          EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
        }
      }
      const auto unset = server.run({"set-hook", "-gu", hook});
      EXPECT_TRUE(unset.has_value()) << unset.error().diagnostic;
      EXPECT_EQ(panes_of(server), panes_before);
      EXPECT_EQ(sessions_of(server), sessions_before);
    }
  }
}

// The hook is in the configuration, so it runs for the session whose creation
// starts the server.
TEST_F(ProgramRun, AUsersHookThatFailsTheFirstCommandLeavesTheServerUsable) {
  PrivateDirectory directory;
  ASSERT_FALSE(directory.path().empty());
  const auto configuration = directory.path() / "tmux.conf";
  std::ofstream{configuration}
      << "set-hook -g after-new-session \"run-shell 'exit 1'\"\n";
  const auto server = Server::startable_at_socket_path(
      (directory.path() / "s").string(), configuration);
  ASSERT_TRUE(server.has_value());
  const EndsServer cleanup{*server};

  auto program = server->run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 7);
}

// The hook's pane shares the program's window and may be its active one.
TEST_F(ProgramRun, AUsersHookThatSplitsTheWindowKeepsItsPane) {
  const Server server = connected();
  for (const std::string split :
       {"split-window -h 'sleep 600'", "split-window -d 'sleep 600'"}) {
    SCOPED_TRACE(split);
    const std::string sessions_before = sessions_of(server);
    ASSERT_TRUE(server.run({"set-hook", "-g", "after-new-session", split}).has_value());
    auto program = server.run_program({"sh", "-c", "echo ready; read line; exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    const libtmux::Pane pane = program->pane();
    const auto beside = server.run({"list-panes", "-t", pane.id().str(), "-F",
                                    "#{pane_id} #{pane_start_command}"});
    ASSERT_TRUE(beside.has_value()) << beside.error().diagnostic;
    ASSERT_NE(beside->find("sleep 600"), std::string::npos) << *beside;

    EXPECT_TRUE(shows(*program, "ready"));
    ASSERT_TRUE(pane.send_key("Enter").has_value());
    EXPECT_EQ(ended(*program).exit_status, 7);
    const auto closed = program->close();
    EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;

    // Closing removes the program's pane and leaves the one it did not make.
    const auto left = server.run({"list-panes", "-s", "-t", pane.session_id().str(),
                                  "-F", "#{pane_id} #{pane_start_command}"});
    ASSERT_TRUE(left.has_value()) << left.error().diagnostic;
    EXPECT_NE(left->find("sleep 600"), std::string::npos) << *left;
    EXPECT_EQ(left->find(pane.id().str() + " "), std::string::npos) << *left;
    ASSERT_TRUE(
        server.run({"kill-session", "-t", pane.session_id().str()}).has_value());
    EXPECT_EQ(sessions_of(server), sessions_before);
  }
}

// A hook can bring a user's own panes into the program's session.
TEST_F(ProgramRun, PanesThatAreNotTheProgramsStay) {
  for (const std::string hook :
       {"link-window -d -s main:logs", "join-pane -d -s main:logs.1",
        "split-window -d 'sleep 602'"}) {
    for (const bool refused : {false, true}) {
      SCOPED_TRACE(hook + (refused ? ", a refused start" : ", a closed program"));
      auto fixture = libtmux::test::ScopedTmuxServer::start();
      ASSERT_TRUE(fixture.has_value()) << fixture.error();
      const Server real = connect(*fixture);
      ASSERT_TRUE(
          real.run({"new-session", "-d", "-s", "main", "sleep 602"}).has_value());
      ASSERT_TRUE(
          real.run({"new-window", "-d", "-t", "main:", "-n", "logs", "sleep 602"})
              .has_value());
      ASSERT_TRUE(
          real.run({"split-window", "-d", "-t", "main:logs", "sleep 602"}).has_value());
      const std::string sessions_before = sessions_of(real);
      const auto theirs = real.run({"list-panes", "-a", "-F", "#{pane_id} "});
      ASSERT_TRUE(theirs.has_value()) << theirs.error().diagnostic;
      ASSERT_TRUE(real.run({"set-hook", "-g", "after-new-session", hook}).has_value());

      if (refused) {
        const std::string process{"0"};
        const auto started = starting_as(real, process).run_program({"sleep", "601"});
        ASSERT_FALSE(started.has_value());
      } else {
        auto program = real.run_program({"sleep", "601"});
        ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
        const auto closed = program->close();
        ASSERT_TRUE(closed.has_value()) << closed.error().diagnostic;
      }

      const auto left =
          real.run({"list-panes", "-a", "-F", "#{pane_id} #{pane_start_command}"});
      ASSERT_TRUE(left.has_value()) << left.error().diagnostic;
      std::istringstream lines{*theirs};
      for (std::string pane; std::getline(lines, pane);) {
        EXPECT_NE(left->find(pane), std::string::npos) << pane << "was removed";
      }
      EXPECT_EQ(left->find("sleep 601"), std::string::npos) << *left;
      EXPECT_EQ(left->find("libtmux-program-"), std::string::npos) << *left;
      // What the hook brought in keeps the program's session.
      EXPECT_NE(sessions_of(real), sessions_before) << "the hook did nothing";
    }
  }
}

TEST(ProgramRefusal, WhatCannotBeStartedIsRefusedBeforeAnythingIsSent) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto executor = std::make_shared<Forwarding>(connect(*fixture));
  const Server server = over(executor, kNeeded);

  const std::vector<std::pair<std::string_view, ProgramOptions>> refused{
      {"no executable", ProgramOptions{}},
      {"an empty executable", ProgramOptions{.argv = {"", "argument"}}},
      {"a NUL byte", ProgramOptions{.argv = {"sh", std::string{"a\0b", 3}}}},
      {"a NUL byte in a variable's value",
       ProgramOptions{.argv = {"true"},
                      .environment = {{"A", std::string{"b\0c", 3}}}}},
      {"a NUL byte in a variable's name",
       ProgramOptions{.argv = {"true"},
                      .environment = {{std::string{"A\0B", 3}, "c"}}}},
      {"a NUL byte in the directory",
       ProgramOptions{.argv = {"true"}, .start_directory = std::string{"/\0", 2}}},
      {"no columns", ProgramOptions{.argv = {"true"}, .width = 0}},
      {"no rows", ProgramOptions{.argv = {"true"}, .height = 0}},
      {"a variable name holding an equals sign",
       ProgramOptions{.argv = {"true"}, .environment = {{"A=B", "c"}}}},
  };
  for (const auto& [what, options] : refused) {
    SCOPED_TRACE(what);
    const auto answer = server.run_program(options);
    ASSERT_FALSE(answer.has_value());
    EXPECT_EQ(answer.error().kind, FailureKind::validation)
        << answer.error().diagnostic;
    EXPECT_EQ(answer.error().delivery, DeliveryStatus::not_started);
  }
  EXPECT_EQ(executor->calls, 0);
}

TEST(ProgramRefusal, PsmuxIsRefusedBeforeAnythingIsSent) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto executor = std::make_shared<Forwarding>(connect(*fixture));
  const auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::psmux});
  ASSERT_TRUE(server.has_value());

  const auto refused = server->run_program({"true"});
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, FailureKind::unsupported)
      << refused.error().diagnostic;
  EXPECT_EQ(refused.error().delivery, DeliveryStatus::not_started);
  EXPECT_EQ(executor->calls, 0);
}

// tmux names the signal by number on Linux and from the platform's table on
// macOS and the BSDs. One machine gives only one, so the answer is rewritten.
TEST_F(ProgramRun, ASignalIsReadHoweverTheServersPlatformNamesIt) {
  const Server real = connected();
  std::string spelled;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&spelled](const CommandRequest& command,
                 const Server& forward) -> std::optional<Forwarding::Answer> {
        if (spelled.empty() || !names(command, "pane_dead_signal")) {
          return std::nullopt;
        }
        auto answer = forward.run(command);
        if (answer.has_value()) {
          // The last value, between the last two separators.
          const std::size_t end = answer->rfind(libtmux::kFormatSeparator);
          const std::size_t start = answer->rfind(libtmux::kFormatSeparator, end - 1U) +
                                    libtmux::kFormatSeparator.size();
          answer->replace(start, end - start, spelled);
        }
        return answer;
      });
  const Server server = over(executor, running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(program->terminate().has_value());
  ASSERT_EQ(ended(*program).state, ProgramState::signalled);

  struct Reading {
    std::string_view spelled;
    std::optional<int> number;
    std::string_view name;
  };
  for (const Reading& reading :
       {Reading{"15", 15, "TERM"}, Reading{"TERM", 15, "TERM"},
        Reading{"term", 15, "TERM"}, Reading{"SIGTERM", 15, "TERM"},
        Reading{"kill", 9, "KILL"}, Reading{"hup", 1, "HUP"},
        // Numbered differently from one platform to the
        // next, so only what tmux said is kept.
        Reading{"usr1", std::nullopt, "USR1"}, Reading{"10", 10, ""}}) {
    SCOPED_TRACE(reading.spelled);
    spelled = reading.spelled;
    const auto status = program->status();
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    EXPECT_EQ(status->state, ProgramState::signalled);
    EXPECT_EQ(status->signal, reading.number);
    EXPECT_EQ(status->signal_name, reading.name);
    EXPECT_FALSE(status->exit_status.has_value());
  }

  for (const std::string_view garbage : {"te rm", "SIG", "15x"}) {
    SCOPED_TRACE(garbage);
    spelled = garbage;
    const auto status = program->status();
    if (garbage == "15x") {
      // Letters and digits are a name as far as anyone can tell from here.
      ASSERT_TRUE(status.has_value());
      EXPECT_EQ(status->signal_name, "15X");
      continue;
    }
    ASSERT_FALSE(status.has_value());
    EXPECT_EQ(status.error().kind, FailureKind::refused);
    EXPECT_NE(status.error().diagnostic.find(garbage), std::string::npos);
  }
}

// The job is waited for, so the signal has been sent when the call returns.
TEST_F(ProgramRun, TerminatingWaitsForTheJobThatSignals) {
  const Server real = connected();
  int detached = 0;
  int waited_for = 0;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&detached, &waited_for](const CommandRequest& command,
                               const Server&) -> std::optional<Forwarding::Answer> {
        if (names(command, "kill -s")) {
          const auto arguments = command.arguments();
          const bool has_bg = std::ranges::any_of(
              arguments, [](const libtmux::CommandArgument& one) {
                return one.value() == "-b" ||
                       one.value().find("if-shell -b ") != std::string::npos;
              });
          ++(has_bg ? detached : waited_for);
        }
        return std::nullopt;
      });
  const Server server = over(executor, running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(program->terminate().has_value());
  EXPECT_EQ(ended(*program).signal, SIGTERM);
  EXPECT_EQ(waited_for, 1);
  EXPECT_EQ(detached, 0);
}

// A throwing CommandObserver during start must not leave a placeholder or
// program pane orphaned with no owner.
TEST_F(ProgramRun, AThrowingObserverLeavesNoPaneBehind) {
  const Server real = connected();
  const std::string panes_before = panes_of(real);
  for (const int fail_at : {1, 2}) {
    SCOPED_TRACE(fail_at);
    int seen = 0;
    const auto observed = Server::at_socket_path(
        fixture().socket_path().string(),
        libtmux::CommandObserver{[&seen, fail_at](const libtmux::CommandReport&) {
          ++seen;
          if (seen >= fail_at) {
            throw std::runtime_error{"observer failed"};
          }
        }});
    ASSERT_TRUE(observed.has_value()) << observed.error().diagnostic;
    bool threw = false;
    try {
      static_cast<void>(observed->run_program({"sh", "-c", "exec sleep 300"}));
    } catch (const std::runtime_error&) {
      threw = true;
    }
    EXPECT_TRUE(threw);
    EXPECT_EQ(panes_of(real), panes_before);
  }
}

// If tmux expands the signal guard format to empty (as after a 100 ms format
// timeout), `terminate()` must fail rather than let an empty `sh -c` exit 0.
TEST_F(ProgramRun, TerminateFailsWhenTmuxDropsTheSignalFormat) {
  const Server real = connected();
  bool drop_format = false;
  const Server server =
      over(std::make_shared<Forwarding>(
               real,
               [&drop_format](const CommandRequest& command,
                              const Server& forward) -> std::optional<Forwarding::Answer> {
                 if (!drop_format || !names(command, "kill -s")) {
                   return std::nullopt;
                 }
                 return forward.run(rewritten(command, "#{==:", [](const auto&) {
                   return std::string{};
                 }));
               }),
           running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  drop_format = true;
  const auto asked = program->terminate();
  ASSERT_FALSE(asked.has_value()) << "empty format expansion reported ok";
  EXPECT_EQ(asked.error().kind, FailureKind::refused) << asked.error().diagnostic;
  drop_format = false;
  const auto status = program->status();
  ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
  EXPECT_EQ(status->state, ProgramState::running);
}

// `capture()` on a pane removed externally reports `FailureKind::missing`,
// matching `status()`, `wait()`, and `terminate()`.
TEST_F(ProgramRun, CaptureOnAGonePaneIsMissing) {
  const Server server = connected();
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(program->pane().kill().has_value());
  const auto screen = program->capture();
  ASSERT_FALSE(screen.has_value());
  EXPECT_EQ(screen.error().kind, FailureKind::missing) << screen.error().diagnostic;
}

// With `destroy-unattached on`, tmux drops the detached session before the
// start claims it; the call fails cleanly and leaves no pane.
TEST_F(ProgramRun, ADestroyUnattachedSessionFailsCleanly) {
  const Server server = connected();
  const std::string panes_before = panes_of(server);
  const std::string session =
      panes_before.substr(0, panes_before.find(' '));
  const AttachedClient attached{server, fixture().socket_path(), session};
  ASSERT_TRUE(attached.attached());
  ASSERT_TRUE(server.run({"set-option", "-g", "destroy-unattached", "on"}).has_value());
  const auto program = server.run_program({"sleep", "600"});
  EXPECT_TRUE(server.run({"set-option", "-gu", "destroy-unattached"}).has_value());
  ASSERT_FALSE(program.has_value());
  EXPECT_EQ(program.error().kind, FailureKind::missing) << program.error().diagnostic;
  EXPECT_EQ(panes_of(server), panes_before);
}

void expect_refused_naming_the_release(
    const libtmux::expected<Program, CommandFailure>& answer) {
  ASSERT_FALSE(answer.has_value()) << "a program was started on a tmux too old for it";
  EXPECT_EQ(answer.error().kind, FailureKind::unsupported) << answer.error().diagnostic;
  EXPECT_EQ(answer.error().delivery, DeliveryStatus::not_started);
  EXPECT_NE(answer.error().diagnostic.find("needs tmux 3.7"), std::string::npos)
      << answer.error().diagnostic;
}

// Runs on every release. An older tmux on PATH refuses for itself, and a newer
// one stands behind a transport that declares an older release.
TEST(ProgramRefusal, AnOlderDaemonIsRefusedAndNothingIsMade) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const std::string panes_before = panes_of(real);
  const std::string sessions_before = sessions_of(real);

  if (running(real) < kNeeded) {
    expect_refused_naming_the_release(real.run_program({"sh", "-c", "exit 7"}));
  }
  for (const std::string_view release : {"2.9a", "3.3", "3.3a", "3.6b"}) {
    SCOPED_TRACE(release);
    const auto version = libtmux::parse_version("tmux " + std::string{release});
    ASSERT_TRUE(version.has_value());
    const auto executor = std::make_shared<Forwarding>(real);
    expect_refused_naming_the_release(
        over(executor, *version).run_program({"sh", "-c", "exit 7"}));
    EXPECT_EQ(executor->calls, 0) << "a command reached tmux";
  }
  EXPECT_EQ(panes_of(real), panes_before);
  EXPECT_EQ(sessions_of(real), sessions_before);
  EXPECT_TRUE(real.session(fixture->session_name()).has_value());

  if (running(real) < kNeeded) {
    return;
  }
  // The control: the same transport runs a program once the release is right.
  auto program = over(std::make_shared<Forwarding>(real), kNeeded)
                     .run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 7);
}

// The same refusal when the release is the daemon's own answer to the probe.
TEST(ProgramRefusal, ADaemonAnsweringAnOlderReleaseIsRefused) {
  for (const std::string release : {"3.3", "3.3a", "3.6b"}) {
    SCOPED_TRACE(release);
    PrivateDirectory directory;
    ASSERT_FALSE(directory.path().empty());
    const auto reporting = directory.path() / "tmux-reporting";
    ASSERT_TRUE(libtmux::test::make_standin(
        reporting, {{"mode", "reporting"}, {"release", release}}));
    libtmux::ExecutionPolicy policy;
    policy.tmux_binary = reporting;
    const auto server = Server::startable_at_socket_path(
        (directory.path() / "s").string(), std::nullopt, {}, policy);
    ASSERT_TRUE(server.has_value());
    expect_refused_naming_the_release(server->run_program({"sh", "-c", "exit 7"}));
  }
}

} // namespace
