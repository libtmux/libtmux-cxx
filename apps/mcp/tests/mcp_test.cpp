#include "libtmux/testing/capabilities.hpp"
#include "libtmux_consumers/mcp.hpp"

#include "libtmux/testing/environment_guard.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "backend.hpp"
#include "libtmux/format.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/scoped_server.hpp"
#include "pane_input.hpp"
#include "support/rejected_daemon.hpp"
#include "tool_support.hpp"

namespace {

using libtmux::Server;
using libtmux::mcp::Arguments;
using libtmux::mcp::default_tools;
using libtmux::mcp::Effect;
using libtmux::mcp::FlatArguments;
using libtmux::mcp::InputControl;
using libtmux::mcp::InputSink;
using libtmux::mcp::NestedAuthority;
using libtmux::mcp::OutputClass;
using libtmux::mcp::OutputShape;
using libtmux::mcp::ProcessReach;
using libtmux::mcp::Sink;
using libtmux::mcp::StructuredValue;
using libtmux::mcp::ToolDefinition;
using libtmux::mcp::ToolOutput;
using libtmux::mcp::ToolRegistry;
using libtmux::mcp::ToolResult;
using libtmux::mcp::ToolSelection;
using libtmux::mcp::Toolset;

class DeadlineBackend final : public libtmux::detail::Backend {
public:
  explicit DeadlineBackend(std::chrono::milliseconds delay,
                           std::string capture = "visible text without the marker\n",
                           std::optional<libtmux::CommandFailure> capture_failure = {})
      : delay_{delay}, capture_{std::move(capture)},
        capture_failure_{std::move(capture_failure)} {}

  libtmux::expected<std::string, libtmux::CommandFailure>
  run(const libtmux::CommandRequest& command,
      std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t>) const override {
    timeouts_.push_back(timeout);
    if (timeout.has_value() && *timeout <= delay_) {
      std::this_thread::sleep_for(*timeout);
      return libtmux::unexpected(
          libtmux::CommandFailure{.kind = libtmux::FailureKind::timeout,
                                  .delivery = libtmux::DeliveryStatus::replied,
                                  .exit_code = -1,
                                  .diagnostic = "scripted timeout"});
    }
    std::this_thread::sleep_for(delay_);
    if (command.empty()) {
      return libtmux::unexpected(
          libtmux::CommandFailure{.kind = libtmux::FailureKind::validation,
                                  .delivery = libtmux::DeliveryStatus::not_started,
                                  .exit_code = 0,
                                  .diagnostic = "empty scripted command"});
    }
    const std::vector<std::string> argv = command.argv();
    if (argv.front() == "capture-pane") {
      if (capture_failure_.has_value()) {
        return libtmux::unexpected(*capture_failure_);
      }
      return capture_;
    }
    if (argv.front() == "display-message" &&
        argv.back().find("pane_id") != std::string::npos) {
      std::string row{"%1"};
      row += libtmux::kFormatSeparator;
      row += "mcp";
      row += libtmux::kFormatSeparator;
      row += '\n';
      return row;
    }
    if (argv.front() == "display-message" && argv.back() == "#{socket_path}") {
      return "\n";
    }
    return libtmux::unexpected(
        libtmux::CommandFailure{.kind = libtmux::FailureKind::validation,
                                .delivery = libtmux::DeliveryStatus::not_started,
                                .exit_code = 0,
                                .diagnostic = "unexpected scripted command"});
  }

  const std::vector<std::string>& connection() const noexcept override {
    return connection_;
  }

  libtmux::expected<libtmux::Version, libtmux::CommandFailure>
  version() const override {
    return libtmux::Version{.major = 3, .minor = 4};
  }

  [[nodiscard]] const std::vector<std::optional<std::chrono::milliseconds>>&
  timeouts() const noexcept {
    return timeouts_;
  }

private:
  std::chrono::milliseconds delay_;
  std::string capture_;
  std::optional<libtmux::CommandFailure> capture_failure_;
  std::vector<std::string> connection_;
  mutable std::vector<std::optional<std::chrono::milliseconds>> timeouts_;
};

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

class SelectedSocketReplacement final {
public:
  SelectedSocketReplacement(std::filesystem::path selected,
                            std::filesystem::path retained,
                            const std::filesystem::path& replacement)
      : selected_{std::move(selected)}, retained_{std::move(retained)} {
    removed_ = std::filesystem::remove(selected_, error_);
    if (error_ || !removed_) {
      if (!error_) {
        error_ = std::make_error_code(std::errc::no_such_file_or_directory);
      }
      return;
    }
    std::filesystem::create_hard_link(replacement, selected_, error_);
  }

  ~SelectedSocketReplacement() { static_cast<void>(restore()); }

  SelectedSocketReplacement(const SelectedSocketReplacement&) = delete;
  SelectedSocketReplacement& operator=(const SelectedSocketReplacement&) = delete;

  [[nodiscard]] const std::error_code& error() const noexcept { return error_; }

  [[nodiscard]] std::error_code restore() noexcept {
    if (!removed_) {
      return {};
    }
    std::error_code ignored;
    static_cast<void>(std::filesystem::remove(selected_, ignored));
    std::error_code restored;
    std::filesystem::create_hard_link(retained_, selected_, restored);
    if (!restored) {
      removed_ = false;
    }
    return restored;
  }

private:
  std::filesystem::path selected_;
  std::filesystem::path retained_;
  std::error_code error_;
  bool removed_{};
};

const std::string& string_field(const ToolOutput& output, std::string_view name) {
  return std::get<std::string>(output.structured.at(std::string{name}).value);
}

ToolRegistry all_tools() {
  auto built = default_tools();
  EXPECT_TRUE(built.has_value()) << built.error();
  return std::move(*built);
}

libtmux::mcp::detail::PaneInputEndpointIdentity
caller_endpoint(std::uintmax_t device = 1U, std::uintmax_t inode = 1U) {
  return {.device = device, .inode = inode};
}

std::string pane_input_row(std::string_view pane_id, std::string_view window_id,
                           std::string_view synchronized, std::string_view mode,
                           std::string_view dead, std::string_view command,
                           std::string_view input_off = "0",
                           std::string_view session_id = "$3",
                           std::string_view server_pid = "101",
                           std::string_view server_start_time = "1700000000",
                           std::string_view window_index = "0") {
  std::string row;
  for (const std::string_view value :
       {pane_id, window_id, session_id, server_pid, server_start_time, synchronized,
        mode, dead, input_off, window_index, command}) {
    row += value;
    row += libtmux::kFormatSeparator;
  }
  row += '\n';
  return row;
}

std::string pane_input_client_row(std::string_view control,
                                  std::string_view active_pane, std::string_view zoomed,
                                  std::string_view session_id = "$3",
                                  std::string_view window_id = "@3",
                                  std::string_view window_index = "0",
                                  std::string_view server_pid = "101",
                                  std::string_view server_start_time = "1700000000") {
  std::string row;
  for (const std::string_view value :
       {control, session_id, window_id, window_index, active_pane, zoomed, server_pid,
        server_start_time}) {
    row += value;
    row += libtmux::kFormatSeparator;
  }
  row += '\n';
  return row;
}

std::size_t occurrences(std::string_view text, std::string_view needle) {
  std::size_t count = 0U;
  std::size_t offset = 0U;
  while ((offset = text.find(needle, offset)) != std::string_view::npos) {
    ++count;
    offset += needle.size();
  }
  return count;
}

class ExecutableTree final {
public:
  ExecutableTree() {
    static std::atomic_uint64_t sequence{0U};
    root_ = std::filesystem::temp_directory_path() /
            ("libtmux-mcp-executable-" + std::to_string(++sequence));
    std::filesystem::create_directories(root_);
  }

  ~ExecutableTree() {
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  ExecutableTree(const ExecutableTree&) = delete;
  ExecutableTree& operator=(const ExecutableTree&) = delete;

  [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }

  [[nodiscard]] std::filesystem::path executable(std::string_view directory,
                                                 bool executable = true) const {
    const std::filesystem::path parent = root_ / directory;
    std::filesystem::create_directories(parent);
    const std::filesystem::path path = parent / "tmux";
    std::ofstream{path} << "fixture\n";
    std::filesystem::permissions(path,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::owner_write |
                                     (executable ? std::filesystem::perms::owner_exec
                                                 : std::filesystem::perms::none),
                                 std::filesystem::perm_options::replace);
    return path;
  }

private:
  std::filesystem::path root_;
};

TEST(McpToolsTmux, ListsTheSessionsOfARealServer) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto result = all_tools().call(connect(*fixture), "list_sessions", {});
  ASSERT_TRUE(result.has_value()) << result.error().message;
  const auto& sessions =
      std::get<StructuredValue::Array>(result->structured.at("sessions").value);
  ASSERT_EQ(sessions.size(), 1U);
  const auto& session = std::get<StructuredValue::Object>(sessions.front().value);
  EXPECT_EQ(std::get<std::string>(session.at("name").value), fixture->session_name());
}

TEST(McpToolsTmux, SeparatesACallerMistakeFromATmuxRefusal) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto tools = all_tools();

  const auto missing = tools.call(server, "capture_pane", {});
  ASSERT_FALSE(missing.has_value());
  EXPECT_TRUE(missing.error().caller_error);

  const auto unknown = tools.call(server, "no_such_tool", {});
  ASSERT_FALSE(unknown.has_value());
  EXPECT_TRUE(unknown.error().caller_error);

  const auto refused =
      tools.call(server, "capture_pane", Arguments{{"paneId", "%999"}});
  ASSERT_FALSE(refused.has_value());
  EXPECT_FALSE(refused.error().caller_error);
}

// A name argument is a tmux target, and tmux resolves one that matches no
// session as a prefix of a longer name instead of refusing it -- "doom"
// answering for "doomsday". A stale or mistyped name given to kill_session
// must report "no such session", never destroy the session it happened to
// prefix.
TEST(McpToolsTmux, KillSessionRefusesAPrefixInsteadOfDestroyingIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto created = server.new_session("doomsday");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;

  const auto killed =
      all_tools().call(server, "kill_session", Arguments{{"session", "doom"}});
  ASSERT_FALSE(killed.has_value());
  EXPECT_FALSE(killed.error().caller_error);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_TRUE(std::ranges::any_of(*sessions, [](const libtmux::Session& session) {
    return session.name() == "doomsday";
  }));
}

TEST(McpToolsTmux, RunsShellFramingThroughThePinnedServerEndpoint) {
  auto original = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(original.has_value()) << original.error();
  auto replacement = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(replacement.has_value()) << replacement.error();
  const Server server = connect(*original);
  const Server other = connect(*replacement);

  auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_FALSE(sessions->empty());
  const auto attach = sessions->front().attach_command();
  ASSERT_TRUE(attach.has_value()) << attach.error().diagnostic;
  ASSERT_GE(attach->argv().size(), 3U);
  ASSERT_EQ(attach->argv()[1], "-S");
  const std::filesystem::path retained = attach->argv()[2];
  const std::filesystem::path selected = original->socket_path();
  auto aliased = libtmux::test::same_socket_inode(retained, selected);
  ASSERT_TRUE(aliased.has_value()) << aliased.error();
  ASSERT_TRUE(*aliased);

  ASSERT_TRUE(other.run({"set-option", "-g", "@mcp-frame-route", "clean"}).has_value());
  ASSERT_TRUE(other
                  .run({"set-hook", "-g", "after-display-message",
                        "set-option -g @mcp-frame-route replacement"})
                  .has_value());

  const auto preflight = libtmux::mcp::detail::preflight_pane_input(
      server, panes->front().id().str(),
      libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_TRUE(preflight.has_value()) << preflight.error().message;
  auto held = libtmux::mcp::detail::reserve_pane_input(
      retained.string(), preflight->server_pid, preflight->server_start_time,
      preflight->configured_pane_ids,
      libtmux::mcp::detail::PaneInputReservationKind::run, "run_shell_command");
  ASSERT_TRUE(held.has_value()) << held.error().message;

  {
    SelectedSocketReplacement replaced{selected, retained, replacement->socket_path()};
    ASSERT_FALSE(replaced.error()) << replaced.error().message();
    EXPECT_EQ(server.socket_path(), selected.string());

    const auto collided =
        all_tools().call(server, "send_keys",
                         {{"paneId", panes->front().id().str()}, {"keys", "Space"}});
    ASSERT_FALSE(collided.has_value());
    EXPECT_NE(collided.error().message.find("still active"), std::string::npos);
    held->release();

    const auto answer = all_tools().call(server, "run_shell_command",
                                         {{"paneId", panes->front().id().str()},
                                          {"command", "printf pinned-endpoint-output"},
                                          {"timeoutMs", "2000"}});
    ASSERT_TRUE(answer.has_value()) << answer.error().message;
    EXPECT_EQ(string_field(*answer, "text"), "pinned-endpoint-output");

    const auto replacement_route =
        other.run({"show-options", "-gv", "@mcp-frame-route"});
    ASSERT_TRUE(replacement_route.has_value()) << replacement_route.error().diagnostic;
    EXPECT_EQ(*replacement_route, "clean\n");
    const auto replacement_capture = other.panes();
    ASSERT_TRUE(replacement_capture.has_value())
        << replacement_capture.error().diagnostic;
    ASSERT_FALSE(replacement_capture->empty());
    const auto text = replacement_capture->front().capture();
    ASSERT_TRUE(text.has_value()) << text.error().diagnostic;
    EXPECT_EQ(text->find("pinned-endpoint-output"), std::string::npos);

    const std::error_code restored = replaced.restore();
    ASSERT_FALSE(restored) << restored.message();
  }
  aliased = libtmux::test::same_socket_inode(retained, selected);
  ASSERT_TRUE(aliased.has_value()) << aliased.error();
  EXPECT_TRUE(*aliased);
}

TEST(McpToolsTmux, CapturesAPaneThroughTheLibrary) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto captured =
      all_tools().call(server, "capture_pane",
                       Arguments{{"paneId", std::string{fixture->session_name()}}});
  ASSERT_TRUE(captured.has_value()) << captured.error().message;
}

// tmux's version cannot round-trip through Version's numeric fields alone —
// `3.7c` becomes "3.7.3" — and collides with psmux's own numeric third field.
// Report tmux's own `-V` spelling instead of reconstructing one.
TEST(McpToolsTmux, ReportsTmuxsOwnVersionSpellingNotAReconstruction) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  auto raw = server.run({"-V"});
  ASSERT_TRUE(raw.has_value()) << raw.error().diagnostic;
  std::string expected = *raw;
  while (!expected.empty() && (expected.back() == '\n' || expected.back() == '\r')) {
    expected.pop_back();
  }
  constexpr std::string_view prefix = "tmux ";
  ASSERT_TRUE(expected.starts_with(prefix)) << expected;
  expected.erase(0, prefix.size());

  const auto reported = all_tools().call(server, "get_server_info", Arguments{});
  ASSERT_TRUE(reported.has_value()) << reported.error().message;
  ASSERT_TRUE(reported->structured.contains("version"));
  EXPECT_EQ(std::get<std::string>(reported->structured.at("version").value), expected);
}

// While wait_for_text holds its own observation control connection open on
// a session, list_sessions must not read that connection's client as
// someone attached: an agent deciding whether it is safe to act on a
// detached session should not see its own observation as another user.
TEST(McpToolsTmux, ListSessionsExcludesWaitForTextsOwnObservationClient) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "a wait_for_text control observation client");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const std::string session_name{fixture->session_name()};

  std::thread waiter([&server, &session_name] {
    static_cast<void>(all_tools().call(server, "wait_for_text",
                                       Arguments{{"target", session_name},
                                                 {"text", "never appears in this pane"},
                                                 {"timeout_ms", "6000"}}));
  });

  // No API exposes "the observation connection is open"; poll the raw
  // condition list_sessions itself would otherwise be fooled by, rather
  // than sleep a guessed duration.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
  bool client_seen = false;
  while (std::chrono::steady_clock::now() < deadline) {
    const auto clients = server.run({"list-clients", "-t", session_name});
    if (clients.has_value() && !clients->empty()) {
      client_seen = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  ASSERT_TRUE(client_seen) << "wait_for_text's observation connection never attached";

  const auto reported = all_tools().call(server, "list_sessions", Arguments{});
  waiter.join();

  ASSERT_TRUE(reported.has_value()) << reported.error().message;
  const auto& sessions =
      std::get<StructuredValue::Array>(reported->structured.at("sessions").value);
  ASSERT_FALSE(sessions.empty());
  const auto& first = std::get<StructuredValue::Object>(sessions.front().value);
  EXPECT_FALSE(std::get<bool>(first.at("attached").value))
      << "this process's own wait_for_text observation connection read as an "
         "attached client";
  EXPECT_EQ(std::get<std::int64_t>(first.at("client_count").value), 0);
}

// tmux escapes a non-printable byte in the socket path when it stores it at
// server start, so `#{socket_path}` reports a path that names no file. Every
// answer here has to come from the route the handle was configured with.
TEST(McpToolsTmux, ReportsTheExactSocketPathBytesTmuxCannotSpell) {
  libtmux::test::ScopedTmuxServerOptions owner_options;
  owner_options.socket_namespace = libtmux::test::SocketNamespace::consumer("mcp-esc");
  auto owner = libtmux::test::ScopedTmuxServer::start(std::move(owner_options));
  ASSERT_TRUE(owner.has_value()) << owner.error();
  const libtmux::test::EnvironmentGuard tmux_tmpdir{"TMUX_TMPDIR",
                                                    owner->tmux_tmpdir().string()};

  // A control byte, not a high one: tmux escapes both, but a lone byte over
  // 0x7F is not valid UTF-8 and macOS refuses to name a file with it, so the
  // case that reaches the escaping has to be one every filesystem will hold.
  const std::string name = std::string{"s-"} + '\x01' + ".sock";
  const std::filesystem::path selected = owner->tmux_tmpdir() / name;
  auto opened = Server::startable_at_socket_path(selected.string(), std::nullopt);
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;

  // Before any server exists, so this pins what the answer may depend on rather
  // than what it happens to say. There is nothing to ask yet: an implementation
  // that queries tmux cannot answer this at all, on any version. Asserting the
  // reported path against the configured one only separates the two on 3.4 and
  // 3.5, which would leave the guard resting on a compatibility lane.
  EXPECT_EQ(opened->socket_path(), selected.string());

  const auto created = opened->new_session("escaped");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;

  // Deliberately not compared against `#{socket_path}`: tmux 3.7 hands the raw
  // byte back while 3.4 spells it `\376`, so the discrepancy is only visible on
  // part of the supported range. The invariant below holds on all of it, and
  // the compatibility lanes at 3.3a through 3.5 are where it bites.
  const auto reported = all_tools().call(*opened, "get_server_info", Arguments{});
  ASSERT_TRUE(reported.has_value()) << reported.error().message;
  ASSERT_TRUE(reported->structured.contains("socket_path"));
  EXPECT_EQ(std::get<std::string>(reported->structured.at("socket_path").value),
            selected.string());

  static_cast<void>(opened->run({"kill-server"}));
}

TEST(McpTools, PaneInputSnapshotRejectsIncompleteAndBlankRecordFraming) {
  using libtmux::mcp::detail::PaneInputScope;
  const std::string row = pane_input_row("%7", "@3", "0", "0", "0", "sh");
  const std::string separator{libtmux::kFormatSeparator};
  const std::string short_row = "%7" + separator + "@3" + separator + "0" + separator +
                                "0" + separator + "0" + separator + "\n";
  std::string long_row = row;
  long_row.insert(long_row.size() - 1U, "extra" + separator);
  const std::array<std::string, 7> malformed{"",
                                             row.substr(0, row.size() - 1U),
                                             "\n",
                                             "\n" + row,
                                             row + "\n",
                                             row + "\n" + row,
                                             row + row.substr(0, row.size() - 1U)};
  for (const std::string& recording : malformed) {
    EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                     "%7", recording, PaneInputScope::effective_cohort)
                     .has_value())
        << recording;
  }
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", short_row, PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", long_row, PaneInputScope::effective_cohort)
                   .has_value());
  const auto refused = libtmux::mcp::detail::parse_pane_input_snapshot(
      "%7", "", PaneInputScope::effective_cohort);
  ASSERT_FALSE(refused.has_value());
  EXPECT_NE(refused.error().message.find("%7"), std::string::npos);
  EXPECT_TRUE(libtmux::mcp::detail::parse_pane_input_snapshot(
                  "%7", row, PaneInputScope::effective_cohort)
                  .has_value());
}

TEST(McpTools, PaneInputSnapshotRequiresCanonicalRowsAndExactState) {
  using libtmux::mcp::detail::PaneInputScope;
  const auto parse = [](std::string recording) {
    return libtmux::mcp::detail::parse_pane_input_snapshot(
        "%7", std::move(recording), PaneInputScope::effective_cohort);
  };
  const std::array<std::string_view, 10> invalid_panes{
      "",    "%", "%00", "%07",         "%+7",
      "%-7", "7", "%7x", "%4294967296", "%18446744073709551616"};
  for (const std::string_view pane_id : invalid_panes) {
    EXPECT_FALSE(parse(pane_input_row(pane_id, "@3", "0", "0", "0", "sh")).has_value())
        << pane_id;
    EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                     "%7",
                     pane_input_row("%7", "@3", "1", "0", "0", "sh") +
                         pane_input_row(pane_id, "@3", "1", "0", "0", "cat"),
                     PaneInputScope::effective_cohort)
                     .has_value())
        << pane_id;
    EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                     "%7",
                     pane_input_row("%7", "@3", "0", "0", "0", "sh") +
                         pane_input_row(pane_id, "@3", "1", "0", "0", "cat"),
                     PaneInputScope::effective_cohort)
                     .has_value())
        << pane_id;
    EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                     pane_id, pane_input_row("%7", "@3", "0", "0", "0", "sh"),
                     PaneInputScope::effective_cohort)
                     .has_value())
        << pane_id;
  }
  const std::array<std::string_view, 10> invalid_windows{
      "",    "@", "@00", "@03",         "@+3",
      "@-3", "3", "@3x", "@4294967296", "@18446744073709551616"};
  for (const std::string_view window_id : invalid_windows) {
    EXPECT_FALSE(
        parse(pane_input_row("%7", window_id, "0", "0", "0", "sh")).has_value())
        << window_id;
  }
  for (const std::string_view state : {"", "00", "2", "on", "-1"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", state, "0", "0", "sh")).has_value())
        << state;
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", state, "sh")).has_value())
        << state;
  }
  for (const std::string_view mode :
       {"", "00", "+0", "-1", "text", "18446744073709551616"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", mode, "0", "sh")).has_value())
        << mode;
  }
  for (const std::string_view start_time :
       {"", "0", "00", "+1", "-1", "text", "18446744073709551616"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$3", "101",
                                      start_time))
                     .has_value())
        << start_time;
  }
  for (const std::string_view session_id :
       {"", "$", "$03", "$+3", "3", "$3x", "$4294967296", "$18446744073709551616"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", session_id))
                     .has_value())
        << session_id;
  }
  for (const std::string_view window_index :
       {"", "00", "+1", "-1", "text", "4294967296", "18446744073709551616"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$3", "101",
                                      "1700000000", window_index))
                     .has_value())
        << window_index;
  }
  EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "")).has_value());
  EXPECT_TRUE(parse(pane_input_row("%7", "@0", "0", "0", "0", "sh")).has_value());
  EXPECT_TRUE(libtmux::mcp::detail::parse_pane_input_snapshot(
                  "%0", pane_input_row("%0", "@3", "0", "0", "0", "sh"),
                  PaneInputScope::effective_cohort)
                  .has_value());
}

TEST(McpTools, PaneInputSnapshotValidatesAllRowsBeforeSelectingMembership) {
  using libtmux::mcp::detail::PaneInputScope;
  const std::string source = pane_input_row("%7", "@3", "0", "0", "0", "sh");
  const std::string ignored = pane_input_row("%8", "@3", "1", "2", "1", "cat");
  const auto source_only = libtmux::mcp::detail::parse_pane_input_snapshot(
      "%7", ignored + source, PaneInputScope::effective_cohort);
  ASSERT_TRUE(source_only.has_value()) << source_only.error().message;
  EXPECT_EQ(source_only->configured_pane_ids, std::vector<std::string>{"%7"});
  EXPECT_EQ(source_only->server_start_time, 1700000000U);
  EXPECT_EQ(source_only->foreground_command, "sh");

  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", source + pane_input_row("%8", "@3", "1", "00", "0", "cat"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7",
                   source +
                       pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$4", "101",
                                      "1700000000", "1") +
                       pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$3") +
                       pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$4",
                                      "101", "1700000000", "2"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", source + pane_input_row("%8", "@3", "1", "0", "0", ""),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", source + source, PaneInputScope::effective_cohort)
                   .has_value());
  const std::string peer = pane_input_row("%8", "@3", "0", "0", "0", "sh");
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", source + peer + peer, PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", pane_input_row("%8", "@3", "0", "0", "0", "sh"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7",
                   source + pane_input_row("%7", "@4", "0", "0", "0", "sh", "0", "$4"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7",
                   source + pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$4") +
                       pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$3"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", source + pane_input_row("%8", "@4", "0", "0", "0", "cat"),
                   PaneInputScope::effective_cohort)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7",
                   source + pane_input_row("%8", "@3", "0", "0", "0", "sh", "0", "$3",
                                           "101", "1700000001"),
                   PaneInputScope::effective_cohort)
                   .has_value());
}

TEST(McpTools, PaneInputSnapshotAppliesScopeAfterCohortValidation) {
  using libtmux::mcp::detail::PaneInputScope;
  const std::string source_on = pane_input_row("%7", "@3", "1", "0", "0", "bash");
  const std::string peer_on = pane_input_row("%12", "@3", "1", "0", "0", "cat");
  const std::string peer_off = pane_input_row("%8", "@3", "0", "2", "1", "sleep");

  const auto cohort = libtmux::mcp::detail::parse_pane_input_snapshot(
      "%7", peer_on + peer_off + source_on, PaneInputScope::effective_cohort);
  ASSERT_TRUE(cohort.has_value()) << cohort.error().message;
  EXPECT_EQ(cohort->configured_pane_ids, (std::vector<std::string>{"%12", "%7"}));

  const auto target = libtmux::mcp::detail::parse_pane_input_snapshot(
      "%7", peer_on + peer_off + source_on, PaneInputScope::target_only);
  ASSERT_TRUE(target.has_value()) << target.error().message;
  EXPECT_EQ(target->configured_pane_ids, std::vector<std::string>{"%7"});

  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", peer_on + source_on, PaneInputScope::singular_posix_shell)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", pane_input_row("%7", "@3", "0", "2", "0", "sh"),
                   PaneInputScope::target_only)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                   "%7", pane_input_row("%7", "@3", "0", "0", "1", "sh"),
                   PaneInputScope::target_only)
                   .has_value());
}

TEST(McpTools, PaneInputSnapshotAllowsOnlySupportedSingularPosixShells) {
  using libtmux::mcp::detail::PaneInputScope;
  for (const std::string_view command :
       {"sh", "ash", "/bin/bash", "dash", "ksh", "mksh", "pdksh", "-zsh"}) {
    EXPECT_TRUE(libtmux::mcp::detail::parse_pane_input_snapshot(
                    "%7", pane_input_row("%7", "@3", "0", "0", "0", command),
                    PaneInputScope::singular_posix_shell)
                    .has_value())
        << command;
  }
  for (const std::string_view command :
       {"cat", "sleep", "vim", "fish", "mybash", "bash-wrapper", "--bash", "/"}) {
    EXPECT_FALSE(libtmux::mcp::detail::parse_pane_input_snapshot(
                     "%7", pane_input_row("%7", "@3", "0", "0", "0", command),
                     PaneInputScope::singular_posix_shell)
                     .has_value())
        << command;
  }
}

TEST(McpTools, PaneInputSnapshotRefusesCallerAndDisabledRecipients) {
  using libtmux::mcp::detail::PaneInputCaller;
  using libtmux::mcp::detail::PaneInputScope;
  const std::string source = pane_input_row("%7", "@3", "1", "0", "0", "sh");
  const std::string peer = pane_input_row("%8", "@3", "1", "0", "0", "cat");
  const auto parse = [&](std::string recording, const PaneInputCaller& caller) {
    return libtmux::mcp::detail::parse_pane_input_snapshot(
        "%7", std::move(recording), PaneInputScope::effective_cohort, {}, caller);
  };

  EXPECT_TRUE(parse(source + peer, PaneInputCaller::detached()).has_value());
  EXPECT_TRUE(parse(source + peer,
                    PaneInputCaller::foreign("%9", "$4", 102U, caller_endpoint()))
                  .has_value());
  EXPECT_FALSE(parse(source + peer,
                     PaneInputCaller::selected("%7", "$3", 101U, caller_endpoint()))
                   .has_value());
  EXPECT_FALSE(parse(source + peer,
                     PaneInputCaller::selected("%8", "$3", 101U, caller_endpoint()))
                   .has_value());
  EXPECT_FALSE(parse(source + peer,
                     PaneInputCaller::selected("%9", "$3", 101U, caller_endpoint()))
                   .has_value());
  EXPECT_FALSE(parse(source + peer,
                     PaneInputCaller::selected("%7", "$4", 101U, caller_endpoint()))
                   .has_value());
  EXPECT_FALSE(parse(source + peer,
                     PaneInputCaller::selected("%7", "$3", 102U, caller_endpoint()))
                   .has_value());

  EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", "1"),
                     PaneInputCaller::detached())
                   .has_value());
  EXPECT_FALSE(parse(source + pane_input_row("%8", "@3", "1", "0", "0", "cat", "1"),
                     PaneInputCaller::detached())
                   .has_value());
  for (const std::string_view value : {"", "00", "2", "on", "-1"}) {
    EXPECT_FALSE(parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", value),
                       PaneInputCaller::detached())
                     .has_value())
        << value;
  }
  EXPECT_FALSE(
      parse(source + pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$03"),
            PaneInputCaller::detached())
          .has_value());
  EXPECT_FALSE(parse(source + pane_input_row("%8", "@3", "0", "0", "0", "cat", "0",
                                             "$3", "0101"),
                     PaneInputCaller::detached())
                   .has_value());
}

TEST(McpTools, PaneInputSnapshotResolvesAnOffWindowCaller) {
  using libtmux::mcp::detail::PaneInputCaller;
  using libtmux::mcp::detail::PaneInputScope;
  const std::string source = pane_input_row("%7", "@3", "0", "0", "0", "sh");
  const std::string linked_source =
      pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$4");
  const std::string caller =
      pane_input_row("%20", "@9", "0", "0", "0", "sh", "0", "$8");

  const auto parsed = libtmux::mcp::detail::parse_pane_input_snapshot(
      "%7", source + linked_source + caller, PaneInputScope::effective_cohort,
      pane_input_client_row("0", "%20", "0", "$8", "@9"),
      PaneInputCaller::selected("%20", "$8", 101U, caller_endpoint()));

  ASSERT_TRUE(parsed.has_value()) << parsed.error().message;
  EXPECT_EQ(parsed->configured_pane_ids, std::vector<std::string>{"%7"});
}

TEST(McpTools, PaneInputSnapshotProjectsStrictTerminalAttention) {
  using libtmux::mcp::detail::PaneInputCaller;
  using libtmux::mcp::detail::PaneInputScope;
  const std::string rows = pane_input_row("%7", "@3", "1", "0", "0", "sh") +
                           pane_input_row("%8", "@3", "1", "0", "0", "cat") +
                           pane_input_row("%20", "@9", "0", "0", "0", "sh", "0", "$8");
  const auto parse = [&](std::string clients, PaneInputScope scope) {
    return libtmux::mcp::detail::parse_pane_input_snapshot(
        "%7", rows, scope, std::move(clients), PaneInputCaller::detached());
  };

  EXPECT_FALSE(
      parse(pane_input_client_row("0", "%8", "1"), PaneInputScope::effective_cohort)
          .has_value());
  EXPECT_TRUE(parse(pane_input_client_row("0", "%8", "1"), PaneInputScope::target_only)
                  .has_value());
  EXPECT_FALSE(parse(pane_input_client_row("0", "%8", "0"), PaneInputScope::target_only)
                   .has_value());
  EXPECT_TRUE(parse(pane_input_client_row("1", "%8", "0"), PaneInputScope::target_only)
                  .has_value());
  EXPECT_TRUE(parse(pane_input_client_row("0", "%20", "0", "$8", "@9"),
                    PaneInputScope::target_only)
                  .has_value());
  EXPECT_FALSE(
      parse(pane_input_client_row("0", "%99", "0"), PaneInputScope::target_only)
          .has_value());
  EXPECT_TRUE(parse({}, PaneInputScope::target_only).has_value());

  for (const std::string& malformed :
       {pane_input_client_row("2", "%8", "0"), pane_input_client_row("0", "8", "0"),
        pane_input_client_row("0", "%08", "0"), pane_input_client_row("0", "%8", "00"),
        pane_input_client_row("0", "%8", "0")
            .substr(0U, pane_input_client_row("0", "%8", "0").size() - 1U)}) {
    EXPECT_FALSE(parse(malformed, PaneInputScope::target_only).has_value())
        << malformed;
  }
}

TEST(McpTools, PaneInputSnapshotAuthenticatesTerminalClientPlacement) {
  using libtmux::mcp::detail::PaneInputScope;
  const std::string rows = pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$3") +
                           pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$4") +
                           pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$3") +
                           pane_input_row("%8", "@3", "0", "0", "0", "cat", "0", "$4");
  const auto parse = [&](std::string clients) {
    return libtmux::mcp::detail::parse_pane_input_snapshot(
        "%7", rows, PaneInputScope::target_only, std::move(clients));
  };

  EXPECT_TRUE(
      parse(pane_input_client_row("1", "", "", "", "", "", "", "")).has_value());
  EXPECT_TRUE(parse(pane_input_client_row("0", "%8", "1", "$4", "@3")).has_value());
  EXPECT_FALSE(parse(pane_input_client_row("0", "%8", "1", "$8", "@3")).has_value());
  EXPECT_FALSE(parse(pane_input_client_row("0", "%8", "1", "$4", "@9")).has_value());
  EXPECT_FALSE(
      parse(pane_input_client_row("0", "%8", "1", "$4", "@3", "1")).has_value());
  EXPECT_FALSE(
      parse(pane_input_client_row("0", "%8", "1", "$4", "@3", "0", "102")).has_value());
  EXPECT_FALSE(
      parse(pane_input_client_row("0", "%8", "1", "$4", "@3", "0", "101", "1700000001"))
          .has_value());
}

TEST(McpTools, PaneInputTransitionBindsSafetyAndTopology) {
  using libtmux::mcp::detail::PaneInputCaller;
  using libtmux::mcp::detail::PaneInputScope;
  const std::string source = pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$3");
  const std::string off_window =
      pane_input_row("%20", "@9", "0", "0", "0", "cat", "0", "$8");
  const auto parse = [&](std::string rows, std::string clients = {},
                         PaneInputCaller caller = PaneInputCaller::detached()) {
    return libtmux::mcp::detail::parse_pane_input_snapshot(
        "%7", std::move(rows), PaneInputScope::target_only, std::move(clients),
        std::move(caller));
  };
  const auto initial = parse(source + off_window);
  ASSERT_TRUE(initial.has_value()) << initial.error().message;
  EXPECT_TRUE(libtmux::mcp::detail::same_pane_input_route(*initial, *initial));
  const auto control = parse(source + off_window,
                             pane_input_client_row("1", "", "", "", "", "", "", ""));
  ASSERT_TRUE(control.has_value()) << control.error().message;
  EXPECT_TRUE(libtmux::mcp::detail::same_pane_input_route(*initial, *control));

  const std::array changed{
      parse(pane_input_row("%7", "@3", "1", "0", "0", "sh", "0", "$3") + off_window),
      parse(source + pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$4") +
            off_window),
      parse(pane_input_row("%7", "@3", "0", "0", "0", "sh", "0", "$3", "101",
                           "1700000000", "1") +
            off_window),
      parse(source + off_window, pane_input_client_row("0", "%20", "1", "$8", "@9")),
      parse(source + off_window, {},
            PaneInputCaller::foreign("%20", "$8", 101U, caller_endpoint())),
      parse(source + off_window, {},
            PaneInputCaller::selected("%20", "$8", 101U, caller_endpoint())),
  };
  for (const auto& final : changed) {
    ASSERT_TRUE(final.has_value()) << final.error().message;
    EXPECT_FALSE(libtmux::mcp::detail::same_pane_input_route(*initial, *final));
  }
}

TEST(McpToolsTmux, PaneInputCallerRetainsCompleteAuthenticatedIdentity) {
  auto selected_a = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(selected_a.has_value()) << selected_a.error();
  auto selected_b = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(selected_b.has_value()) << selected_b.error();
  auto foreign_b = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(foreign_b.has_value()) << foreign_b.error();

  const auto parse = [](const std::filesystem::path& caller_socket,
                        const std::filesystem::path& selected_socket,
                        std::string pane_id = "%7", std::uint64_t server_pid = 101U,
                        std::uint32_t session_id = 3U) {
    return libtmux::mcp::detail::parse_pane_input_caller(
        caller_socket.string() + "," + std::to_string(server_pid) + "," +
            std::to_string(session_id),
        std::move(pane_id), selected_socket);
  };

  const auto selected_on_a =
      parse(selected_a->socket_path(), selected_a->socket_path());
  const auto selected_on_b =
      parse(selected_b->socket_path(), selected_b->socket_path());
  ASSERT_TRUE(selected_on_a.has_value()) << selected_on_a.error().message;
  ASSERT_TRUE(selected_on_b.has_value()) << selected_on_b.error().message;
  EXPECT_NE(*selected_on_a, *selected_on_b);

  const auto foreign = parse(selected_b->socket_path(), selected_a->socket_path());
  const auto changed_pane =
      parse(selected_b->socket_path(), selected_a->socket_path(), "%8");
  const auto changed_session =
      parse(selected_b->socket_path(), selected_a->socket_path(), "%7", 101U, 4U);
  const auto changed_pid =
      parse(selected_b->socket_path(), selected_a->socket_path(), "%7", 102U);
  const auto changed_socket =
      parse(foreign_b->socket_path(), selected_a->socket_path());
  for (const auto* caller :
       {&foreign, &changed_pane, &changed_session, &changed_pid, &changed_socket}) {
    ASSERT_TRUE(caller->has_value()) << caller->error().message;
  }
  EXPECT_NE(*foreign, *changed_pane);
  EXPECT_NE(*foreign, *changed_session);
  EXPECT_NE(*foreign, *changed_pid);
  EXPECT_NE(*foreign, *changed_socket);
}

TEST(McpToolsTmux, PaneInputCallerRequiresACompleteCanonicalIdentity) {
  using libtmux::mcp::detail::PaneInputCallerRelation;
  auto selected_fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(selected_fixture.has_value()) << selected_fixture.error();
  auto foreign_fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(foreign_fixture.has_value()) << foreign_fixture.error();
  ExecutableTree tree;
  const std::filesystem::path selected = selected_fixture->socket_path();
  const std::filesystem::path alias = tree.root() / "selected-alias";
  const std::filesystem::path symlink_alias = tree.root() / "selected-symlink";
  const std::filesystem::path comma_alias = tree.root() / "selected,alias,path";
  const std::filesystem::path control_alias = tree.root() / "selected\nalias";
  const std::filesystem::path foreign = foreign_fixture->socket_path();
  std::filesystem::create_hard_link(selected, alias);
  std::filesystem::create_symlink(selected, symlink_alias);
  std::filesystem::create_hard_link(selected, comma_alias);
  std::filesystem::create_hard_link(selected, control_alias);
  const auto parse = [&](std::optional<std::string> tmux,
                         std::optional<std::string> pane) {
    return libtmux::mcp::detail::parse_pane_input_caller(std::move(tmux),
                                                         std::move(pane), selected);
  };

  const auto detached = parse(std::nullopt, std::nullopt);
  ASSERT_TRUE(detached.has_value()) << detached.error().message;
  EXPECT_EQ(detached->relation, PaneInputCallerRelation::detached);
  const auto same = parse(alias.string() + ",101,3", "%7");
  ASSERT_TRUE(same.has_value()) << same.error().message;
  EXPECT_EQ(same->relation, PaneInputCallerRelation::selected);
  EXPECT_EQ(same->pane_id, "%7");
  EXPECT_EQ(same->session_id, "$3");
  EXPECT_EQ(same->server_pid, 101U);
  const auto symlinked = parse(symlink_alias.string() + ",101,3", "%7");
  ASSERT_TRUE(symlinked.has_value()) << symlinked.error().message;
  EXPECT_EQ(symlinked->relation, PaneInputCallerRelation::selected);
  const auto comma_path = parse(comma_alias.string() + ",101,3", "%7");
  ASSERT_TRUE(comma_path.has_value()) << comma_path.error().message;
  EXPECT_EQ(comma_path->relation, PaneInputCallerRelation::selected);
  std::error_code relative_error;
  const std::filesystem::path relative_alias =
      std::filesystem::relative(alias, std::filesystem::current_path(), relative_error);
  ASSERT_FALSE(relative_error) << relative_error.message();
  ASSERT_TRUE(relative_alias.is_relative());
  EXPECT_FALSE(parse(relative_alias.string() + ",101,3", "%7").has_value());
  EXPECT_FALSE(parse(control_alias.string() + ",101,3", "%7").has_value());
  const auto other = parse(foreign.string() + ",101,3", "%7");
  ASSERT_TRUE(other.has_value()) << other.error().message;
  EXPECT_EQ(other->relation, PaneInputCallerRelation::foreign);

  const std::vector<std::pair<std::optional<std::string>, std::optional<std::string>>>
      malformed{{std::nullopt, "%7"},
                {selected.string() + ",101,3", std::nullopt},
                {"", "%7"},
                {selected.string() + ",101,3", ""},
                {selected.string(), "%7"},
                {selected.string() + ",0,3", "%7"},
                {selected.string() + ",0101,3", "%7"},
                {selected.string() + ",101,03", "%7"},
                {selected.string() + ",101,4294967296", "%7"},
                {selected.string() + ",101,-1", "%7"},
                {selected.string() + ",101,3", "%07"},
                {(tree.root() / "missing").string() + ",101,3", "%7"}};
  for (const auto& [tmux, pane] : malformed) {
    EXPECT_FALSE(parse(tmux, pane).has_value())
        << (tmux.has_value() ? *tmux : "<unset>");
  }
}

TEST(McpTools, PaneInputReservationsRejectNonSocketEndpoints) {
  using libtmux::mcp::detail::PaneInputReservationKind;
  using libtmux::mcp::detail::reserve_pane_input;
  ExecutableTree tree;
  const std::filesystem::path regular_file = tree.root() / "not-a-socket";
  std::ofstream{regular_file} << "regular file";

  EXPECT_FALSE(reserve_pane_input(regular_file.string(), 101U, 1700000000U, {"%1"},
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
}

TEST(McpTools, PaneInputSettlementRetryScheduleIsFinite) {
  using libtmux::mcp::detail::kPaneInputSettlementAttemptDelays;
  using libtmux::mcp::detail::kPaneInputSettlementProofTimeout;
  using libtmux::mcp::detail::prove_pane_input_settlement;
  std::vector<std::chrono::milliseconds> waited;
  std::size_t attempts = 0U;

  const bool exhausted = prove_pane_input_settlement(
      [] { return false; },
      [&] {
        ++attempts;
        return false;
      },
      [&](std::chrono::milliseconds delay) { waited.push_back(delay); });

  EXPECT_FALSE(exhausted);
  EXPECT_EQ(attempts, kPaneInputSettlementAttemptDelays.size());
  EXPECT_EQ(waited, (std::vector<std::chrono::milliseconds>{
                        kPaneInputSettlementAttemptDelays.begin(),
                        kPaneInputSettlementAttemptDelays.end()}));
  auto maximum_lifetime = kPaneInputSettlementProofTimeout * attempts;
  for (const auto delay : waited) {
    maximum_lifetime += delay;
  }
  EXPECT_LE(maximum_lifetime, std::chrono::seconds{4});

  attempts = 0U;
  waited.clear();
  const bool proved = prove_pane_input_settlement(
      [] { return false; },
      [&] {
        ++attempts;
        return attempts == 3U;
      },
      [&](std::chrono::milliseconds delay) { waited.push_back(delay); });
  EXPECT_TRUE(proved);
  EXPECT_EQ(attempts, 3U);
  EXPECT_EQ(waited.size(), 3U);
}

// A run that outlived its answer holds its panes until something proves it
// finished; the request that next wants one of them asks. Its watchers give up
// after about a second, so proving completion cannot wait on them alone.
TEST(McpToolsTmux, AFinishedRunReleasesItsPanesToTheNextRequest) {
  using libtmux::mcp::detail::PaneInputReservationKind;
  using libtmux::mcp::detail::reserve_pane_input;
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const std::string endpoint = fixture->socket_path().string();
  constexpr std::uint64_t start_time = 1700000000U;

  auto run = reserve_pane_input(endpoint, 101U, start_time, {"%1", "%2"},
                                PaneInputReservationKind::run, "run_shell_command");
  ASSERT_TRUE(run.has_value()) << run.error().message;
  // Shared rather than referenced: the registry holds the proof, and must not
  // be left calling into a finished test if an assertion stops this one early.
  const auto finished = std::make_shared<std::atomic_bool>(false);
  const auto asked = std::make_shared<std::atomic<int>>(0);
  run->prove_completion_with([finished, asked] {
    ++*asked;
    return finished->load();
  });

  const auto refused =
      reserve_pane_input(endpoint, 101U, start_time, {"%2"},
                         PaneInputReservationKind::input, "paste_text");
  ASSERT_FALSE(refused.has_value()) << "a run still going keeps its pane";
  EXPECT_NE(refused.error().message.find("still active"), std::string::npos);
  EXPECT_EQ(asked->load(), 1);

  finished->store(true);
  const auto accepted =
      reserve_pane_input(endpoint, 101U, start_time, {"%2"},
                         PaneInputReservationKind::input, "paste_text");
  EXPECT_TRUE(accepted.has_value())
      << "the run finished, so its pane is free: " << accepted.error().message;
  EXPECT_TRUE(reserve_pane_input(endpoint, 101U, start_time, {"%1"},
                                 PaneInputReservationKind::input, "paste_text")
                  .has_value())
      << "every pane the run reserved is released, not only the one asked about";
}

TEST(McpToolsTmux, PaneInputReservationsAreProcessWideAndNonqueueing) {
  using libtmux::mcp::detail::PaneInputReservationKind;
  using libtmux::mcp::detail::reserve_pane_input;
  auto fixture_a = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture_a.has_value()) << fixture_a.error();
  auto fixture_b = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture_b.has_value()) << fixture_b.error();
  const std::string endpoint_a = fixture_a->socket_path().string();
  const std::string endpoint_b = fixture_b->socket_path().string();
  constexpr std::uint64_t server_start_time = 1700000000U;
  const std::vector<std::string> first_ids{"%1", "%2"};
  const std::vector<std::string> overlap_ids{"%2"};

  {
    auto run = reserve_pane_input(endpoint_a, 101U, server_start_time, first_ids,
                                  PaneInputReservationKind::run, "run_shell_command");
    ASSERT_TRUE(run.has_value()) << run.error().message;
    EXPECT_TRUE(run->covers(endpoint_a, 101U, server_start_time, first_ids));
    EXPECT_FALSE(run->covers(endpoint_a, 101U, server_start_time, overlap_ids));
    EXPECT_FALSE(run->covers(endpoint_a, 101U, server_start_time + 1U, first_ids));

    const auto input =
        reserve_pane_input(endpoint_a, 101U, server_start_time, overlap_ids,
                           PaneInputReservationKind::input, "send_keys");
    ASSERT_FALSE(input.has_value());
    EXPECT_NE(input.error().message.find("still active"), std::string::npos);
    EXPECT_TRUE(reserve_pane_input(endpoint_a, 101U, server_start_time + 1U,
                                   overlap_ids, PaneInputReservationKind::input,
                                   "send_keys")
                    .has_value());
    EXPECT_TRUE(reserve_pane_input(endpoint_a, 101U, server_start_time, {"%3"},
                                   PaneInputReservationKind::input, "send_keys")
                    .has_value());
    EXPECT_TRUE(reserve_pane_input(endpoint_b, 101U, server_start_time, overlap_ids,
                                   PaneInputReservationKind::input, "send_keys")
                    .has_value());
    EXPECT_TRUE(reserve_pane_input(endpoint_a, 102U, server_start_time, overlap_ids,
                                   PaneInputReservationKind::input, "send_keys")
                    .has_value());
  }

  auto after = reserve_pane_input(endpoint_a, 101U, server_start_time, overlap_ids,
                                  PaneInputReservationKind::input, "send_keys");
  ASSERT_TRUE(after.has_value()) << after.error().message;
  const auto run =
      reserve_pane_input(endpoint_a, 101U, server_start_time, overlap_ids,
                         PaneInputReservationKind::run, "run_shell_command");
  ASSERT_FALSE(run.has_value());
  EXPECT_NE(run.error().message.find("input"), std::string::npos);
  after->release();
  EXPECT_FALSE(after->covers(endpoint_a, 101U, server_start_time, overlap_ids));

  EXPECT_FALSE(reserve_pane_input("", 101U, server_start_time, overlap_ids,
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
  EXPECT_FALSE(reserve_pane_input(endpoint_a, 0U, server_start_time, overlap_ids,
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
  EXPECT_FALSE(reserve_pane_input(endpoint_a, 101U, 0U, overlap_ids,
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
  EXPECT_FALSE(reserve_pane_input(endpoint_a, 101U, server_start_time, {"%1", "%1"},
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
  EXPECT_FALSE(reserve_pane_input(endpoint_a, 101U, server_start_time, {"%4294967296"},
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());

  auto replaced = reserve_pane_input(endpoint_a, 101U, server_start_time, {"%4"},
                                     PaneInputReservationKind::input, "send_keys");
  auto replacement = reserve_pane_input(endpoint_a, 101U, server_start_time, {"%5"},
                                        PaneInputReservationKind::input, "send_keys");
  ASSERT_TRUE(replaced.has_value()) << replaced.error().message;
  ASSERT_TRUE(replacement.has_value()) << replacement.error().message;
  *replaced = std::move(*replacement);
  EXPECT_TRUE(reserve_pane_input(endpoint_a, 101U, server_start_time, {"%4"},
                                 PaneInputReservationKind::input, "send_keys")
                  .has_value());
  EXPECT_FALSE(reserve_pane_input(endpoint_a, 101U, server_start_time, {"%5"},
                                  PaneInputReservationKind::input, "send_keys")
                   .has_value());
}

TEST(McpToolsTmux, PaneInputReservationsUnifyPhysicalSocketAliases) {
  using libtmux::mcp::detail::PaneInputReservationKind;
  using libtmux::mcp::detail::reserve_pane_input;
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  const auto preflight = libtmux::mcp::detail::preflight_pane_input(
      server, panes->front().id().str(),
      libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_TRUE(preflight.has_value()) << preflight.error().message;
  const std::filesystem::path socket = fixture->socket_path();
  const std::filesystem::path hard_link = socket.string() + "-hard";
  const std::filesystem::path symbolic_link = socket.string() + "-symbolic";
  std::filesystem::create_hard_link(socket, hard_link);
  std::filesystem::create_symlink(socket, symbolic_link);

  auto held =
      reserve_pane_input(socket.string(), preflight->server_pid,
                         preflight->server_start_time, preflight->configured_pane_ids,
                         PaneInputReservationKind::run, "run_shell_command");
  ASSERT_TRUE(held.has_value()) << held.error().message;
  for (const auto& alias : {hard_link, symbolic_link}) {
    const auto aliased = Server::at_socket_path(alias.string());
    ASSERT_TRUE(aliased.has_value()) << aliased.error().diagnostic;
    const auto observed = libtmux::mcp::detail::preflight_pane_input(
        *aliased, panes->front().id().str(),
        libtmux::mcp::detail::PaneInputScope::target_only);
    ASSERT_TRUE(observed.has_value()) << observed.error().message;
    EXPECT_TRUE(held->covers(alias.string(), observed->server_pid,
                             observed->server_start_time,
                             observed->configured_pane_ids));
    const auto collided = reserve_pane_input(
        alias.string(), observed->server_pid, observed->server_start_time,
        observed->configured_pane_ids, PaneInputReservationKind::input, "send_keys");
    EXPECT_FALSE(collided.has_value()) << alias;
  }
}

TEST(McpToolsTmux, PaneInputPreflightAcceptsCompleteLinkedPlacements) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  const std::string pane_id{panes->front().id().str()};
  const std::string window_id{panes->front().window_id().str()};
  const auto linked = server.run({"new-session", "-d", "-s", "linked"});
  ASSERT_TRUE(linked.has_value()) << linked.error().diagnostic;
  const auto placed = server.run({"link-window", "-s", window_id, "-t", "linked:1"});
  ASSERT_TRUE(placed.has_value()) << placed.error().diagnostic;

  const auto preflight = libtmux::mcp::detail::preflight_pane_input(
      server, pane_id, libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_TRUE(preflight.has_value()) << preflight.error().message;
  EXPECT_EQ(preflight->configured_state.size(), 2U);
}

TEST(McpToolsTmux, PaneInputPreflightAcceptsOneWindowAtMultipleSessionIndices) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);
  const std::string pane_id{panes->front().id().str()};
  const std::string window_id{panes->front().window_id().str()};
  const std::string target = std::string{sessions->front().id().str()} + ":7";
  const auto linked = server.run({"link-window", "-s", window_id, "-t", target});
  ASSERT_TRUE(linked.has_value()) << linked.error().diagnostic;

  const auto preflight = libtmux::mcp::detail::preflight_pane_input(
      server, pane_id, libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_TRUE(preflight.has_value()) << preflight.error().message;
  ASSERT_EQ(preflight->configured_state.size(), 2U);
  std::set<std::uint32_t> indices;
  for (const auto& placement : preflight->configured_state) {
    indices.emplace(placement.window_index);
  }
  EXPECT_EQ(indices, (std::set<std::uint32_t>{0U, 7U}));
}

TEST(McpToolsTmux, PaneWritersRecheckStateImmediatelyBeforeDispatch) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "paste_text staging");
  for (const std::string_view tool_name :
       {"send_keys", "send_keys_batch", "paste_text", "run_shell_command"}) {
    auto fixture = libtmux::test::ScopedTmuxServer::start();
    ASSERT_TRUE(fixture.has_value()) << fixture.error();
    const Server server = connect(*fixture);
    const auto panes = server.panes();
    ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
    ASSERT_EQ(panes->size(), 1U);
    const std::string pane_id{panes->front().id().str()};
    const std::string window_id{panes->front().window_id().str()};
    const auto hooked =
        server.run({"set-hook", "-g", "after-list-clients",
                    "set-window-option -t " + window_id + " synchronize-panes on"});
    ASSERT_TRUE(hooked.has_value()) << hooked.error().diagnostic;

    ToolResult result;
    if (tool_name == "send_keys") {
      result =
          all_tools().call(server, tool_name, {{"paneId", pane_id}, {"keys", "Space"}});
    } else if (tool_name == "send_keys_batch") {
      Arguments arguments;
      arguments.send_key_operations.push_back({{"paneId", pane_id}, {"keys", "Space"}});
      result = all_tools().call(server, tool_name, arguments);
    } else if (tool_name == "paste_text") {
      result = all_tools().call(
          server, tool_name, {{"paneId", pane_id}, {"text", "must-not-be-dispatched"}});
    } else {
      result = all_tools().call(server, tool_name,
                                {{"paneId", pane_id},
                                 {"command", "printf must-not-be-dispatched"},
                                 {"timeoutMs", "2000"}});
    }

    if (tool_name == "send_keys_batch") {
      ASSERT_TRUE(result.has_value()) << result.error().message;
      EXPECT_EQ(std::get<std::int64_t>(result->structured.at("completed").value), 0)
          << tool_name;
    } else {
      EXPECT_FALSE(result.has_value()) << tool_name;
      if (!result.has_value()) {
        EXPECT_NE(result.error().message.find("route changed"), std::string::npos)
            << tool_name;
      }
    }
  }
}

TEST(McpTools, LinuxProcessGenerationUsesTheFinalCommDelimiter) {
  std::string stat{"77 (tmux)worker) S"};
  for (std::size_t field = 4U; field < 22U; ++field) {
    stat += " 1";
  }
  stat += " 4242";

  EXPECT_EQ(libtmux::mcp::detail::parse_linux_process_generation(stat), "4242");
}

TEST(McpToolsTmux, ReleasesTimedOutRunReservationWhenDaemonExits) {
  using namespace std::chrono_literals;
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  const std::string pane_id{panes->front().id().str()};
  const auto preflight = libtmux::mcp::detail::preflight_pane_input(
      server, pane_id, libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_TRUE(preflight.has_value()) << preflight.error().message;
  EXPECT_GT(preflight->server_start_time, 0U);
  EXPECT_FALSE(preflight->server_process_generation.empty());
  const auto result = all_tools().call(
      server, "run_shell_command",
      {{"paneId", pane_id}, {"command", "sleep 5"}, {"timeoutMs", "50"}});
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().message, "shell command timed out");

  const auto killed = server.kill();
  ASSERT_TRUE(killed.has_value()) << killed.error().diagnostic;
  const auto stopped_by = std::chrono::steady_clock::now() + 2s;
  while (fixture->is_alive() && std::chrono::steady_clock::now() < stopped_by) {
    std::this_thread::sleep_for(10ms);
  }
  ASSERT_FALSE(fixture->is_alive());

  bool released = false;
  const auto released_by = std::chrono::steady_clock::now() + 2s;
  while (!released && std::chrono::steady_clock::now() < released_by) {
    released = libtmux::mcp::detail::reserve_pane_input(
                   std::string{server.socket_path()}, preflight->server_pid,
                   preflight->server_start_time, {pane_id},
                   libtmux::mcp::detail::PaneInputReservationKind::input, "send_keys")
                   .has_value();
    if (!released) {
      std::this_thread::sleep_for(10ms);
    }
  }
  EXPECT_TRUE(released);
}

TEST(McpTools, ShellCommandPayloadUsesAnIsolatedExactEndpointFrame) {
  const std::string nonce(32U, 'a');
  const auto payload = libtmux::mcp::detail::shell_command_payload(
      "true", "/opt/tmux", "/tmp/mcp.sock", "bash", [nonce] { return nonce; });
  ASSERT_TRUE(payload.has_value()) << payload.error().message;
  EXPECT_EQ(payload->marker, "__LIBTMUX_MCP_DONE_" + nonce + "__");
  EXPECT_EQ(payload->text.find(payload->marker), std::string::npos);
  EXPECT_EQ(payload->text.find("printf"), std::string::npos);
  EXPECT_EQ(payload->text.find("echo"), std::string::npos);
  EXPECT_EQ(payload->text.find("__libtmux_mcp_status"), std::string::npos);
  EXPECT_NE(payload->text.find("'/opt/tmux' -N -S '/tmp/mcp.sock' display-message -p"),
            std::string::npos);
  EXPECT_EQ(occurrences(payload->text, "\\eval "), 1U);
  EXPECT_EQ(occurrences(payload->text, "\\trap "), 3U);
  EXPECT_EQ(occurrences(payload->text, "display-message -p"), 4U);
  EXPECT_EQ(occurrences(payload->text, "display-message -p ''"), 1U);
  EXPECT_EQ(occurrences(payload->text, ":BEGIN"), 1U);
  EXPECT_EQ(occurrences(payload->text, "\\exit 0"), 1U);
  EXPECT_NE(payload->text.find("\\trap -p ERR DEBUG"), std::string::npos);
  EXPECT_NE(payload->text.find("/usr/bin/head -c 65537"), std::string::npos);
  const std::size_t trap = payload->text.find("\\trap ");
  const std::size_t opening = payload->text.find(":BEGIN");
  const std::size_t saved_status = payload->text.find("\\set -- \"$?\"");
  const std::size_t closing = payload->text.find("\"$1\"");
  ASSERT_NE(trap, std::string::npos);
  ASSERT_NE(opening, std::string::npos);
  ASSERT_NE(saved_status, std::string::npos);
  ASSERT_NE(closing, std::string::npos);
  EXPECT_LT(trap, opening);
  EXPECT_LT(saved_status, closing);
}

TEST(McpTools, ShellCommandPayloadRetriesEveryCandidateCollision) {
  const std::string first(32U, '1');
  const std::string second(32U, '2');
  const std::string third(32U, '3');
  const std::string fourth(32U, '4');
  const auto marker = [](const std::string& nonce) {
    return "__LIBTMUX_MCP_DONE_" + nonce + "__";
  };
  const std::array<std::string, 7> candidates{
      "short", first, first, second, third, std::string(32U, 'A'), fourth};
  std::size_t calls = 0U;
  const auto payload = libtmux::mcp::detail::shell_command_payload(
      "command " + marker(first), "/tmp/" + marker(second) + "/tmux",
      "/tmp/" + marker(third) + ".sock", "bash",
      [&] { return candidates.at(calls++); });
  ASSERT_TRUE(payload.has_value()) << payload.error().message;
  EXPECT_EQ(calls, candidates.size());
  EXPECT_EQ(payload->marker, marker(fourth));
  EXPECT_EQ(payload->text.find(payload->marker), std::string::npos);

  calls = 0U;
  const auto exhausted = libtmux::mcp::detail::shell_command_payload(
      "true", "/opt/tmux", "/tmp/mcp.sock", "bash", [&] {
        ++calls;
        return std::string{"invalid"};
      });
  ASSERT_FALSE(exhausted.has_value());
  EXPECT_EQ(calls, 32U);
  EXPECT_NE(exhausted.error().message.find("collision-free"), std::string::npos);
}

TEST(McpTools, ShellCommandPayloadKeepsArbitraryCallerSyntaxInsideEval) {
  const std::string command = "printf output; echo tail\n'quote' # trailing\nexit 23";
  const auto payload = libtmux::mcp::detail::shell_command_payload(
      command, "/opt/tmux", "/tmp/mcp.sock", "bash",
      [] { return std::string(32U, 'b'); });
  ASSERT_TRUE(payload.has_value()) << payload.error().message;
  EXPECT_NE(payload->text.find("printf output"), std::string::npos);
  EXPECT_NE(payload->text.find("echo tail"), std::string::npos);
  EXPECT_NE(payload->text.find("# trailing"), std::string::npos);
  EXPECT_NE(payload->text.find("exit 23"), std::string::npos);
  EXPECT_EQ(payload->text.find(payload->marker), std::string::npos);
}

TEST(McpTools, ShellCommandPayloadRejectsControlBytesInRetainedEndpoint) {
  std::vector<unsigned char> controls;
  for (unsigned int value = 0U; value <= 0x1FU; ++value) {
    controls.push_back(static_cast<unsigned char>(value));
  }
  controls.push_back(0x7FU);

  for (const unsigned char control : controls) {
    std::string executable{"/opt/tmux"};
    executable.push_back(static_cast<char>(control));
    const auto executable_result = libtmux::mcp::detail::shell_command_payload(
        "true", executable, "/tmp/mcp.sock", "bash",
        [] { return std::string(32U, 'c'); });
    ASSERT_FALSE(executable_result.has_value()) << static_cast<unsigned int>(control);
    EXPECT_NE(executable_result.error().message.find("control byte"),
              std::string::npos);

    std::string socket{"/tmp/mcp.sock"};
    socket.push_back(static_cast<char>(control));
    const auto socket_result = libtmux::mcp::detail::shell_command_payload(
        "true", "/opt/tmux", socket, "bash", [] { return std::string(32U, 'd'); });
    ASSERT_FALSE(socket_result.has_value()) << static_cast<unsigned int>(control);
    EXPECT_NE(socket_result.error().message.find("control byte"), std::string::npos);
  }
}

TEST(McpTools, ShellCommandPayloadRequiresAnAbsoluteRetainedEndpoint) {
  const auto payload = libtmux::mcp::detail::shell_command_payload(
      "true", "/opt/tmux", "relative.sock", "bash",
      [] { return std::string(32U, 'e'); });

  ASSERT_FALSE(payload.has_value());
  EXPECT_NE(payload.error().message.find("absolute"), std::string::npos);
}

TEST(McpTools, ShellCommandPayloadPreservesNonControlEndpointBytes) {
  std::string executable{"/opt/tmux !#$&()+,-.;=@[]^_{}~"};
  executable.push_back(static_cast<char>(0x80U));
  std::string socket{"/tmp/mcp !#$&()+,-.;=@[]^_{}~.sock"};
  socket.push_back(static_cast<char>(0xFFU));
  const auto payload = libtmux::mcp::detail::shell_command_payload(
      "true", executable, socket, "bash", [] { return std::string(32U, 'e'); });
  ASSERT_TRUE(payload.has_value()) << payload.error().message;
  EXPECT_NE(payload->text.find(executable), std::string::npos);
  EXPECT_NE(payload->text.find(socket), std::string::npos);
}

TEST(McpTools, ExecutableResolutionUsesPathOrderAndCanonicalFiles) {
  ExecutableTree tree;
  const std::filesystem::path first = tree.executable("first");
  static_cast<void>(tree.executable("second"));
  const auto resolved = libtmux::mcp::detail::resolve_executable(
      (tree.root() / "first").string() + ":" + (tree.root() / "second").string(),
      tree.root());
  ASSERT_TRUE(resolved.has_value()) << resolved.error().message;
  EXPECT_EQ(*resolved, std::filesystem::canonical(first).string());

  const std::filesystem::path current = tree.executable("current");
  const auto empty_component = libtmux::mcp::detail::resolve_executable(
      ":" + (tree.root() / "second").string(), current.parent_path());
  ASSERT_TRUE(empty_component.has_value()) << empty_component.error().message;
  EXPECT_EQ(*empty_component, std::filesystem::canonical(current).string());
}

TEST(McpTools, ExecutableResolutionSkipsUnusableEntriesAndHasNoFixedFallback) {
  ExecutableTree tree;
  static_cast<void>(tree.executable("not-executable", false));
  std::filesystem::create_directories(tree.root() / "directory" / "tmux");
  const std::filesystem::path actual = tree.executable("cs-path");
  const std::filesystem::path link = tree.root() / "linked" / "tmux";
  std::filesystem::create_directories(link.parent_path());
  std::filesystem::create_symlink(actual, link);
  const std::string search = (tree.root() / "not-executable").string() + ":" +
                             (tree.root() / "directory").string() + ":" +
                             (tree.root() / "linked").string();
  const auto resolved = libtmux::mcp::detail::resolve_executable(search, tree.root());
  ASSERT_TRUE(resolved.has_value()) << resolved.error().message;
  EXPECT_EQ(*resolved, std::filesystem::canonical(actual).string());

  const auto cs_path = libtmux::mcp::detail::resolve_executable(
      (tree.root() / "cs-path").string(), tree.root());
  ASSERT_TRUE(cs_path.has_value()) << cs_path.error().message;
  EXPECT_EQ(*cs_path, std::filesystem::canonical(actual).string());
  EXPECT_FALSE(
      libtmux::mcp::detail::resolve_executable("", tree.root() / "empty").has_value());
}

TEST(McpTools, ShellCommandCompletionRequiresAnExactBoundedStatusRecord) {
  const std::string marker = "__LIBTMUX_MCP_DONE_nonce__";
  const std::string prefix = "old\n\n" + marker + ":BEGIN\noutput\n";
  const std::array<std::pair<std::string_view, std::optional<int>>, 9> cases{{
      {"0", 0},
      {"23", 23},
      {"255", 255},
      {"", std::nullopt},
      {"-1", std::nullopt},
      {"23x", std::nullopt},
      {"23\t", std::nullopt},
      {"256", std::nullopt},
      {"%s", std::nullopt},
  }};
  for (const auto& [status, expected] : cases) {
    const std::string capture =
        prefix + "\n" + marker + ":" + std::string{status} + "\nprompt";
    const auto parsed = libtmux::mcp::detail::shell_command_completion(
        capture, marker, std::string_view{"old\n"}.size());
    ASSERT_EQ(parsed.has_value(), expected.has_value()) << status;
    if (expected.has_value()) {
      EXPECT_EQ(parsed->exit_code, *expected);
      EXPECT_EQ(
          capture.substr(parsed->text_begin, parsed->record_begin - parsed->text_begin),
          "output\n");
    }
  }

  const std::string evicted = "retained\n\n" + marker + ":23\nprompt";
  const auto parsed_evicted =
      libtmux::mcp::detail::shell_command_completion(evicted, marker);
  ASSERT_TRUE(parsed_evicted.has_value());
  EXPECT_EQ(parsed_evicted->exit_code, 23);
  EXPECT_EQ(evicted.substr(parsed_evicted->text_begin,
                           parsed_evicted->record_begin - parsed_evicted->text_begin),
            "retained\n");
  const std::string padded =
      "old\n\n" + marker + ":BEGIN   \noutput\n\n" + marker + ":23  \nprompt";
  const auto parsed_padded =
      libtmux::mcp::detail::shell_command_completion(padded, marker);
  ASSERT_TRUE(parsed_padded.has_value());
  EXPECT_EQ(parsed_padded->exit_code, 23);
  EXPECT_EQ(padded.substr(parsed_padded->text_begin,
                          parsed_padded->record_begin - parsed_padded->text_begin),
            "output\n");
  EXPECT_FALSE(libtmux::mcp::detail::shell_command_completion(
                   "\n" + marker + ":BEGIN\n\n" + marker + ":0", marker)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::shell_command_completion(
                   "\n" + marker + ":BEGIN\t\noutput\n\n" + marker + ":0\n", marker)
                   .has_value());
  EXPECT_FALSE(libtmux::mcp::detail::shell_command_completion(
                   "\n" + marker + "_lookalike:0\n", marker)
                   .has_value());
  const std::string old_record = "\n" + marker + ":23\nretained";
  EXPECT_FALSE(libtmux::mcp::detail::shell_command_completion(
                   old_record, marker, old_record.find("retained"))
                   .has_value());
}

TEST(McpToolsTmux, PaneInputPreflightReadsFreshState) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  const libtmux::Pane pane = panes->front();
  EXPECT_FALSE(pane.in_mode());

  ASSERT_TRUE(pane.enter_copy_mode().has_value());
  const auto guarded = libtmux::mcp::detail::preflight_pane_input(
      server, pane.id().str(), libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_FALSE(guarded.has_value());
  EXPECT_NE(guarded.error().message.find(pane.id().str()), std::string::npos);
  EXPECT_EQ(guarded.error().message.find("scripted expansion failure"),
            std::string::npos);

  ASSERT_TRUE(pane.leave_mode().has_value());
  ASSERT_TRUE(server.run({"select-pane", "-t", pane.id().str(), "-d"}).has_value());
  const auto input_off = libtmux::mcp::detail::preflight_pane_input(
      server, pane.id().str(), libtmux::mcp::detail::PaneInputScope::target_only);
  ASSERT_FALSE(input_off.has_value());
  EXPECT_NE(input_off.error().message.find("disabled"), std::string::npos);
  ASSERT_TRUE(server.run({"select-pane", "-t", pane.id().str(), "-e"}).has_value());
  EXPECT_TRUE(
      libtmux::mcp::detail::preflight_pane_input(
          server, pane.id().str(), libtmux::mcp::detail::PaneInputScope::target_only)
          .has_value());
}

TEST(McpToolsTmux, CreatesAWindowAndTypesIntoItsPane) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "paste_text staging");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto tools = all_tools();
  const std::string session{fixture->session_name()};

  const auto created = tools.call(
      server, "create_window", Arguments{{"session", session}, {"name", "from-mcp"}});
  ASSERT_TRUE(created.has_value()) << created.error().message;
  const std::string window_id = string_field(*created, "window_id");
  EXPECT_EQ(window_id.front(), '@');

  const auto typed = tools.call(server, "paste_text",
                                Arguments{{"paneId", window_id}, {"text", "marker"}});
  ASSERT_TRUE(typed.has_value()) << typed.error().message;

  const auto listed = tools.call(server, "list_panes", {});
  ASSERT_TRUE(listed.has_value()) << listed.error().message;
  const auto& panes =
      std::get<StructuredValue::Array>(listed->structured.at("panes").value);
  EXPECT_TRUE(std::ranges::any_of(panes, [&window_id](const StructuredValue& value) {
    const auto& pane = std::get<StructuredValue::Object>(value.value);
    return std::get<std::string>(pane.at("window_id").value) == window_id;
  }));
}

TEST(McpToolsTmux, PasteTextIsRefusedBefore34WithoutStagingABuffer) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto version = server.tmux_version();
  ASSERT_TRUE(version.has_value());
  if (*version >= libtmux::Version{.major = 3, .minor = 4}) {
    GTEST_SKIP() << "paste_text stages a buffer from 3.4; this lane has no refusal";
  }
  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value() && !panes->empty());

  const auto typed =
      all_tools().call(server, "paste_text",
                       Arguments{{"paneId", std::string{panes->front().id().str()}},
                                 {"text", "marker"}});
  ASSERT_FALSE(typed.has_value());
  EXPECT_NE(typed.error().message.find("3.4"), std::string::npos);
  const auto buffers = server.buffers().list();
  ASSERT_TRUE(buffers.has_value());
  EXPECT_TRUE(buffers->empty()) << "nothing may be staged when cleanup cannot be exact";
}

TEST(McpToolsTmux, SelectLayoutRefusesALeadingDashInsteadOfRunningItAsAFlag) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto windows = server.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_EQ(windows->size(), 1U);
  const auto window = windows->front();
  ASSERT_TRUE(window.split().has_value());
  ASSERT_TRUE(window.split().has_value());
  ASSERT_TRUE(window.select_layout("tiled").has_value());
  ASSERT_TRUE(window.select_layout("main-vertical").has_value());
  const auto before = server.window(window.id().str());
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  const std::string main_vertical_layout{before->layout()};
  const std::string window_id{window.id().str()};

  const auto tools = all_tools();
  // Unguarded, tmux reads a leading "-o" as its own undo flag rather than a
  // layout value; an agent-facing tool must be at least as defensive as the
  // library's own client-side checks.
  const auto refused = tools.call(server, "select_layout",
                                  Arguments{{"windowId", window_id}, {"layout", "-o"}});
  ASSERT_FALSE(refused.has_value());
  EXPECT_TRUE(refused.error().caller_error);

  const auto inspected =
      tools.call(server, "get_window_info", Arguments{{"windowId", window_id}});
  ASSERT_TRUE(inspected.has_value()) << inspected.error().message;
  const auto& reported =
      std::get<StructuredValue::Object>(inspected->structured.at("window").value);
  EXPECT_EQ(std::get<std::string>(reported.at("layout").value), main_vertical_layout)
      << "\"-o\" ran as tmux's undo flag instead of being refused";
}

// An agent's ordinary paste_text-then-Enter-then-wait_for_text sequence
// must not report a match against the keystrokes it just typed (the
// command's own echo) rather than against output the shell produced by
// running them.
//
// A plain `echo <marker>` is not enough to prove this: three separate MCP
// round trips already give a shell time to run it and print a fresh prompt
// before `wait_for_text` ever looks, so its first capture is often already
// confirmed output rather than the echo this is testing for. `sleep`
// guarantees the capture-at-entry check lands while only the echo — the
// literal command line, marker included — is on screen.
TEST(McpToolsTmux, WaitForTextAfterSendKeysDoesNotMatchTheEchoedCommandLine) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "paste_text staging");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const std::string pane_id{panes->front().id().str()};
  const auto tools = all_tools();

  const std::string marker{"MCPMARKER-D10-42"};
  const auto typed =
      tools.call(server, "paste_text",
                 Arguments{{"paneId", pane_id}, {"text", "sleep 1; echo " + marker}});
  ASSERT_TRUE(typed.has_value()) << typed.error().message;
  const auto submitted = tools.call(server, "send_keys",
                                    Arguments{{"paneId", pane_id}, {"keys", "Enter"}});
  ASSERT_TRUE(submitted.has_value()) << submitted.error().message;

  const auto waited = tools.call(
      server, "wait_for_text",
      Arguments{{"target", pane_id}, {"text", marker}, {"timeout_ms", "8000"}});
  ASSERT_TRUE(waited.has_value()) << waited.error().message;
  EXPECT_TRUE(std::get<bool>(waited->structured.at("matched").value));
  EXPECT_FALSE(std::get<bool>(waited->structured.at("timed_out").value));
  const std::string mode = string_field(*waited, "mode");
  EXPECT_NE(mode, "capture-at-entry")
      << "matched the pane's already-visible content (the typed command line "
         "included) rather than output the shell produced by running it. text="
      << string_field(*waited, "text");
  EXPECT_NE(mode, "capture-after-control-connect") << string_field(*waited, "text");
}

// A command that was never submitted must never read as `matched:true`,
// however long the wait runs. Typed but never submitted, the marker sits on
// the pane's one and only row for as long as the wait runs, so nothing ever
// confirms it — proving a short-timeout wait reports a plain, honest
// timeout rather than a disguised false positive.
//
// The marker is padded past the pane's 80-column width (ScopedTmuxServer's
// default, unset by this test) so it wraps onto a second physical row by
// itself, regardless of any prompt in front of it — a shell prompt long
// enough to push an unpadded marker across that same boundary is what broke
// this on a macOS CI runner with a long hostname; capture-pane needs `-J`
// (rejoin what tmux only wrapped for display) or a search spanning the
// wrap point never finds it. Padding here rather than relying on the
// runner's own prompt length makes the wrap - and this proof - the same on
// every platform.
TEST(McpToolsTmux, WaitForTextNeverMatchesACommandThatWasNeverSubmitted) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "paste_text staging");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const std::string pane_id{panes->front().id().str()};
  const auto tools = all_tools();

  const std::string marker{"MCPMARKER-D10-UNSUBMITTED-" + std::string(80U, 'X')};
  const auto typed = tools.call(server, "paste_text",
                                Arguments{{"paneId", pane_id}, {"text", marker}});
  ASSERT_TRUE(typed.has_value()) << typed.error().message;

  const auto waited = tools.call(
      server, "wait_for_text",
      Arguments{{"target", pane_id}, {"text", marker}, {"timeout_ms", "300"}});
  ASSERT_TRUE(waited.has_value()) << waited.error().message;
  const std::string text = string_field(*waited, "text");
  EXPECT_FALSE(std::get<bool>(waited->structured.at("matched").value))
      << "reported a match for a command that was never submitted; text=\"" << text
      << "\"";
  EXPECT_TRUE(std::get<bool>(waited->structured.at("timed_out").value));
  EXPECT_TRUE(std::get<bool>(waited->structured.at("matched_at_entry").value))
      << "the pasted, unsubmitted marker was on screen before the wait even started";
  EXPECT_TRUE(string_field(*waited, "mode").ends_with("-unconfirmed"))
      << string_field(*waited, "mode");
}

// The same not-yet-submitted line, unchanged, can be pushed off the pane's
// last row by output the pane produces for an unrelated reason - an
// interactive shell's own startup redraw is one real source of this, but
// the check that alone (confining a match to the pane's current last row)
// does not catch it once something else has moved the line off that row.
// Reproduced here with a real background job on a plain `sh` pane instead
// of a particular shell's startup, so the proof does not depend on any
// shell configuration: a bare `echo` prints only the newline that ends the
// pending row, then `echo BGMARK` lands on a fresh row below it - the
// pending row's own text never changes, only its position does.
TEST(McpToolsTmux, WaitForTextDoesNotMatchAPendingLineOutputPushesOffTheActiveRow) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "paste_text staging");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto session = server.new_session({.name = "redraw-guard", .shell_command = "sh"});
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  auto panes = session->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const std::string pane_id{panes->front().id().str()};
  const auto tools = all_tools();

  const auto background =
      tools.call(server, "paste_text",
                 Arguments{{"paneId", pane_id},
                           {"text", "(sleep 1; echo; echo BGMARK-D1) &"},
                           {"enter", "true"}});
  ASSERT_TRUE(background.has_value()) << background.error().message;

  const std::string marker{"MCPMARKER-D1-PENDING"};
  const auto typed = tools.call(
      server, "paste_text", Arguments{{"paneId", pane_id}, {"text", "echo " + marker}});
  ASSERT_TRUE(typed.has_value()) << typed.error().message;

  const auto waited = tools.call(
      server, "wait_for_text",
      Arguments{{"target", pane_id}, {"text", marker}, {"timeout_ms", "2000"}});
  ASSERT_TRUE(waited.has_value()) << waited.error().message;
  const std::string text = string_field(*waited, "text");
  EXPECT_FALSE(std::get<bool>(waited->structured.at("matched").value))
      << "matched the pending, unsubmitted marker line after unrelated output "
         "pushed it off the pane's active row; text=\""
      << text << "\"";
  EXPECT_TRUE(std::get<bool>(waited->structured.at("timed_out").value));
}

TEST(McpToolsTmux, LiteralizesTmuxFormatBearingStateOnce) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto windows = server.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_EQ(windows->size(), 1U);
  const std::string window_id{windows->front().id().str()};
  const std::string literal_name{"literal-#{session_name}"};
  const auto tools = all_tools();

  const auto renamed =
      tools.call(server, "rename_window",
                 Arguments{{"windowId", window_id}, {"name", literal_name}});
  ASSERT_TRUE(renamed.has_value()) << renamed.error().message;
  const auto inspected =
      tools.call(server, "get_window_info", Arguments{{"windowId", window_id}});
  ASSERT_TRUE(inspected.has_value()) << inspected.error().message;
  const auto& window =
      std::get<StructuredValue::Object>(inspected->structured.at("window").value);
  EXPECT_EQ(std::get<std::string>(window.at("name").value), literal_name);
}

TEST(McpTools, EveryToolDeclaresANameAndDescription) {
  // The set must be named: tools() returns a reference into it, and a
  // range-for over the temporary would outlive what it borrows.
  const auto tools = all_tools();
  for (const auto& tool : tools.tools()) {
    EXPECT_FALSE(tool.name.empty());
    EXPECT_FALSE(tool.description.empty());
  }
  EXPECT_EQ(tools.tools().size(), 45U);
}

// Each tool's own sentence leads its description, ahead of the shared
// authority-disclosure sentence, so a client's first line is never generic.
TEST(McpTools, NoTwoToolDescriptionsShareAFirstSentence) {
  const auto tools = all_tools();
  std::map<std::string, std::string, std::less<>> owner_by_first_sentence;
  for (const auto& tool : tools.tools()) {
    const auto period = tool.description.find(". ");
    const std::string first_sentence = period == std::string::npos
                                           ? tool.description
                                           : tool.description.substr(0, period + 1U);
    const auto [existing, inserted] =
        owner_by_first_sentence.emplace(first_sentence, tool.name);
    EXPECT_TRUE(inserted) << tool.name << " and " << existing->second
                          << " share the first sentence \"" << first_sentence << "\"";
  }
}

TEST(McpTools, CapabilityManifestMatchesThePinnedCrossPortInventory) {
  const auto tools = all_tools();
  const std::array<std::pair<std::string_view, Toolset>, 45> expected{{
      {"list_sessions", Toolset::inspect},
      {"list_windows", Toolset::inspect},
      {"list_panes", Toolset::inspect},
      {"get_server_info", Toolset::inspect},
      {"get_session_info", Toolset::inspect},
      {"get_window_info", Toolset::inspect},
      {"get_pane_info", Toolset::inspect},
      {"capture_pane", Toolset::inspect},
      {"capture_since", Toolset::inspect},
      {"snapshot_pane", Toolset::inspect},
      {"search_panes", Toolset::inspect},
      {"find_pane_by_position", Toolset::inspect},
      {"wait_for_text", Toolset::inspect},
      {"get_tmux_variables", Toolset::inspect},
      {"show_option", Toolset::inspect},
      {"show_environment", Toolset::inspect},
      {"show_hooks", Toolset::inspect},
      {"call_read_tools_batch", Toolset::inspect},
      {"rename_session", Toolset::manage},
      {"rename_window", Toolset::manage},
      {"select_window", Toolset::manage},
      {"select_pane", Toolset::manage},
      {"select_layout", Toolset::manage},
      {"resize_window", Toolset::manage},
      {"resize_pane", Toolset::manage},
      {"move_window", Toolset::manage},
      {"swap_pane", Toolset::manage},
      {"set_pane_title", Toolset::manage},
      {"wait_for_channel", Toolset::manage},
      {"signal_channel", Toolset::manage},
      {"set_mouse_enabled", Toolset::manage},
      {"set_history_limit", Toolset::manage},
      {"create_session", Toolset::execute},
      {"create_window", Toolset::execute},
      {"split_window", Toolset::execute},
      {"respawn_pane", Toolset::execute},
      {"run_shell_command", Toolset::execute},
      {"send_keys", Toolset::execute},
      {"send_keys_batch", Toolset::execute},
      {"paste_text", Toolset::execute},
      {"set_synchronize_panes", Toolset::execute},
      {"clear_pane_scrollback", Toolset::teardown},
      {"kill_pane", Toolset::teardown},
      {"kill_window", Toolset::teardown},
      {"kill_session", Toolset::teardown},
  }};

  ASSERT_EQ(tools.tools().size(), expected.size());
  for (std::size_t index = 0; index < expected.size(); ++index) {
    EXPECT_EQ(tools.tools()[index].name, expected[index].first) << index;
    EXPECT_EQ(tools.tools()[index].toolset, expected[index].second) << index;
  }

  const auto schema_names = [&tools](std::string_view name) {
    std::set<std::string, std::less<>> result;
    const ToolDefinition* const tool = tools.find(name);
    EXPECT_NE(tool, nullptr) << name;
    if (tool != nullptr) {
      for (const auto& parameter : tool->schema.input) {
        result.insert(parameter.name);
      }
    }
    return result;
  };
  EXPECT_EQ(schema_names("create_session"),
            (std::set<std::string, std::less<>>{"height", "name", "startDirectory",
                                                "width", "windowName"}));
  EXPECT_EQ(schema_names("create_window"),
            (std::set<std::string, std::less<>>{"name", "session", "startDirectory"}));
  EXPECT_EQ(
      schema_names("split_window"),
      (std::set<std::string, std::less<>>{"direction", "paneId", "startDirectory"}));
  EXPECT_EQ(schema_names("respawn_pane"),
            (std::set<std::string, std::less<>>{"force", "killFirst", "paneId",
                                                "startDirectory"}));
  for (const std::string_view name :
       {"create_session", "create_window", "split_window", "respawn_pane"}) {
    const ToolDefinition* const tool = tools.find(name);
    ASSERT_NE(tool, nullptr) << name;
    EXPECT_EQ(tool->toolset, Toolset::execute);
    EXPECT_EQ(tool->authority.process_reach, ProcessReach::configured_process);
  }
  const ToolDefinition* const batch = tools.find("call_read_tools_batch");
  ASSERT_NE(batch, nullptr);
  EXPECT_TRUE(batch->description.ends_with(
      "Read pane output; accepts no client-supplied executable input. Returned "
      "content may be sensitive or untrusted."));
  const ToolDefinition* const capture_since = tools.find("capture_since");
  ASSERT_NE(capture_since, nullptr);
  EXPECT_EQ(capture_since->authority.effects, std::set{Effect::observe});
  EXPECT_EQ(batch->authority.effects, std::set{Effect::observe});
  for (const auto& [tool_name, field_name] :
       {std::pair{"rename_session", "name"}, std::pair{"rename_window", "name"},
        std::pair{"set_pane_title", "title"}}) {
    const ToolDefinition* const tool = tools.find(tool_name);
    ASSERT_NE(tool, nullptr) << tool_name;
    EXPECT_EQ(tool->authority.input_sinks.at(field_name),
              (std::set{Sink{InputSink::tmux_state, NestedAuthority::none},
                        Sink{InputSink::tmux_format, NestedAuthority::controlled,
                             InputControl::double_hash_once}}))
        << tool_name;
  }
}

TEST(McpTools, CapabilityRegistryOwnsTheCurrentSurface) {
  const auto built = default_tools(ToolSelection::all());
  ASSERT_TRUE(built.has_value()) << built.error();
  const ToolRegistry& tools = *built;
  ASSERT_EQ(tools.tools().size(), 45U);

  struct Expected {
    std::string_view name;
    Toolset toolset;
    ProcessReach reach;
    std::set<Effect> effects;
    std::set<OutputClass> outputs;
    bool secrets;
    bool untrusted;
    std::string_view opener;
  };
  const std::array expected{
      Expected{"list_sessions",
               Toolset::inspect,
               ProcessReach::none,
               {Effect::observe},
               {OutputClass::tmux_metadata},
               false,
               false,
               "Inspect tmux metadata; accepts no client-supplied executable input."},
      Expected{"capture_pane",
               Toolset::inspect,
               ProcessReach::none,
               {Effect::observe},
               {OutputClass::tmux_metadata, OutputClass::terminal_content},
               true,
               true,
               "Read pane output; accepts no client-supplied executable input. "
               "Returned content may be sensitive or untrusted."},
      Expected{"show_option",
               Toolset::inspect,
               ProcessReach::none,
               {Effect::observe},
               {OutputClass::tmux_metadata, OutputClass::configured_command},
               false,
               true,
               "Read configured tmux commands; accepts no client-supplied executable "
               "input. Returned values may contain executable configuration."},
      Expected{"create_session",
               Toolset::execute,
               ProcessReach::configured_process,
               {Effect::observe, Effect::change},
               {OutputClass::tmux_metadata},
               false,
               false,
               "Start a pane's configured process; accepts no command payload."},
      Expected{"paste_text",
               Toolset::execute,
               ProcessReach::pane_input,
               {Effect::observe, Effect::change},
               {OutputClass::tmux_metadata},
               false,
               true,
               "Send input to a pane's program; a shell that receives it runs it "
               "with your user's permissions."},
  };
  for (const Expected& item : expected) {
    const ToolDefinition* const tool = tools.find(item.name);
    ASSERT_NE(tool, nullptr) << item.name;
    EXPECT_EQ(tool->toolset, item.toolset);
    EXPECT_EQ(tool->authority.process_reach, item.reach);
    EXPECT_EQ(tool->authority.effects, item.effects);
    EXPECT_EQ(tool->authority.output_classes, item.outputs);
    EXPECT_EQ(tool->authority.may_expose_secrets, item.secrets);
    EXPECT_EQ(tool->authority.may_return_untrusted_content, item.untrusted);
    EXPECT_TRUE(tool->description.ends_with(item.opener));
    EXPECT_FALSE(tool->annotations.read_only);
    EXPECT_TRUE(tool->annotations.destructive);
    EXPECT_FALSE(tool->annotations.idempotent);
    EXPECT_TRUE(tool->annotations.open_world);
  }
}

TEST(McpTools, CapabilityRegistryRejectsInvalidDefinitions) {
  const auto built = default_tools(ToolSelection::all());
  ASSERT_TRUE(built.has_value()) << built.error();
  const ToolDefinition baseline = *built->find("paste_text");

  const auto rejected = [](ToolDefinition tool, std::string_view expected) {
    auto registry = ToolRegistry::create({std::move(tool)}, ToolSelection::all());
    ASSERT_FALSE(registry.has_value());
    EXPECT_NE(registry.error().find(expected), std::string::npos) << registry.error();
  };

  ToolDefinition invalid = baseline;
  invalid.authority.effects.clear();
  rejected(invalid, "effects must not be empty");
  invalid = baseline;
  invalid.schema.input.push_back(invalid.schema.input.front());
  invalid.schema.input.back().name = "missing";
  rejected(invalid, "missing input sinks: missing");
  invalid = baseline;
  invalid.authority.input_sinks.emplace(
      "extra", std::set{Sink{InputSink::none, NestedAuthority::none}});
  rejected(invalid, "extra input sinks: extra");
  invalid = baseline;
  invalid.authority.input_sinks.at("text").clear();
  rejected(invalid, "input sink set must not be empty: text");
  invalid = baseline;
  invalid.toolset = static_cast<Toolset>(255);
  rejected(invalid, "invalid toolset");
  invalid = baseline;
  invalid.authority.process_reach = static_cast<ProcessReach>(255);
  rejected(invalid, "invalid process reach");
  invalid = baseline;
  invalid.authority.effects = {static_cast<Effect>(255)};
  rejected(invalid, "invalid effect");
  invalid = baseline;
  invalid.authority.effects = {Effect::observe};
  rejected(invalid, "toolset/effect mismatch");
  invalid = baseline;
  invalid.authority.output_classes = {static_cast<OutputClass>(255)};
  rejected(invalid, "invalid output class");
  invalid = baseline;
  invalid.schema.input.front().type = static_cast<libtmux::mcp::ArgumentType>(255);
  rejected(invalid, "invalid schema field type");
  invalid = baseline;
  invalid.schema.input.front().type = libtmux::mcp::ArgumentType::boolean;
  invalid.schema.input.front().allow_empty = true;
  rejected(invalid, "only string schema fields may allow empty values");
  invalid = baseline;
  invalid.schema.output = static_cast<OutputShape>(255);
  rejected(invalid, "invalid output schema");
  invalid = baseline;
  invalid.authority.input_sinks.at("text") = {
      Sink{static_cast<InputSink>(255), NestedAuthority::none}};
  rejected(invalid, "invalid input sink");
  invalid = baseline;
  invalid.authority.input_sinks.at("text") = {
      Sink{InputSink::pane_input, static_cast<NestedAuthority>(255)}};
  rejected(invalid, "invalid nested authority");
  invalid = baseline;
  invalid.authority.input_sinks.at("paneId") = {
      Sink{InputSink::tmux_lookup, NestedAuthority::controlled}};
  rejected(invalid, "non-executable sink has nested authority");
  invalid = baseline;
  invalid.authority.input_sinks.at("text") = {
      Sink{InputSink::pane_input, NestedAuthority::none}};
  rejected(invalid, "executable sink lacks nested authority");
  invalid = baseline;
  invalid.authority.input_sinks.at("text") = {
      Sink{InputSink::tmux_format, NestedAuthority::unrestricted}};
  rejected(invalid, "unrestricted tmux-format is prohibited");
  invalid = baseline;
  invalid.authority.process_reach = ProcessReach::configured_process;
  rejected(invalid, "configured-process accepts no executable input sink");
  invalid = baseline;
  invalid.authority.process_reach = ProcessReach::none;
  rejected(invalid, "pane-input reach/sink mismatch");
  invalid = baseline;
  invalid.description = "Type pane text.";
  rejected(invalid, "description has the wrong controlled opener");
  invalid = baseline;
  invalid.annotations.read_only = true;
  rejected(invalid, "annotations must be conservative");
  invalid = baseline;
  invalid.handler = {};
  rejected(invalid, "handler is missing");

  auto duplicate = ToolRegistry::create({baseline, baseline}, ToolSelection::all());
  ASSERT_FALSE(duplicate.has_value());
  EXPECT_NE(duplicate.error().find("duplicate tool: paste_text"), std::string::npos);

  ToolSelection invalid_selection;
  invalid_selection.toolsets = {static_cast<Toolset>(255)};
  const auto bad_selection = ToolRegistry::create({baseline}, invalid_selection);
  ASSERT_FALSE(bad_selection.has_value());
  EXPECT_NE(bad_selection.error().find("invalid selected toolset"), std::string::npos);
}

TEST(McpTools, CapabilityRegistryResolvesAllToolsetSubsetsAndNames) {
  const std::array<std::string_view, 4> toolsets{"inspect", "manage", "execute",
                                                 "teardown"};
  const auto names = [](const ToolRegistry& registry) {
    std::vector<std::string> result;
    for (const ToolDefinition& tool : registry.tools()) {
      result.push_back(tool.name);
    }
    return result;
  };
  for (unsigned mask = 0; mask < 16U; ++mask) {
    std::string forward;
    std::string reverse;
    for (unsigned bit = 0; bit < toolsets.size(); ++bit) {
      if ((mask & (1U << bit)) != 0U) {
        if (!forward.empty()) {
          forward += ',';
        }
        forward += toolsets[bit];
        if (!reverse.empty()) {
          reverse.insert(0, ",");
        }
        reverse.insert(0, toolsets[bit]);
      }
    }
    const auto selection = libtmux::mcp::parse_tool_selection(
        std::optional<std::string_view>{forward}, std::nullopt, std::nullopt);
    const auto reversed = libtmux::mcp::parse_tool_selection(
        std::optional<std::string_view>{reverse}, std::nullopt, std::nullopt);
    ASSERT_TRUE(selection.has_value()) << selection.error();
    ASSERT_TRUE(reversed.has_value()) << reversed.error();
    const auto selected = default_tools(*selection);
    const auto selected_reversed = default_tools(*reversed);
    ASSERT_TRUE(selected.has_value()) << selected.error();
    ASSERT_TRUE(selected_reversed.has_value()) << selected_reversed.error();
    const std::size_t expected =
        ((mask & 1U) != 0U ? 18U : 0U) + ((mask & 2U) != 0U ? 14U : 0U) +
        ((mask & 4U) != 0U ? 9U : 0U) + ((mask & 8U) != 0U ? 4U : 0U);
    EXPECT_EQ(selected->tools().size(), expected) << mask;
    EXPECT_EQ(names(*selected), names(*selected_reversed)) << mask;
  }

  ToolSelection selection;
  selection.include = {"capture_pane", "paste_text"};
  selection.exclude = {"paste_text"};
  const auto selected = default_tools(selection);
  ASSERT_TRUE(selected.has_value()) << selected.error();
  ASSERT_EQ(selected->tools().size(), 1U);
  EXPECT_EQ(selected->tools().front().name, "capture_pane");
  EXPECT_NE(selected->find("capture_pane"), nullptr);
  EXPECT_EQ(selected->find("paste_text"), nullptr);

  selection.include = {"unknown"};
  EXPECT_FALSE(default_tools(selection).has_value());
  selection.include.clear();
  selection.exclude = {"unknown"};
  EXPECT_FALSE(default_tools(selection).has_value());
}

TEST(McpTools, CapabilitySelectionParsesEmptyAndRejectsMalformedLists) {
  using OptionalText = std::optional<std::string_view>;
  const auto empty =
      libtmux::mcp::parse_tool_selection(OptionalText{""}, std::nullopt, std::nullopt);
  ASSERT_TRUE(empty.has_value()) << empty.error();
  EXPECT_TRUE(empty->toolsets.empty());

  const auto defaults =
      libtmux::mcp::parse_tool_selection(std::nullopt, std::nullopt, std::nullopt);
  ASSERT_TRUE(defaults.has_value()) << defaults.error();
  EXPECT_EQ(defaults->toolsets, (std::set{Toolset::inspect, Toolset::manage,
                                          Toolset::execute, Toolset::teardown}));

  const auto shared_defaults = libtmux::mcp::parse_tool_selection(
      std::nullopt, std::nullopt, std::nullopt, false);
  ASSERT_TRUE(shared_defaults.has_value()) << shared_defaults.error();
  EXPECT_EQ(shared_defaults->toolsets,
            (std::set{Toolset::inspect, Toolset::manage, Toolset::execute}));
  const auto explicit_teardown = libtmux::mcp::parse_tool_selection(
      OptionalText{"inspect,teardown"}, std::nullopt, std::nullopt, false);
  ASSERT_TRUE(explicit_teardown.has_value()) << explicit_teardown.error();
  EXPECT_TRUE(explicit_teardown->toolsets.contains(Toolset::teardown));

  for (const std::string_view malformed :
       {"inspect,", ",inspect", "inspect,,execute", "unknown"}) {
    EXPECT_FALSE(libtmux::mcp::parse_tool_selection(OptionalText{malformed},
                                                    std::nullopt, std::nullopt)
                     .has_value())
        << malformed;
  }
  EXPECT_FALSE(
      libtmux::mcp::parse_tool_selection(std::nullopt, OptionalText{""}, std::nullopt)
          .has_value());
  EXPECT_FALSE(libtmux::mcp::parse_tool_selection(std::nullopt, std::nullopt,
                                                  OptionalText{"capture_pane,"})
                   .has_value());
}

TEST(McpToolsTmux, ReadBatchReturnsPartialRowsAndHonorsContinue) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  ToolSelection selection;
  selection.include = {"call_read_tools_batch"};
  auto built = default_tools(selection);
  ASSERT_TRUE(built.has_value()) << built.error();
  Arguments arguments{{"onError", "continue"}};
  arguments.read_calls = {{"get_session_info", {}}, {"list_sessions", {}}};

  const auto result =
      built->call(connect(*fixture), "call_read_tools_batch", arguments);

  ASSERT_TRUE(result.has_value()) << result.error().message;
  EXPECT_EQ(std::get<std::int64_t>(result->structured.at("failed").value), 1);
  EXPECT_EQ(std::get<std::int64_t>(result->structured.at("succeeded").value), 1);
  EXPECT_EQ(std::get<std::string>(result->structured.at("onError").value), "continue");
  const auto& rows =
      std::get<StructuredValue::Array>(result->structured.at("results").value);
  ASSERT_EQ(rows.size(), 2U);
  const auto& failed_row = std::get<StructuredValue::Object>(rows[0].value);
  EXPECT_FALSE(std::get<bool>(failed_row.at("success").value));
  const auto& nested_error =
      std::get<StructuredValue::Object>(failed_row.at("result").value);
  EXPECT_TRUE(std::get<bool>(nested_error.at("isError").value));
  EXPECT_TRUE(
      std::holds_alternative<StructuredValue::Array>(nested_error.at("content").value));
  EXPECT_TRUE(std::get<bool>(
      std::get<StructuredValue::Object>(rows[1].value).at("success").value));
}

TEST(McpTools, ReadBatchCarriesCompleteRowsToTheProtocolLimiter) {
  auto complete = default_tools(ToolSelection::all());
  ASSERT_TRUE(complete.has_value()) << complete.error();
  const ToolDefinition* const source_batch = complete->find("call_read_tools_batch");
  ASSERT_NE(source_batch, nullptr);
  std::vector<ToolDefinition> definitions{*source_batch};
  const std::string payload(600U * 1024U, 'x');
  for (const std::string& name : source_batch->authority.nested_tools) {
    ToolDefinition nested = *complete->find(name);
    nested.schema.input.clear();
    nested.authority.input_sinks.clear();
    nested.handler = [payload](const Server&, const Arguments&,
                               const libtmux::mcp::CallContext&) -> ToolResult {
      return ToolOutput{.structured = {{"payload", payload}}};
    };
    definitions.push_back(std::move(nested));
  }
  ToolSelection selection;
  selection.include = {"call_read_tools_batch"};
  auto built = ToolRegistry::create(std::move(definitions), selection);
  ASSERT_TRUE(built.has_value()) << built.error();
  Arguments arguments;
  arguments.read_calls = {{"list_sessions", {}}, {"list_windows", {}}};
  auto server = Server::at_socket_name("mcp-batch-bounds");
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const auto result = built->call(*server, "call_read_tools_batch", arguments);

  ASSERT_TRUE(result.has_value()) << result.error().message;
  ASSERT_TRUE(result->maximum_response_bytes.has_value());
  EXPECT_EQ(*result->maximum_response_bytes, 1'000'000U);
  EXPECT_FALSE(std::get<bool>(result->structured.at("truncated").value));
  EXPECT_EQ(std::get<std::int64_t>(result->structured.at("truncatedBytes").value), 0);
  const auto& rows =
      std::get<StructuredValue::Array>(result->structured.at("results").value);
  ASSERT_EQ(rows.size(), 2U);
  EXPECT_TRUE(std::ranges::all_of(rows, [](const StructuredValue& value) {
    return !std::get<bool>(
        std::get<StructuredValue::Object>(value.value).at("resultTruncated").value);
  }));
  EXPECT_EQ(std::get<std::int64_t>(result->structured.at("succeeded").value), 2);
}

TEST(McpTools, CountsUtf8CodePointsLikeThePublishedSchema) {
  auto built = ToolRegistry::create(
      {ToolDefinition{
          .name = "unicode",
          .title = "Unicode",
          .description =
              "Validate a bounded Unicode string. Inspect tmux metadata; accepts no "
              "client-supplied executable input.",
          .toolset = Toolset::inspect,
          .authority = {.process_reach = ProcessReach::none,
                        .effects = {Effect::observe},
                        .output_classes = {OutputClass::tmux_metadata},
                        .may_expose_secrets = false,
                        .may_return_untrusted_content = true,
                        .amplifies_future_input = false,
                        .input_sinks = {{"value",
                                         {{InputSink::none, NestedAuthority::none}}}},
                        .nested_tools = {}},
          .annotations = libtmux::mcp::kConservativeAnnotations,
          .schema = {.input = {{.name = "value",
                                .description = "At most two characters.",
                                .type = libtmux::mcp::ArgumentType::string,
                                .required = true,
                                .minimum = std::nullopt,
                                .maximum = std::nullopt,
                                .maximum_length = 2U,
                                .allowed_values = {}}},
                     .output = OutputShape::pane_text},
          .handler = [](const Server&, const Arguments&,
                        const libtmux::mcp::CallContext&) -> ToolResult {
            return ToolOutput{.structured = {}};
          }}},
      ToolSelection::all());
  ASSERT_TRUE(built.has_value()) << built.error();
  ToolRegistry tools = std::move(*built);
  auto server = Server::at_socket_name("mcp-unicode-validation");
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const std::string face{"\xF0\x9F\x98\x80"};
  const auto accepted = tools.call(*server, "unicode", {{"value", face + face}});
  ASSERT_TRUE(accepted.has_value()) << accepted.error().message;

  const auto too_long = tools.call(*server, "unicode", {{"value", face + face + face}});
  ASSERT_FALSE(too_long.has_value());
  EXPECT_TRUE(too_long.error().caller_error);
  EXPECT_NE(too_long.error().message.find("2 characters"), std::string::npos);

  const std::vector<std::string> invalid{
      {static_cast<char>(0xC0), static_cast<char>(0x80)},
      {static_cast<char>(0xED), static_cast<char>(0xA0), static_cast<char>(0x80)},
      {static_cast<char>(0xF4), static_cast<char>(0x90), static_cast<char>(0x80),
       static_cast<char>(0x80)},
      {static_cast<char>(0xE2), static_cast<char>(0x82)},
  };
  for (const std::string& value : invalid) {
    const auto malformed = tools.call(*server, "unicode", {{"value", value}});
    ASSERT_FALSE(malformed.has_value());
    EXPECT_TRUE(malformed.error().caller_error);
    EXPECT_NE(malformed.error().message.find("valid UTF-8"), std::string::npos);
  }
}

TEST(McpTools, TmuxErrorIncludesKindAndDeliveryStatus) {
  const libtmux::CommandFailure failure{
      .kind = libtmux::FailureKind::missing,
      .delivery = libtmux::DeliveryStatus::replied,
      .exit_code = 0,
      .diagnostic = {},
  };
  const auto error = libtmux::mcp::detail::tmux_error(failure);
  EXPECT_FALSE(error.caller_error);
  EXPECT_NE(error.message.find(libtmux::to_string(libtmux::FailureKind::missing)),
            std::string::npos)
      << error.message;
  EXPECT_NE(error.message.find(libtmux::to_string(libtmux::DeliveryStatus::replied)),
            std::string::npos)
      << error.message;

  const libtmux::CommandFailure validation{
      .kind = libtmux::FailureKind::validation,
      .delivery = libtmux::DeliveryStatus::not_started,
      .exit_code = 0,
      .diagnostic = "bad target",
  };
  const auto caller_err = libtmux::mcp::detail::tmux_error(validation);
  EXPECT_TRUE(caller_err.caller_error);
  EXPECT_NE(caller_err.message.find("bad target"), std::string::npos);
  EXPECT_NE(
      caller_err.message.find(libtmux::to_string(libtmux::DeliveryStatus::not_started)),
      std::string::npos);
}

TEST(McpTools, CallContextCancelTokenCancelsWaitForText) {
  using namespace std::chrono_literals;
  auto backend = std::make_shared<DeadlineBackend>(6ms);
  const Server server = libtmux::detail::server_over(backend);
  libtmux::CancellationSource source;
  std::thread cancel{[&source] {
    std::this_thread::sleep_for(12ms);
    source.request_stop();
  }};
  libtmux::mcp::CallContext context;
  context.cancel = source.token();
  const auto started = std::chrono::steady_clock::now();
  const auto waited = all_tools().call(
      server, "wait_for_text",
      {{"target", "mcp"}, {"text", "never appears"}, {"timeout_ms", "1000"}}, context);
  const auto elapsed = std::chrono::steady_clock::now() - started;
  cancel.join();

  ASSERT_FALSE(waited.has_value());
  EXPECT_NE(waited.error().message.find("cancelled"), std::string::npos);
  EXPECT_FALSE(backend->timeouts().empty());
  EXPECT_LT(elapsed, 500ms);
}

TEST(McpTools, ValidatesParameterDefaultValue) {
  using libtmux::mcp::Parameter;
  auto complete = default_tools(ToolSelection::all());
  ASSERT_TRUE(complete.has_value()) << complete.error();
  const ToolDefinition* const base = complete->find("capture_pane");
  ASSERT_NE(base, nullptr);

  const auto build_with = [&](Parameter param) {
    ToolDefinition tool = *base;
    tool.schema.input = {std::move(param)};
    tool.authority.input_sinks = {
        {tool.schema.input.front().name,
         {libtmux::mcp::Sink{libtmux::mcp::InputSink::none}}}};
    return ToolRegistry::create({std::move(tool)}, ToolSelection::all());
  };

  const auto make_param = [](std::string name, libtmux::mcp::ArgumentType type,
                             bool required, std::optional<StructuredValue> def) {
    Parameter param;
    param.name = std::move(name);
    param.description = "test parameter";
    param.type = type;
    param.required = required;
    param.default_value = std::move(def);
    return param;
  };

  EXPECT_FALSE(build_with(make_param("flag", libtmux::mcp::ArgumentType::boolean, true,
                                     StructuredValue{false}))
                   .has_value());

  EXPECT_FALSE(build_with(make_param("flag", libtmux::mcp::ArgumentType::boolean, false,
                                     StructuredValue{"false"}))
                   .has_value());

  Parameter out_of_range = make_param("count", libtmux::mcp::ArgumentType::integer,
                                      false, StructuredValue{0});
  out_of_range.minimum = 1;
  out_of_range.maximum = 10;
  EXPECT_FALSE(build_with(std::move(out_of_range)).has_value());

  EXPECT_FALSE(build_with(make_param("mode", libtmux::mcp::ArgumentType::string, false,
                                     StructuredValue{""}))
                   .has_value());

  Parameter bad_enum = make_param("mode", libtmux::mcp::ArgumentType::string, false,
                                  StructuredValue{"ignore"});
  bad_enum.allowed_values = {"stop", "continue"};
  EXPECT_FALSE(build_with(std::move(bad_enum)).has_value());

  EXPECT_FALSE(build_with(make_param("items", libtmux::mcp::ArgumentType::string_array,
                                     false, StructuredValue{false}))
                   .has_value());

  Parameter valid_enum = make_param("mode", libtmux::mcp::ArgumentType::string, false,
                                    StructuredValue{"stop"});
  valid_enum.allowed_values = {"stop", "continue"};
  EXPECT_TRUE(build_with(std::move(valid_enum)).has_value());

  Parameter multibyte_ok =
      make_param("label", libtmux::mcp::ArgumentType::string, false,
                 StructuredValue{"\xF0\x9F\x98\x80\xF0\x9F\x98\x80"});
  multibyte_ok.maximum_length = 2;
  EXPECT_TRUE(build_with(std::move(multibyte_ok)).has_value());

  Parameter invalid_utf8 = make_param(
      "label", libtmux::mcp::ArgumentType::string, false,
      StructuredValue{std::string{static_cast<char>(0xC0), static_cast<char>(0x80)}});
  invalid_utf8.maximum_length = 4;
  EXPECT_FALSE(build_with(std::move(invalid_utf8)).has_value());
}

TEST(McpTools, EscapedFormatRequestMatchesWireGrammar) {
  constexpr std::array<std::string_view, 2> fields{"pane_id", "pane_title"};
  const std::string request = libtmux::Snapshot::format_request(fields);
  const std::string expected = libtmux::detail::format_request(fields);
  EXPECT_EQ(request, expected);
}

TEST(McpTools, ValidatesEveryNestedSendKeysBatchRowBeforeDispatch) {
  auto complete = default_tools(ToolSelection::all());
  ASSERT_TRUE(complete.has_value()) << complete.error();
  const ToolDefinition* const source = complete->find("send_keys_batch");
  ASSERT_NE(source, nullptr);
  ToolDefinition batch = *source;
  std::size_t dispatches = 0U;
  batch.handler = [&dispatches](const Server&, const Arguments&,
                                const libtmux::mcp::CallContext&) -> ToolResult {
    ++dispatches;
    return ToolOutput{.structured = {}};
  };
  auto built = ToolRegistry::create({std::move(batch)}, ToolSelection::all());
  ASSERT_TRUE(built.has_value()) << built.error();
  auto server = Server::at_socket_name("mcp-send-key-batch-validation");
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const std::string face{"\xF0\x9F\x98\x80"};
  const auto repeated = [&face](std::size_t count) {
    std::string value;
    value.reserve(face.size() * count);
    for (std::size_t index = 0U; index < count; ++index) {
      value += face;
    }
    return value;
  };
  const auto call = [&](FlatArguments operation) {
    Arguments arguments;
    arguments.send_key_operations.push_back(std::move(operation));
    return built->call(*server, "send_keys_batch", arguments);
  };

  const auto exact = call({{"paneId", repeated(512U)},
                           {"keys", repeated(4096U)},
                           {"enter", "true"},
                           {"literal", "false"}});
  ASSERT_TRUE(exact.has_value()) << exact.error().message;
  EXPECT_EQ(dispatches, 1U);

  const std::vector<FlatArguments> refused{
      {{"paneId", repeated(513U)}, {"keys", "Escape"}},
      {{"paneId", "%1"}, {"keys", repeated(4097U)}},
      {{"paneId", "%1"},
       {"keys", std::string{static_cast<char>(0xC0), static_cast<char>(0x80)}}},
      {{"paneId", "%1"}, {"keys", "Escape"}, {"force", "true"}},
      {{"paneId", "%1"}, {"keys", "Escape"}, {"literal", "yes"}},
      {{"paneId", "%1"}},
      {{"keys", "Escape"}},
  };
  for (const FlatArguments& operation : refused) {
    const auto rejected = call(operation);
    ASSERT_FALSE(rejected.has_value());
    EXPECT_TRUE(rejected.error().caller_error);
    EXPECT_EQ(dispatches, 1U) << rejected.error().message;
  }
}

TEST(McpTools, AppliesOneDeadlineToWaitStartupAndPolling) {
  using namespace std::chrono_literals;
  auto backend = std::make_shared<DeadlineBackend>(6ms);
  const Server server = libtmux::detail::server_over(backend);
  const auto started = std::chrono::steady_clock::now();
  const auto waited = all_tools().call(
      server, "wait_for_text",
      {{"target", "mcp"}, {"text", "never appears"}, {"timeout_ms", "30"}});
  const auto elapsed = std::chrono::steady_clock::now() - started;

  ASSERT_TRUE(waited.has_value()) << waited.error().message;
  EXPECT_TRUE(std::get<bool>(waited->structured.at("timed_out").value));
  EXPECT_FALSE(std::get<bool>(waited->structured.at("matched").value));
  EXPECT_LT(elapsed, 100ms);

  // A shared deadline shows in every later command asking for less, not in how
  // many commands fit: a loaded machine spends the same budget on fewer.
  const auto& timeouts = backend->timeouts();
  ASSERT_FALSE(timeouts.empty());
  for (std::size_t index = 0; index < timeouts.size(); ++index) {
    ASSERT_TRUE(timeouts[index].has_value());
    EXPECT_GT(*timeouts[index], 0ms);
    EXPECT_LE(*timeouts[index], 30ms);
    if (index > 0) {
      EXPECT_LE(*timeouts[index], *timeouts[index - 1]);
    }
  }
  if (timeouts.size() >= 2U) {
    EXPECT_LT(*timeouts.back(), *timeouts.front());
  }
}

TEST(McpTools, ObservesCancellationBetweenBoundedWaitCommands) {
  using namespace std::chrono_literals;
  auto backend = std::make_shared<DeadlineBackend>(6ms);
  const Server server = libtmux::detail::server_over(backend);
  std::atomic_bool cancelled{false};
  std::thread cancel{[&cancelled] {
    std::this_thread::sleep_for(10ms);
    cancelled.store(true);
  }};
  const auto started = std::chrono::steady_clock::now();
  const auto waited = all_tools().call(
      server, "wait_for_text",
      {{"target", "mcp"}, {"text", "never appears"}, {"timeout_ms", "1000"}},
      libtmux::mcp::CallContext{
          .is_cancelled = [&cancelled] { return cancelled.load(); }});
  const auto elapsed = std::chrono::steady_clock::now() - started;
  cancel.join();

  ASSERT_FALSE(waited.has_value());
  EXPECT_FALSE(waited.error().caller_error);
  EXPECT_EQ(waited.error().message, "request cancelled");
  // Well inside the 1000ms budget is the claim: cancellation ended the wait
  // rather than the deadline. A tighter bound measures the machine instead.
  EXPECT_LT(elapsed, 500ms);
}

TEST(McpTools, RejectsSearchWhenDeterministicWorkBudgetIsSpent) {
  auto pattern = libtmux::mcp::detail::BoundedRegex::compile("a*a*a*a");
  ASSERT_TRUE(pattern.has_value()) << pattern.error();
  std::size_t remaining_work = 7U;

  const auto matched = pattern->search("aaaaaaaa", remaining_work);

  ASSERT_FALSE(matched.has_value());
  EXPECT_EQ(matched.error(), "search matching work limit exceeded");
  EXPECT_EQ(remaining_work, 3U);
}

TEST(McpTools, RejectsWaitWhenDeterministicMatchingWorkBudgetIsSpent) {
  auto backend = std::make_shared<DeadlineBackend>(
      std::chrono::milliseconds{0}, std::string(9U * 1024U * 1024U, 'x'));
  const Server server = libtmux::detail::server_over(backend);

  const auto waited = all_tools().call(
      server, "wait_for_text",
      {{"target", "mcp"}, {"text", "never appears"}, {"timeout_ms", "1000"}});

  ASSERT_FALSE(waited.has_value());
  EXPECT_FALSE(waited.error().caller_error);
  EXPECT_NE(
      waited.error().message.find(libtmux::to_string(libtmux::FailureKind::truncated)),
      std::string::npos)
      << waited.error().message;
  EXPECT_NE(waited.error().message.find("wait matching work limit exceeded"),
            std::string::npos)
      << waited.error().message;
  EXPECT_NE(
      waited.error().message.find(libtmux::to_string(libtmux::DeliveryStatus::replied)),
      std::string::npos)
      << waited.error().message;
}

// A pane that resolved and then could not be read reports why it could not be
// read. `missing` is not only "no such pane": tmux also answers it for a server
// that went away and a session that no longer exists, and rewording all of them
// as a lookup failure hides the one fact a caller needs.
TEST(McpTools, WaitReportsWhyThePaneCouldNotBeReadAfterItResolved) {
  auto backend = std::make_shared<DeadlineBackend>(
      std::chrono::milliseconds{0}, std::string{},
      libtmux::CommandFailure{.kind = libtmux::FailureKind::missing,
                              .delivery = libtmux::DeliveryStatus::replied,
                              .exit_code = 1,
                              .diagnostic = "tmux has no session mcp"});
  const Server server = libtmux::detail::server_over(backend);

  const auto waited = all_tools().call(
      server, "wait_for_text",
      {{"target", "mcp"}, {"text", "never appears"}, {"timeout_ms", "1000"}});

  ASSERT_FALSE(waited.has_value());
  EXPECT_EQ(waited.error().message, "tmux has no session mcp");
}

TEST(McpToolsTmux, ReportsAPaneThatDisappearsDuringSearch) {
  auto started = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(started.has_value()) << started.error();
  auto fixture = std::make_unique<libtmux::test::ScopedTmuxServer>(*std::move(started));
  const std::string path = fixture->socket_path().string();
  bool stopped = false;
  auto server = Server::at_socket_path(
      path, [&fixture, &stopped](const libtmux::CommandReport& report) {
        if (!stopped && report.command.find("list-panes") != std::string_view::npos) {
          stopped = true;
          fixture.reset();
        }
      });
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const auto searched =
      all_tools().call(*server, "search_panes", Arguments{{"pattern", "anything"}});
  ASSERT_FALSE(searched.has_value());
  EXPECT_FALSE(searched.error().caller_error);
  EXPECT_FALSE(searched.error().message.empty());
}

TEST(McpTools, PreCancelledWaitForTextIssuesZeroCommands) {
  std::atomic<std::size_t> commands{0U};
  auto server = Server::at_socket_name(
      "mcp-wait-precancelled", [&](const libtmux::CommandReport&) {
        commands.fetch_add(1U, std::memory_order_relaxed);
      });
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  libtmux::CancellationSource source;
  EXPECT_TRUE(source.request_stop());
  libtmux::mcp::CallContext context;
  context.cancel = source.token();
  context.is_cancelled = [&] { return source.stop_requested(); };
  const auto waited = all_tools().call(
      *server, "wait_for_text",
      Arguments{{"target", "%0"}, {"text", "ready"}, {"timeout_ms", "500"}}, context);
  ASSERT_FALSE(waited.has_value());
  EXPECT_FALSE(waited.error().caller_error);
  EXPECT_EQ(waited.error().message, "request cancelled");
  EXPECT_EQ(commands.load(std::memory_order_relaxed), 0U);
}

// A daemon older than the floor, reached by a handle that was pinned to it:
// the shape of a server that was replaced while the process ran. Every tool that
// reaches tmux answers with the library's refusal as an error the caller can
// act on, never as an empty listing or a stopped server.
class McpToolsRejected : public libtmux::test::rejected::RejectedDaemonTest {
protected:
  [[nodiscard]] Server pinned() {
    auto server = Server::at_socket_path(daemon_->socket_path().string());
    EXPECT_TRUE(server.has_value());
    return server.value();
  }

  void expect_refused(const ToolResult& result, std::string_view tool) {
    ASSERT_FALSE(result.has_value()) << tool << " answered instead of refusing";
    EXPECT_FALSE(result.error().caller_error) << tool;
    libtmux::test::rejected::expect_floor_and_remedy(result.error().message);
  }
};

TEST_F(McpToolsRejected, EveryToolThatReachesTmuxRefusesWithTheRemedy) {
  auto registry = default_tools(ToolSelection::all());
  ASSERT_TRUE(registry.has_value()) << registry.error();
  const Server server = pinned();
  expect_refused(registry->call(server, "get_server_info", {}), "get_server_info");
  expect_refused(registry->call(server, "list_sessions", {}), "list_sessions");
  expect_refused(registry->call(server, "list_panes", {}), "list_panes");
  expect_refused(
      registry->call(server, "list_windows", Arguments{{"session", "sentinel"}}),
      "list_windows");
  expect_refused(
      registry->call(server, "create_session", Arguments{{"name", "intruder"}}),
      "create_session");
  expect_untouched();
}

TEST_F(McpToolsRejected, AHandleThatMayStartAServerRefusesToo) {
  // A handle that may start a server answers the same way once a daemon is
  // there, rather than reading it as a server that is not running.
  auto opened =
      Server::startable_at_socket_path(daemon_->socket_path().string(), std::nullopt);
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  auto registry = default_tools(ToolSelection::all());
  ASSERT_TRUE(registry.has_value()) << registry.error();
  expect_refused(registry->call(*opened, "get_server_info", {}), "get_server_info");
  expect_refused(registry->call(*opened, "list_sessions", {}), "list_sessions");
  expect_untouched();
}

} // namespace
