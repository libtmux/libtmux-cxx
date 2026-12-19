// A transport a caller supplies, reached through the public headers alone.
//
// `BackendKind::custom` named this from the first release and nothing could
// reach it. What makes the case concrete is control mode: a held-open
// connection answers a listing without launching anything, and
// `docs/design/control-transport.md` refuses it as a *general* command backend
// for reasons that do not touch listings. Exactly twelve tmux commands can
// return `CMD_RETURN_WAIT`, and no `list-*` is among them, so for that closed
// set a guarded block is a complete result.
//
// This file includes nothing from `src/`. That is the test: a consumer can
// write it.

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "libtmux/batch.hpp"
#include "libtmux/control.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/snapshot.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/scoped_server.hpp"
#include "libtmux/wait.hpp"
#include "support/descriptors.hpp"
#include "support/platform.hpp"
#include "support/standin.hpp"

namespace {

using libtmux::CommandFailure;
using libtmux::CommandRequest;
using libtmux::FailureKind;
using libtmux::Server;
using libtmux::Version;

// Echoes its last argument back in the failure it returns, as a transport that
// quotes the command it could not run does.
class EchoingExecutor final : public libtmux::CommandExecutor {
public:
  explicit EchoingExecutor(bool fail) : fail_{fail} {}

  [[nodiscard]] libtmux::expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds>,
      std::optional<std::size_t>) const override {
    if (!fail_) {
      return std::string{};
    }
    return libtmux::unexpected(
        CommandFailure{.kind = FailureKind::refused,
                       .delivery = libtmux::DeliveryStatus::replied,
                       .exit_code = 1,
                       .diagnostic = "executor says bad arg " + command.argv().back()});
  }

private:
  bool fail_;
};

// What an observer wrote down about one command.
struct Observed {
  std::string command;
  std::vector<std::string> argv;
  std::optional<std::string> failure;
};

[[nodiscard]] libtmux::CommandObserver record(std::vector<Observed>& into) {
  return [&into](const libtmux::CommandReport& report) {
    into.push_back(Observed{
        .command = std::string{report.command},
        .argv = {report.argv.begin(), report.argv.end()},
        .failure = report.failure == nullptr
                       ? std::nullopt
                       : std::optional<std::string>{report.failure->diagnostic}});
  };
}

// Answers a fixed script, so the seam can be tested without any tmux at all.
class ScriptedExecutor final : public libtmux::CommandExecutor {
public:
  explicit ScriptedExecutor(std::string reply) : reply_{std::move(reply)} {}

  [[nodiscard]] libtmux::expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds>,
      std::optional<std::size_t>) const override {
    const std::lock_guard held{mutex_};
    seen_.push_back(command.argv());
    return reply_;
  }

  [[nodiscard]] std::vector<std::vector<std::string>> seen() const {
    const std::lock_guard held{mutex_};
    return seen_;
  }

private:
  std::string reply_;
  mutable std::mutex mutex_;
  mutable std::vector<std::vector<std::string>> seen_;
};

// The real case: every listing goes over one held-open control connection.
class ControlExecutor final : public libtmux::CommandExecutor {
public:
  ControlExecutor(libtmux::Connection connection, const Server& fallback)
      : connection_{std::move(connection)}, fallback_{fallback} {}

  [[nodiscard]] libtmux::expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const override {
    if (!listing(command)) {
      return fallback_.run(command, timeout, output_limit);
    }

    libtmux::ControlRequest request;
    request.group.push_back(libtmux::ControlCommand{.argv = command.argv()});

    const std::lock_guard held{mutex_};
    auto result =
        connection_.execute(std::move(request), std::chrono::steady_clock::now() +
                                                    std::chrono::seconds{10});
    if (result.connection_error.has_value() || result.blocks.empty()) {
      // An alias could have replaced the listing with something that defers.
      // Failing closed to the launching path keeps the answer right and costs
      // only the launch this was trying to avoid.
      return fallback_.run(command, timeout, output_limit);
    }
    const libtmux::ControlBlock& block = result.blocks.front();
    if (block.terminal == libtmux::ControlTerminal::error) {
      return libtmux::unexpected(
          CommandFailure{.kind = FailureKind::refused,
                         .delivery = libtmux::DeliveryStatus::replied,
                         .exit_code = 1,
                         .diagnostic = "tmux refused it on the control wire"});
    }
    ++over_the_wire_;
    std::string answer;
    answer.reserve(block.body.size());
    for (const std::byte byte : block.body) {
      answer.push_back(static_cast<char>(byte));
    }
    return answer;
  }

  [[nodiscard]] int over_the_wire() const noexcept { return over_the_wire_; }

private:
  // The closed set a guarded block answers completely.
  [[nodiscard]] static bool listing(const CommandRequest& command) {
    if (command.empty()) {
      return false;
    }
    const std::string& verb = command.arguments().front().value();
    return verb == "list-sessions" || verb == "list-windows" || verb == "list-panes" ||
           verb == "list-clients" || verb == "list-buffers" || verb == "list-commands";
  }

  mutable std::mutex mutex_;
  mutable libtmux::Connection connection_;
  Server fallback_;
  mutable int over_the_wire_{};
};

TEST(ExecutorSeam, AServerRunsWhateverTransportItIsGiven) {
  auto executor = std::make_shared<ScriptedExecutor>("");
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .socket_path = "/nowhere",
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  EXPECT_EQ(server->socket_path(), "/nowhere");
  EXPECT_EQ(server->capabilities().backend, libtmux::BackendKind::custom);
  EXPECT_TRUE(
      server->capabilities().supports(libtmux::ServerFeature::exact_inspection));

  const auto version = server->tmux_version();
  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  EXPECT_EQ(version->major, 3U);

  // An empty listing is an empty listing, not a failure.
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_TRUE(sessions->empty());

  ASSERT_FALSE(executor->seen().empty());
  EXPECT_EQ(executor->seen().front().front(), "list-sessions");
}

// A batch reaches the transport, flattened. There is no second method to
// implement, which is the point of the narrow seam — but the separators are
// the transport's to carry, and one that dropped them would turn a fail-fast
// group into a single command whose later words read as arguments.
TEST(ExecutorSeam, ABatchArrivesAsOneRequestCarryingItsSeparators) {
  auto executor = std::make_shared<ScriptedExecutor>("");
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  libtmux::CommandBatch batch;
  ASSERT_TRUE(batch.add(CommandRequest{"rename-window", "-t", "@1", "first"}));
  ASSERT_TRUE(batch.add(CommandRequest{"rename-window", "-t", "@2", "second"}));
  ASSERT_TRUE(server->run_batch(batch).has_value());

  const auto seen = executor->seen();
  ASSERT_EQ(seen.size(), 1U) << "a batch is one call, not one call per command";
  const auto& argv = seen.front();
  EXPECT_EQ(std::ranges::count(argv, std::string{libtmux::kCommandSeparator}), 1);
  ASSERT_GE(argv.size(), 5U);
  EXPECT_EQ(argv.front(), "rename-window");
  EXPECT_EQ(argv.at(4), std::string{libtmux::kCommandSeparator});
}

// A command written by hand meets the gates its typed counterpart meets, on a
// transport the library did not launch as on one it did: the executor is told
// nothing of a command the declared release cannot take safely.
TEST(ExecutorSeam, ALiteralCommandMeetsTheGatesOfTheDeclaredRelease) {
  const auto over = [](Version version) {
    auto executor = std::make_shared<ScriptedExecutor>("");
    auto server =
        Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                                .version = version});
    EXPECT_TRUE(server.has_value());
    return std::pair{executor, *std::move(server)};
  };

  const auto [old_executor, old_server] =
      over(Version{.major = 3, .minor = 3, .revision = 1});
  for (const std::vector<std::string>& argv :
       {std::vector<std::string>{"delete-b", "-b", "missing"},
        std::vector<std::string>{"setb", "-b", "missing", "-n", "renamed"},
        std::vector<std::string>{"selectl", "main-vertical-mirrored"}}) {
    const auto refused = old_server.run(argv);
    ASSERT_FALSE(refused.has_value()) << argv.front();
    EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started)
        << argv.front();
  }
  EXPECT_TRUE(old_executor->seen().empty()) << "a refused command is never sent";
  EXPECT_TRUE(old_server.run({"rename-window", "-t", "@1", "a.b"}).has_value());

  const auto [new_executor, new_server] = over(Version{.major = 3, .minor = 7});
  for (const std::vector<std::string>& argv :
       {std::vector<std::string>{"renamew", "-t", "@1", "a.b"},
        std::vector<std::string>{"break-p", "-d"}}) {
    const auto refused = new_server.run(argv);
    ASSERT_FALSE(refused.has_value()) << argv.front();
    EXPECT_EQ(refused.error().kind, FailureKind::validation) << argv.front();
  }
  EXPECT_TRUE(new_server.run({"delete-buffer", "-b", "missing"}).has_value());
}

// An attach needs a route back to this exact server, and a caller-supplied
// transport has not given one. Refusing says so; building an argv from the
// empty selector this backend reports would attach to whatever tmux finds.
TEST(ExecutorSeam, AttachIsRefusedRatherThanGuessedAt) {
  // One session row, in the separated form a listing answers with.
  std::string row;
  for (const std::string_view value : {"$0", "work", "1", "1", "/tmp", "0", "", "0"}) {
    row += value;
    row += libtmux::kFormatSeparator;
  }
  auto executor = std::make_shared<ScriptedExecutor>(row + "\n");
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);

  const auto attach = sessions->front().attach_command();
  ASSERT_FALSE(attach.has_value()) << "an executor cannot promise an attach route";
  EXPECT_EQ(attach.error().kind, FailureKind::unsupported);
  EXPECT_EQ(attach.error().delivery, libtmux::DeliveryStatus::not_started);
}

// A server that dies mid-wait answers the capture with "no server running" and
// is too slow to answer the liveness probe. The capture's own words are the
// proof; waiting on a probe that times out would hand the raw failure back.
//
// The same executor also fails the capture with a diagnostic that does not name
// the server, to show the probe still decides for those.
class DyingServerExecutor final : public libtmux::CommandExecutor {
public:
  DyingServerExecutor() = default;
  DyingServerExecutor(std::string capture_diagnostic,
                      std::optional<std::string> probe_answer,
                      std::optional<std::string> final_capture = std::nullopt)
      : capture_diagnostic_{std::move(capture_diagnostic)},
        probe_answer_{std::move(probe_answer)},
        final_capture_{std::move(final_capture)} {}

  [[nodiscard]] libtmux::expected<std::string, CommandFailure>
  run(const CommandRequest& command, std::optional<std::chrono::milliseconds>,
      std::optional<std::size_t>) const override {
    const std::lock_guard held{mutex_};
    const auto argv = command.argv();
    if (argv.front() == "capture-pane") {
      if (captures_++ == 0) {
        return std::string{"booting\n"};
      }
      if (captures_ == 2 && final_capture_) {
        return *final_capture_;
      }
      return libtmux::unexpected(
          CommandFailure{.kind = FailureKind::refused,
                         .delivery = libtmux::DeliveryStatus::replied,
                         .exit_code = 1,
                         .diagnostic = capture_diagnostic_});
    }
    if (argv.back() == "#{pane_id}") {
      ++probes_;
      if (probe_answer_) {
        return *probe_answer_ + "\n";
      }
      return libtmux::unexpected(CommandFailure{.kind = FailureKind::timeout,
                                                .diagnostic = "probe timed out"});
    }
    if (argv.back() == "#{cursor_y} #{pane_height}") {
      return std::string{"0 24\n"};
    }
    std::string row;
    for (const std::string_view value : {"%1", "work"}) {
      row += value;
      row += libtmux::kFormatSeparator;
    }
    return row + "\n";
  }

  [[nodiscard]] int probes() const {
    const std::lock_guard held{mutex_};
    return probes_;
  }

private:
  std::string capture_diagnostic_{
      "no server running on /tmp/gone/socket (running: capture-pane)"};
  std::optional<std::string> probe_answer_;
  std::optional<std::string> final_capture_;
  mutable std::mutex mutex_;
  mutable int captures_{};
  mutable int probes_{};
};

TEST(ExecutorSeam, AWaitEndsAsPaneDiedWhenTheCaptureFindsNoServer) {
  auto executor = std::make_shared<DyingServerExecutor>();
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  libtmux::WaitOptions options;
  options.timeout = std::chrono::seconds{20};
  options.poll_interval = std::chrono::milliseconds{5};
  const auto waited = server->wait_for_text("%1", "never printed", options);

  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
  EXPECT_TRUE(waited->pane_died());
  EXPECT_EQ(waited->outcome, libtmux::WaitOutcome::pane_died);
  EXPECT_FALSE(waited->timed_out());
  EXPECT_EQ(waited->text, "booting\n");
  ASSERT_TRUE(waited->reason.has_value());
  EXPECT_NE(waited->reason->find("no server running"), std::string::npos);
  EXPECT_EQ(executor->probes(), 0) << "the capture's own words were proof enough";
}

// tmux words a server that died under a command as "server exited
// unexpectedly" and names no socket, so it is a second spelling of "gone".
TEST(ExecutorSeam, AWaitEndsAsPaneDiedWhenTheServerExitedUnderTheCapture) {
  auto executor =
      std::make_shared<DyingServerExecutor>("server exited unexpectedly", std::nullopt);
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  libtmux::WaitOptions options;
  options.timeout = std::chrono::seconds{20};
  options.poll_interval = std::chrono::milliseconds{5};
  const auto waited = server->wait_for_text("%1", "never printed", options);

  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
  EXPECT_TRUE(waited->pane_died());
  EXPECT_EQ(waited->outcome, libtmux::WaitOutcome::pane_died);
  EXPECT_EQ(waited->reason, "server exited unexpectedly");
  EXPECT_EQ(executor->probes(), 0) << "the capture's own words were proof enough";
}

TEST(ExecutorSeam, AWaitDistinguishesAnInterruptedCaptureFromABlankPane) {
  for (const std::string& reply : {std::string{}, std::string{"\n"}}) {
    SCOPED_TRACE(reply.empty() ? "interrupted command" : "blank pane");
    auto executor = std::make_shared<DyingServerExecutor>("server exited unexpectedly",
                                                          std::string{}, reply);
    auto server =
        Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                                .version = libtmux::Version{.major = 3, .minor = 4}});
    ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

    libtmux::WaitOptions options;
    options.poll_interval = std::chrono::milliseconds{0};
    const auto waited = server->wait_for_text("%1", "never printed", options);

    ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
    EXPECT_TRUE(waited->pane_died());
    EXPECT_FALSE(waited->timed_out());
    EXPECT_EQ(waited->text, reply.empty() ? "booting\n" : "\n");
  }
}

// A capture that fails without naming the server says nothing about the server.
// When the probe shows the pane is alive, the failure is the caller's to see.
TEST(ExecutorSeam, AWaitKeepsACaptureFailureThatDoesNotNameTheServer) {
  auto executor =
      std::make_shared<DyingServerExecutor>("can't find pane: %1", std::string{"%1"});
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  libtmux::WaitOptions options;
  options.timeout = std::chrono::seconds{20};
  options.poll_interval = std::chrono::milliseconds{5};
  const auto waited = server->wait_for_text("%1", "never printed", options);

  ASSERT_FALSE(waited.has_value())
      << "a live server's capture failure is not pane_died";
  EXPECT_EQ(waited.error().kind, FailureKind::refused);
  EXPECT_NE(waited.error().diagnostic.find("can't find pane"), std::string::npos);
  EXPECT_EQ(executor->probes(), 1) << "only the probe can say whether the pane is gone";
}

TEST(ExecutorSeam, NoExecutorIsRefusedRatherThanDereferenced) {
  const auto server = Server::over(nullptr);
  ASSERT_FALSE(server.has_value());
  EXPECT_EQ(server.error().kind, FailureKind::validation);
  EXPECT_EQ(server.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST(ExecutorSeam, AnArgumentMarkedSensitiveIsRedactedFromWhatAFailureReports) {
  constexpr std::string_view secret = "example-secret-value";
  std::vector<Observed> observed;
  auto server = Server::over(
      std::make_shared<EchoingExecutor>(true),
      libtmux::ExecutorOptions{.implementation = libtmux::ServerImplementation::tmux,
                               .version = Version{3, 4, 0}},
      record(observed));
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  CommandRequest request{"set-environment", "TOKEN"};
  request.push_back(libtmux::CommandArgument::sensitive(std::string{secret}));
  const auto result = server->run(request);

  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().diagnostic.find(secret), std::string::npos)
      << result.error().diagnostic;
  EXPECT_EQ(libtmux::to_string(result.error()).find(secret), std::string::npos)
      << libtmux::to_string(result.error());
  EXPECT_EQ(result.error().diagnostic, "executor says bad arg [REDACTED]");

  ASSERT_EQ(observed.size(), 1U);
  const Observed& report = observed.front();
  EXPECT_EQ(report.command, "set-environment TOKEN [REDACTED]");
  EXPECT_EQ(report.argv,
            (std::vector<std::string>{"set-environment", "TOKEN", "[REDACTED]"}));
  ASSERT_TRUE(report.failure.has_value());
  EXPECT_EQ(*report.failure, result.error().diagnostic);
}

TEST(ExecutorSeam, AnArgumentMarkedSensitiveIsRedactedFromASuccessfulReport) {
  std::vector<Observed> observed;
  auto server = Server::over(
      std::make_shared<EchoingExecutor>(false),
      libtmux::ExecutorOptions{.implementation = libtmux::ServerImplementation::tmux,
                               .version = Version{3, 4, 0}},
      record(observed));
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  // Non-colliding secrets keep the placeholder for the marked range only.
  const std::string non_colliding{"NAME=secret-value"};
  CommandRequest clean_request{"set-environment", "-g"};
  clean_request.push_back(
      libtmux::CommandArgument::sensitive_range(non_colliding, 5U, 12U));
  ASSERT_TRUE(server->run(clean_request).has_value());

  ASSERT_EQ(observed.size(), 1U);
  EXPECT_EQ(observed.back().argv,
            (std::vector<std::string>{"set-environment", "-g", "NAME=[REDACTED]"}));
  EXPECT_FALSE(observed.back().failure.has_value());

  // Marker-substring secrets clear the placeholder so argv cannot echo the
  // secret inside `[REDACTED]`, matching `rendered_command`.
  const std::string colliding{"NAME=RED"};
  CommandRequest request{"set-environment", "-g"};
  request.push_back(libtmux::CommandArgument::sensitive_range(colliding, 5U, 3U));
  ASSERT_TRUE(server->run(request).has_value());

  ASSERT_EQ(observed.size(), 2U);
  EXPECT_EQ(observed.back().argv,
            (std::vector<std::string>{"set-environment", "-g", "NAME="}));
  EXPECT_FALSE(observed.back().failure.has_value());
}

TEST(ExecutorSeam, ListingsOverAControlConnectionMatchTheLaunchingPath) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const std::string socket = fixture->socket_path().string();

  auto launching = Server::at_socket_path(socket);
  ASSERT_TRUE(launching.has_value());
  const auto sessions = launching->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_TRUE(sessions->at(0).new_window("alpha").has_value());
  ASSERT_TRUE(sessions->at(0).new_window("beta").has_value());

  libtmux::ConnectionOptions options;
  options.socket_path = socket;
  options.session_name = std::string{sessions->at(0).name()};
  auto connection = libtmux::Connection::connect(std::move(options));
  ASSERT_TRUE(connection.has_value()) << connection.error().message;

  auto executor = std::make_shared<ControlExecutor>(*std::move(connection), *launching);
  auto over_control =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .socket_path = socket,
                              .version = libtmux::Version{.major = 3, .minor = 7}});
  ASSERT_TRUE(over_control.has_value()) << over_control.error().diagnostic;

  const auto expected_windows = launching->windows();
  ASSERT_TRUE(expected_windows.has_value()) << expected_windows.error().diagnostic;
  const auto actual_windows = over_control->windows();
  ASSERT_TRUE(actual_windows.has_value()) << actual_windows.error().diagnostic;

  ASSERT_EQ(actual_windows->size(), expected_windows->size());
  for (std::size_t row = 0; row < actual_windows->size(); ++row) {
    EXPECT_EQ(actual_windows->at(row).id().str(), expected_windows->at(row).id().str());
    EXPECT_EQ(actual_windows->at(row).name(), expected_windows->at(row).name());
    EXPECT_EQ(actual_windows->at(row).index(), expected_windows->at(row).index());
  }

  const auto panes = over_control->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_EQ(panes->size(), 3U);

  // Both listings were answered on the wire rather than by a launch.
  EXPECT_GE(executor->over_the_wire(), 2);

  // Anything outside the closed set still reaches tmux the launching way.
  const auto renamed = actual_windows->front().rename("gamma");
  ASSERT_TRUE(renamed.has_value()) << renamed.error().diagnostic;
  const auto after = over_control->windows();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_EQ(after->front().name(), "gamma");
}

using libtmux::test::counted_tmux;
using libtmux::test::CountedTmux;

TEST(ControlBackedServer, AnExpiredWriterWaitCannotLaunchTheCommand) {
  using namespace std::chrono_literals;
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  LIBTMUX_SKIP_WITHOUT_PROCFS("the private control client's pending input");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto tmux = counted_tmux(fixture->socket_path().parent_path());
  auto server =
      Server::at_socket_path(fixture->socket_path(), {}, {.tmux_binary = tmux.proxy});
  ASSERT_TRUE(server.has_value());
  auto controlled = server->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
  const auto client = server->run({"list-clients", "-F", "#{client_pid}"});
  ASSERT_TRUE(client.has_value()) << client.error().diagnostic;
  const auto client_pid = std::stoll(*client);
  ASSERT_TRUE(controlled->run({"display-message", "-p", "ready"}).has_value());
  tmux.reset();

  const auto daemon = fixture->server_pid();
  ASSERT_GT(daemon, 0);
  struct Resume {
    int daemon;
    ~Resume() { static_cast<void>(::kill(daemon, SIGCONT)); }
  } resume{daemon};
  ASSERT_EQ(::kill(daemon, SIGSTOP), 0);
  auto holder = std::async(std::launch::async, [&] {
    return controlled->run(
        {"set-option", "-g", "@holding", std::string(256U * 1024U, 'x')}, 3s);
  });
  const auto limit = std::chrono::steady_clock::now() + 2s;
  while (libtmux::test::queued_child_stdin_bytes(client_pid).value_or(0) == 0 &&
         std::chrono::steady_clock::now() < limit) {
    std::this_thread::sleep_for(1ms);
  }
  const auto queued = libtmux::test::queued_child_stdin_bytes(client_pid);
  const auto result =
      controlled->run({"set-option", "-g", "@after-deadline", "changed"}, 100ms);
  const auto fallback_launches = tmux.launches();
  ASSERT_EQ(::kill(daemon, SIGCONT), 0);
  holder.wait();

  ASSERT_GT(queued.value_or(0), 0);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().kind, libtmux::FailureKind::timeout);
  EXPECT_EQ(result.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(fallback_launches, 0);
  EXPECT_FALSE(server->run({"show-options", "-gv", "@after-deadline"}).has_value());
}

// What `over_control` is for: the typed surface over held-open clients, and
// the same answers as launching. Counted, because a timing proves nothing
// about which path ran.
TEST(ControlBackedServer, BuildsAWindowWithoutLaunchingTmux) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const CountedTmux tmux = counted_tmux(fixture->socket_path().parent_path());
  auto launching = Server::at_socket_path(fixture->socket_path().string(), {},
                                          {.tmux_binary = tmux.proxy});
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
  EXPECT_EQ(controlled->capabilities().backend, libtmux::BackendKind::control);

  tmux.reset();
  auto sessions = controlled->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_FALSE(sessions->empty());
  auto window = sessions->front().new_window({.name = "work"});
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  for (int split = 0; split < 5; ++split) {
    const auto pane = window->split();
    ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;
    EXPECT_TRUE(pane->id().str().starts_with('%'))
        << "the -P answer parsed as a pane id";
    ASSERT_TRUE(window->select_layout("tiled").has_value());
  }
  ASSERT_TRUE(window->rename("built").has_value());
  const auto panes = controlled->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_EQ(tmux.launches(), 0) << "every command here tmux answers inside its block";

  const auto launched = launching->panes();
  ASSERT_TRUE(launched.has_value()) << launched.error().diagnostic;
  ASSERT_EQ(panes->size(), launched->size());
  EXPECT_EQ(panes->size(), 7U);
  for (std::size_t index = 0; index < panes->size(); ++index) {
    EXPECT_EQ((*panes)[index].id().str(), (*launched)[index].id().str());
  }
  const auto renamed = controlled->window(window->id().str());
  ASSERT_TRUE(renamed.has_value()) << renamed.error().diagnostic;
  EXPECT_EQ(renamed->name(), "built");
}

// A command tmux can finish after its block has ended is launched, so the
// answer is the finished one. Over the wire this would read as done while the
// shell was still running.
TEST(ControlBackedServer, LaunchesWhatTmuxMayLeaveRunning) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const CountedTmux tmux = counted_tmux(fixture->socket_path().parent_path());
  auto launching = Server::at_socket_path(fixture->socket_path().string(), {},
                                          {.tmux_binary = tmux.proxy});
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  const auto version = launching->tmux_version();
  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;

  tmux.reset();
  const auto finished = controlled->run({"run-shell", "sleep 0.2; printf finished"});
  ASSERT_TRUE(finished.has_value()) << finished.error().diagnostic;
  // Before tmux 3.5, cmd-run-shell.c's cmd_run_shell_print returned without
  // writing when it found no window pane, which is exactly what happens once
  // a control client already holds the session's active pane -- restored in
  // fb37d52d. Below that floor the launch still runs and completes, but the
  // CLI answers empty rather than the shell's output.
  if (*version >= Version{.major = 3, .minor = 5}) {
    EXPECT_EQ(*finished, "finished\n");
  }
  // The launching server checks the daemon on its first command, so that
  // launch is the probe and the command.
  EXPECT_EQ(tmux.launches(), 2);

  // An abbreviation could be anything once aliases are counted, so it launches.
  tmux.reset();
  EXPECT_TRUE(controlled->run({"lsw", "-t", fixture->session_name()}).has_value());
  EXPECT_EQ(tmux.launches(), 1);
}

// A failure reads as the one a launch gives, so the typed layer classifies it
// the same way whichever path answered.
TEST(ControlBackedServer, RefusesInTheShapeALaunchDoes) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  auto launching = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;

  const CommandRequest missing{"split-window", "-t", "%999"};
  const auto wire = controlled->run(missing);
  const auto launched = launching->run(missing);
  ASSERT_FALSE(wire.has_value());
  ASSERT_FALSE(launched.has_value());
  EXPECT_EQ(wire.error().kind, launched.error().kind);
  EXPECT_EQ(wire.error().delivery, launched.error().delivery);
  EXPECT_EQ(wire.error().exit_code, launched.error().exit_code);
  EXPECT_EQ(wire.error().diagnostic, launched.error().diagnostic);
}

// The control transport quotes every argument, so a `;` that is data needs no
// escape there; what it needs is to be told apart from a batch's separator.
TEST(ControlBackedServer, DeliversALoneSeparatorAndATrailingOneAsText) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  auto launching = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
  ASSERT_EQ(controlled->capabilities().backend, libtmux::BackendKind::control);

  const auto session = controlled->session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  const auto window = session->new_window({.name = "echo", .shell_command = "cat"});
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value() && !panes->empty());
  const libtmux::Pane& pane = panes->front();

  for (const std::string_view text : {"C;", ";", "D"}) {
    ASSERT_TRUE(pane.send_text(text).has_value()) << text;
  }
  ASSERT_TRUE(pane.send_key("Enter").has_value());

  std::string captured;
  for (int attempt = 0; attempt < 200; ++attempt) {
    const auto text = pane.capture();
    captured = text.has_value() ? *text : std::string{};
    if (std::ranges::count(captured, 'D') >= 2) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  EXPECT_NE(captured.find("C;;D"), std::string::npos) << captured;

  // Two commands in one group: the data stays in its command, and the
  // separator still splits them.
  libtmux::CommandBatch batch;
  ASSERT_TRUE(batch.add({"set-option", "-g", "@first", ";"}));
  ASSERT_TRUE(batch.add({"set-option", "-g", "@second", "kept;"}));
  ASSERT_TRUE(controlled->run_batch(batch).has_value());
  const auto first = launching->run({"show-options", "-gv", "@first"});
  ASSERT_TRUE(first.has_value()) << first.error().diagnostic;
  EXPECT_EQ(*first, ";\n");
  const auto second = launching->run({"show-options", "-gv", "@second"});
  ASSERT_TRUE(second.has_value()) << second.error().diagnostic;
  EXPECT_EQ(*second, "kept;\n");
}

// Each client is attached, so a caller counting clients sees them.
TEST(ControlBackedServer, SpreadsCommandsOverTheClientsItWasAskedFor) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  auto launching = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name(), 4U);
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
  const auto clients = controlled->clients();
  ASSERT_TRUE(clients.has_value()) << clients.error().diagnostic;
  EXPECT_EQ(clients->size(), 4U);
  for (int attempt = 0; attempt < 8; ++attempt) {
    EXPECT_TRUE(controlled->sessions().has_value());
  }
  EXPECT_FALSE(launching->over_control(fixture->session_name(), 0U).has_value());
}

// tmux quotes the target it could not find, so the failure a control client
// returns holds the value of a sensitive argument unless it is redacted.
TEST(ControlBackedServer, RedactsASensitiveArgumentFromTheFailureAndTheReport) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  constexpr std::string_view secret = "example-secret-window";
  std::vector<Observed> observed;
  auto launching =
      Server::at_socket_path(fixture->socket_path().string(), record(observed));
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;

  CommandRequest request{"select-window", "-t"};
  request.push_back(libtmux::CommandArgument::sensitive(std::string{secret}));
  const auto result = controlled->run(request);

  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().kind, FailureKind::refused);
  EXPECT_NE(result.error().diagnostic.find("[REDACTED]"), std::string::npos)
      << result.error().diagnostic;
  EXPECT_EQ(result.error().diagnostic.find(secret), std::string::npos)
      << result.error().diagnostic;
  const Observed* seen = nullptr;
  for (const Observed& each : observed) {
    EXPECT_EQ(each.command.find(secret), std::string::npos) << each.command;
    for (const std::string& argument : each.argv) {
      EXPECT_NE(argument, secret);
    }
    if (each.failure.has_value()) {
      EXPECT_EQ(each.failure->find(secret), std::string::npos) << *each.failure;
      seen = &each;
    }
  }
  ASSERT_NE(seen, nullptr) << "no report carried the failure";
  EXPECT_EQ(seen->argv,
            (std::vector<std::string>{"select-window", "-t", "[REDACTED]"}));
}

TEST(ControlBackedServer, PreservesUnlimitedWaitForOverControlMode) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  // Short policy timeout proves the launching backend does not impose
  // policy().timeout on an explicit unbounded `wait_for`.
  auto launching = Server::at_socket_path(
      fixture->socket_path().string(), {},
      libtmux::ExecutionPolicy{.timeout = std::chrono::milliseconds{150}});
  ASSERT_TRUE(launching.has_value()) << launching.error().diagnostic;
  auto controlled = launching->over_control(fixture->session_name());
  ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;

  auto signaller_server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(signaller_server.has_value()) << signaller_server.error().diagnostic;

  const std::string channel{"unlimited-control-wait"};
  std::thread signaller{[&] {
    std::this_thread::sleep_for(std::chrono::milliseconds{400});
    if (!signaller_server->signal(channel).has_value()) {
      static_cast<void>(signaller_server->kill());
    }
  }};
  const auto waited = controlled->wait_for(channel);
  signaller.join();
  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
}

} // namespace
