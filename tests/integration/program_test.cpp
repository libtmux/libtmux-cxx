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
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <sys/types.h>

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

Server over(const std::shared_ptr<Forwarding>& executor, libtmux::Version version) {
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = version});
  EXPECT_TRUE(server.has_value());
  return server.value();
}

libtmux::Version running(const Server& server) {
  const auto version = server.tmux_version();
  EXPECT_TRUE(version.has_value());
  return version.value_or(libtmux::kMinimumSupported);
}

// Runs the job `terminate()` starts and waits for it, so a case can look at
// what the job did as soon as the call returns.
Forwarding::Intercept waiting_for_the_signal_job() {
  return [](const CommandRequest& command,
            const Server& forward) -> std::optional<Forwarding::Answer> {
    if (!names(command, "kill -s")) {
      return std::nullopt;
    }
    CommandRequest waited;
    for (const libtmux::CommandArgument& argument : command.arguments()) {
      if (argument.value() != "-b") {
        waited.push_back(argument);
      }
    }
    return forward.run(waited);
  };
}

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

TEST(Program, AnExitStatusIsWhatTheProgramReturned) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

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

TEST(Program, ASignalIsReportedAsTheSignalThatEndedIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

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

TEST(Program, AProgramThatIgnoresTerminateIsKilled) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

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

// tmux expands a target it cannot find against an attached client's pane, so
// a signal for a pane that has gone would otherwise land on that one.
TEST(Program, TerminatingAProgramWhosePaneIsGoneSignalsNothingElse) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const auto bystander = real.new_session(libtmux::NewSessionOptions{
      .name = "bystander", .shell_command = "sh -c '" + std::string{kAnswering} + "'"});
  ASSERT_TRUE(bystander.has_value()) << bystander.error().diagnostic;
  const auto watched = bystander->active_pane();
  ASSERT_TRUE(watched.has_value()) << watched.error().diagnostic;
  const AttachedClient client{real, fixture->socket_path(), "bystander"};
  ASSERT_TRUE(client.attached());

  const Server server = over(
      std::make_shared<Forwarding>(real, waiting_for_the_signal_job()), running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(real.run({"kill-pane", "-t", program->pane().id().str()}).has_value());

  EXPECT_TRUE(program->terminate().has_value());
  EXPECT_TRUE(program->terminate(ProgramSignal::kill).has_value());
  EXPECT_TRUE(answers(*watched))
      << "the pane the attached client was looking at was signalled";
}

TEST(Program, AProcessSomebodyElseStartedInThePaneIsNotSignalled) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const Server server = over(
      std::make_shared<Forwarding>(real, waiting_for_the_signal_job()), running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const std::string pane = program->pane().id().str();
  ASSERT_TRUE(real.run({"respawn-pane", "-k", "-t", pane, "--", "sh", "-c",
                        std::string{kAnswering}})
                  .has_value());
  const auto replaced = real.pane(program->pane().id());
  ASSERT_TRUE(replaced.has_value()) << replaced.error().diagnostic;
  ASSERT_NE(replaced->pid(), program->pane().pid());

  EXPECT_TRUE(program->terminate().has_value());
  EXPECT_TRUE(program->terminate(ProgramSignal::kill).has_value());
  EXPECT_TRUE(answers(*replaced)) << "the process somebody else started was signalled";
}

// A pane somebody respawned holds their process. Read as this program, it
// would hand back that process's state, exit status and screen.
TEST(Program, AProcessSomebodyElseStartedInThePaneIsNotReadAsTheProgram) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

// tmux 3.8 answers no process id for a pane whose process has ended, so a
// replacement that has itself ended is told apart only before that release.
TEST(Program, AReplacementThatHasEndedIsToldApartWhereTmuxKeepsItsProcessId) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  const libtmux::Pane started = program->pane();
  ASSERT_TRUE(server
                  .run({"respawn-pane", "-k", "-t", started.id().str(), "--", "sh",
                        "-c", "exit 9"})
                  .has_value());
  std::string ended_with;
  const auto give_up = std::chrono::steady_clock::now() + kPatience;
  while (ended_with != "9" && std::chrono::steady_clock::now() < give_up) {
    // Before 3.6 a tmux built with libutempter collects it when another ends.
    ASSERT_TRUE(server.run({"run-shell", "-b", "true"}).has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    ended_with = started.expand("#{pane_dead_status}").value_or("");
  }
  ASSERT_EQ(ended_with, "9");

  const auto status = program->status();
  if (running(server) < libtmux::Version{.major = 3, .minor = 8}) {
    ASSERT_FALSE(status.has_value()) << "another process was read as this program";
    EXPECT_EQ(status.error().kind, FailureKind::missing) << status.error().diagnostic;
  } else {
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    EXPECT_EQ(status->exit_status, 9);
  }
}

TEST(Program, AProgramThatEndsAtOnceIsStillObserved) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  // Before 3.6 a tmux built with libutempter can need the read that prompts it.
  const bool can_miss = running(server) < libtmux::Version{.major = 3, .minor = 6};

  for (int attempt = 0; attempt < 5; ++attempt) {
    SCOPED_TRACE(attempt);
    auto program = server.run_program({"sh", "-c", "exit 3"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    // Long over by the first read, which is one read and not a wait.
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    auto status = program->status();
    ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    if (can_miss && status->running()) {
      status = program->wait({.timeout = kPatience});
      ASSERT_TRUE(status.has_value()) << status.error().diagnostic;
    }
    EXPECT_EQ(status->state, ProgramState::exited);
    EXPECT_EQ(status->exit_status, 3);
  }
}

TEST(Program, ClosingRemovesThePaneAndLeavesOtherSessionsAlone) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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
  EXPECT_TRUE(server.session(fixture->session_name()).has_value());
  EXPECT_EQ(sessions_of(server), sessions_before);
  EXPECT_EQ(panes_of(server), panes_before);
  EXPECT_TRUE(process_is_gone(pane.pid())) << pane.pid();

  // Closing twice does nothing, and reading a closed program says why.
  EXPECT_TRUE(program->close().has_value());
  const auto status = program->status();
  ASSERT_FALSE(status.has_value());
  EXPECT_EQ(status.error().kind, FailureKind::missing);
}

// Removing a pane hangs up its terminal and sends nothing else.
TEST(Program, AProgramThatHandlesHangupOutlivesItsPane) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, TheOwnerClosesItAndAMoveHandsItOn) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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
  }
  EXPECT_FALSE(server.pane(*second).has_value());
  EXPECT_EQ(panes_of(server), panes_before);
}

// A moved-from owner still names the pane, so its signal would land on the
// program the new owner holds.
TEST(Program, AClosedOrMovedFromOwnerSignalsNothing) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const auto executor =
      std::make_shared<Forwarding>(real, waiting_for_the_signal_job());
  const Server server = over(executor, running(real));
  auto started = server.run_program({"sh", "-c", std::string{kAnswering}});
  ASSERT_TRUE(started.has_value()) << started.error().diagnostic;
  Program owner = std::move(*started);
  ASSERT_FALSE(started->open());

  const int before = executor->calls;
  EXPECT_TRUE(started->terminate().has_value());
  EXPECT_TRUE(started->terminate(ProgramSignal::kill).has_value());
  EXPECT_EQ(executor->calls, before) << "a moved-from owner asked tmux to signal";
  EXPECT_TRUE(answers(owner.pane())) << "the new owner's program was signalled";

  ASSERT_TRUE(owner.close().has_value());
  const int closed = executor->calls;
  EXPECT_TRUE(owner.terminate().has_value());
  EXPECT_TRUE(owner.terminate(ProgramSignal::kill).has_value());
  EXPECT_EQ(executor->calls, closed) << "a closed owner asked tmux to signal";
}

TEST(Program, ArgumentsReachTheProgramUnchanged) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, AnExecutableNamedLikeAFlagIsNotReadAsOne) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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
}

TEST(Program, AProgramWithNoArgumentsIsNotReadByAShell) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, TheDirectoryEnvironmentAndSizeReachTheProgram) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, ASideLeftAbsentTakesTmuxDefaultSize) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, InputReachesItAndItsScreenOutlivesIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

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

TEST(Program, AWaitThatRunsOutLeavesTheProgramRunning) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, ACancelledWaitIsAFailureAndLeavesTheProgramRunning) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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

TEST(Program, APaneSomebodyElseRemovedIsMissingAndCountsAsClosed) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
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
  EXPECT_TRUE(program->terminate().has_value());

  EXPECT_TRUE(program->open());
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
}

TEST(Program, AFailedCloseKeepsThePaneOwned) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  bool refuse_kill = true;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&refuse_kill](const CommandRequest& command,
                     const Server&) -> std::optional<Forwarding::Answer> {
        if (refuse_kill && names(command, "kill-pane")) {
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

  refuse_kill = false;
  const auto closed = program->close();
  EXPECT_TRUE(closed.has_value()) << closed.error().diagnostic;
  EXPECT_FALSE(program->open());
  EXPECT_FALSE(real.pane(pane).has_value());
}

TEST(Program, AProgramTmuxCannotStartLeavesNoPaneBehind) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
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

TEST(Program, WhatCannotBeStartedIsRefusedBeforeAnythingIsSent) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const auto executor = std::make_shared<Forwarding>(real);
  const Server server = over(executor, running(real));

  const std::vector<std::pair<std::string_view, ProgramOptions>> refused{
      {"no executable", ProgramOptions{}},
      {"an empty executable", ProgramOptions{.argv = {"", "argument"}}},
      {"a NUL byte", ProgramOptions{.argv = {"sh", std::string{"a\0b", 3}}}},
      {"a lone name starting with a dash", ProgramOptions{.argv = {"-sh"}}},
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

  // The control: the same transport starts a program it is given properly.
  auto program = server.run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 7);
  EXPECT_GT(executor->calls, 0);
}

TEST(Program, PsmuxIsRefusedBeforeAnythingIsSent) {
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
TEST(Program, ASignalIsReadHoweverTheServersPlatformNamesIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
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
          answer->erase(answer->rfind('|') + 1U);
          *answer += spelled + "\n";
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

// tmux before 3.6 built with libutempter can miss a program's exit until
// another child ends. No daemon shows it on demand, so the read is rewritten.
TEST(Program, AnExitTmuxMissedIsCollectedByALaterRead) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  int missed = 0;
  int prompts = 0;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&missed, &prompts](const CommandRequest& command,
                          const Server& forward) -> std::optional<Forwarding::Answer> {
        if (names(command, "run-shell")) {
          ++prompts;
          return std::nullopt;
        }
        if (missed == 0 || !names(command, "pane_dead_status")) {
          return std::nullopt;
        }
        auto answer = forward.run(command);
        if (answer.has_value()) {
          --missed;
          const std::size_t signal = answer->rfind('|');
          answer->erase(answer->rfind('|', signal - 1U) - 1U);
          *answer += "1||\n";
        }
        return answer;
      });

  struct Daemon {
    std::string_view release;
    bool prompted;
  };
  for (const Daemon& daemon :
       {Daemon{"3.3a", true}, Daemon{"3.5a", true}, Daemon{"3.6", false}}) {
    SCOPED_TRACE(daemon.release);
    const auto version = libtmux::parse_version("tmux " + std::string{daemon.release});
    ASSERT_TRUE(version.has_value());
    const Server server = over(executor, *version);
    auto program = server.run_program({"sh", "-c", "exit 7"});
    ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
    ASSERT_EQ(ended(*program).exit_status, 7);

    prompts = 0;
    missed = 1;
    const auto unread = program->status();
    ASSERT_TRUE(unread.has_value()) << unread.error().diagnostic;
    EXPECT_EQ(unread->state, ProgramState::running);
    EXPECT_EQ(prompts, daemon.prompted ? 1 : 0);

    missed = 2;
    const auto waited = program->wait({.timeout = kPatience});
    ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
    EXPECT_EQ(waited->exit_status, 7);
    EXPECT_EQ(prompts, daemon.prompted ? 3 : 0);
  }
}

// The job that signals is not waited for: the same tmux can miss that job's
// exit while it closes the pane of the program the job ended.
TEST(Program, TerminatingDoesNotWaitForTheJobThatSignals) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  int waited_for = 0;
  int started = 0;
  const auto executor = std::make_shared<Forwarding>(
      real,
      [&waited_for, &started](const CommandRequest& command,
                              const Server&) -> std::optional<Forwarding::Answer> {
        if (names(command, "kill -s")) {
          const auto arguments = command.arguments();
          const bool detached =
              std::ranges::any_of(arguments, [](const libtmux::CommandArgument& one) {
                return one.value() == "-b";
              });
          ++(detached ? started : waited_for);
        }
        return std::nullopt;
      });
  const Server server = over(executor, running(real));
  auto program = server.run_program({"sleep", "600"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  ASSERT_TRUE(program->terminate().has_value());
  EXPECT_EQ(ended(*program).signal, SIGTERM);
  EXPECT_EQ(started, 1);
  EXPECT_EQ(waited_for, 0);
}

// The floor is the release this needs, so the refusal is the floor's own: the
// daemon's release decides, before the first command is sent.
TEST(ProgramFloor, ADaemonBelowTheFloorIsRefusedAndNoPaneIsMade) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server real = connect(*fixture);
  const std::string panes_before = panes_of(real);
  const std::string sessions_before = sessions_of(real);

  for (const std::string_view release : {"3.3", "3.2a", "2.9a"}) {
    SCOPED_TRACE(release);
    const auto version = libtmux::parse_version("tmux " + std::string{release});
    ASSERT_TRUE(version.has_value());
    const auto executor = std::make_shared<Forwarding>(real);
    const Server old = over(executor, *version);

    const auto refused = old.run_program({"sh", "-c", "exit 7"});
    ASSERT_FALSE(refused.has_value()) << "a pane was made on a daemon below the floor";
    EXPECT_EQ(refused.error().kind, FailureKind::unsupported)
        << refused.error().diagnostic;
    EXPECT_EQ(refused.error().delivery, DeliveryStatus::not_started);
    libtmux::test::rejected::expect_floor_and_remedy(refused.error().diagnostic);
    EXPECT_EQ(executor->calls, 0) << "nothing reached tmux";
  }
  EXPECT_EQ(panes_of(real), panes_before);
  EXPECT_EQ(sessions_of(real), sessions_before);

  // The control: at the floor the same transport runs the program.
  const auto executor = std::make_shared<Forwarding>(real);
  const Server floor = over(executor, libtmux::kMinimumSupported);
  auto program = floor.run_program({"sh", "-c", "exit 7"});
  ASSERT_TRUE(program.has_value()) << program.error().diagnostic;
  EXPECT_EQ(ended(*program).exit_status, 7);
}

// The same refusal when the release is the daemon's own answer to the probe,
// from a client that would qualify.
TEST(ProgramFloor, ADaemonAnsweringBelowTheFloorIsRefused) {
  for (const std::string release : {"3.3", "3.2a"}) {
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

    const auto refused = server->run_program({"sh", "-c", "exit 7"});
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, FailureKind::unsupported)
        << refused.error().diagnostic;
    EXPECT_EQ(refused.error().delivery, DeliveryStatus::not_started);
    libtmux::test::rejected::expect_floor_and_remedy(refused.error().diagnostic);
  }
}

} // namespace
