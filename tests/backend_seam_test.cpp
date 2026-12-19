// The transport seam, exercised rather than asserted.
//
// The library talks to tmux through one private interface. This test supplies
// a different implementation of it — one that launches nothing and answers
// from a script — and drives the whole public surface over it. That proves two
// things at once: unsupported async backends fail before dispatch without
// changing an installed header, and the exact argv every operation sends,
// which a test against a live server can only observe indirectly.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "libtmux/entities.hpp"
#include "libtmux/format.hpp"
#include "libtmux/server.hpp"

#include "acquire.hpp"
#include "backend.hpp"
#include "deadline.hpp"
#include "notification_stream.hpp"

namespace {

using libtmux::CommandFailure;
using libtmux::CommandReport;
using libtmux::expected;
using libtmux::FailureKind;
using libtmux::Server;
using libtmux::Session;
using libtmux::unexpected;

// Answers from a script and records what it was asked, in order.
class ScriptedBackend final : public libtmux::detail::Backend {
public:
  explicit ScriptedBackend(std::vector<std::string> replies)
      : ScriptedBackend{std::move(replies),
                        libtmux::Version{.major = 3, .minor = 7, .revision = 2}} {}

  ScriptedBackend(std::vector<std::string> replies, libtmux::Version version,
                  libtmux::ExecutionPolicy policy = {})
      : Backend{{}, policy}, replies_{std::move(replies)}, version_{version} {}

  // Stands in for an implementation, so a refusal only Windows would meet is
  // reachable here. Unrecognised by default, which is what a custom executor
  // reports.
  libtmux::ServerCapabilities declared{};
  [[nodiscard]] libtmux::ServerCapabilities capabilities() const noexcept override {
    return declared;
  }

  expected<std::string, CommandFailure>
  run(const libtmux::CommandRequest& command,
      std::optional<std::chrono::milliseconds> timeout,
      std::optional<std::size_t> output_limit) const override {
    issued.push_back(command.argv());
    command_timeouts.push_back(timeout);
    command_output_limits.push_back(output_limit);
    std::this_thread::sleep_for(delay);
    if (refused_reply)
      return unexpected(*refused_reply);
    if (replies_.empty()) {
      return unexpected(CommandFailure{.kind = FailureKind::refused,
                                       .delivery = libtmux::DeliveryStatus::replied,
                                       .exit_code = 1,
                                       .diagnostic = "the script ran out"});
    }
    std::string reply = replies_.front();
    replies_.erase(replies_.begin());
    return reply;
  }

  CommandFailure report(CommandFailure failure,
                        const libtmux::CommandRequest& command) const {
    return report_failure(command, std::move(failure)).error();
  }

  expected<std::string, CommandFailure>
  run_batch(const libtmux::CommandBatch& batch,
            std::optional<std::chrono::milliseconds> timeout,
            std::optional<std::size_t> output_limit) const override {
    std::vector<std::vector<std::string>> commands;
    commands.reserve(batch.commands().size());
    for (const libtmux::CommandRequest& command : batch.commands()) {
      commands.push_back(command.argv());
    }
    batches.push_back(std::move(commands));
    return run(batch.request(), timeout, output_limit);
  }

  const std::vector<std::string>& connection() const noexcept override {
    return connection_;
  }

  expected<libtmux::Version, CommandFailure> version() const override {
    ++version_queries;
    version_timeouts.push_back(policy().timeout);
    version_output_limits.push_back(policy().output_limit);
    std::this_thread::sleep_for(delay);
    if (version_failure)
      return unexpected(*version_failure);
    return version_;
  }

  mutable std::vector<std::vector<std::string>> issued;
  mutable std::vector<std::vector<std::vector<std::string>>> batches;
  mutable std::vector<std::optional<std::chrono::milliseconds>> command_timeouts;
  mutable std::vector<std::optional<std::size_t>> command_output_limits;
  mutable std::vector<std::optional<std::chrono::milliseconds>> version_timeouts;
  mutable std::vector<std::optional<std::size_t>> version_output_limits;
  std::optional<CommandFailure> version_failure;
  mutable std::size_t version_queries{};
  std::chrono::milliseconds delay{};
  std::optional<CommandFailure> refused_reply;

private:
  mutable std::vector<std::string> replies_;
  libtmux::Version version_;
  std::vector<std::string> connection_{"-S", "/scripted"};
};

template <std::size_t Size>
std::string entity_row(const std::array<std::string_view, Size>& values) {
  std::string output;
  for (const std::string_view value : values) {
    output += value;
    output += libtmux::kFormatSeparator;
  }
  output += '\n';
  return output;
}

// One row of session fields, in the order the entity asks for them.
std::string session_row(std::string_view id, std::string_view name) {
  const std::string separator{libtmux::kFormatSeparator};
  return std::string{id} + separator + std::string{name} + separator + "1" + separator +
         "2" + separator + "/tmp" + separator + "1700000000" + separator + separator +
         "0" + separator + "\n";
}

std::string pane_row(std::string_view id, std::string_view window_id,
                     std::string_view session_id) {
  return entity_row(std::array<std::string_view, libtmux::Pane::kFields.size()>{
      id, "sh", "0", window_id, session_id, "1", "", "123", "/dev/pts/1", "/tmp", "80",
      "24", "0", "0", "1", "1", "1", "1", "0"});
}

std::string window_row(std::string_view id, std::string_view name,
                       std::string_view session_id) {
  return entity_row(std::array<std::string_view, libtmux::Window::kFields.size()>{
      id, name, "0", session_id, "2", "1", "80", "24", "", "0", "0", "0", "1"});
}

std::string named_window_row(std::string_view id, std::string_view name,
                             std::string_view session_id, std::string_view version,
                             std::string_view automatic_rename) {
  return entity_row(std::array<std::string_view, libtmux::Window::kFields.size() + 2U>{
      id, name, "0", session_id, "2", "1", "80", "24", "", "0", "0", "0", "1", version,
      automatic_rename});
}

std::string octal_word(std::string_view value) {
  std::string quoted{"\""};
  for (const char character : value) {
    const auto byte = static_cast<unsigned char>(character);
    quoted.push_back('\\');
    quoted.push_back(static_cast<char>('0' + ((byte >> 6U) & 7U)));
    quoted.push_back(static_cast<char>('0' + ((byte >> 3U) & 7U)));
    quoted.push_back(static_cast<char>('0' + (byte & 7U)));
  }
  quoted.push_back('"');
  return quoted;
}

std::vector<std::byte> bytes(std::string_view text) {
  std::vector<std::byte> result;
  result.reserve(text.size());
  for (const char byte : text) {
    result.push_back(static_cast<std::byte>(static_cast<unsigned char>(byte)));
  }
  return result;
}

TEST(BackendSeam, TheWholeSurfaceRunsOverASubstitutedExecutor) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{session_row("$3", "scripted")});
  const Server server = libtmux::detail::server_over(backend);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);

  // Parsed from the script, with no tmux anywhere.
  const Session& session = sessions->front();
  EXPECT_EQ(session.id().str(), "$3");
  EXPECT_EQ(session.name(), "scripted");
  EXPECT_EQ(session.window_count(), 2);
  EXPECT_EQ(session.path(), "/tmp");

  ASSERT_EQ(backend->issued.size(), 1U);
  EXPECT_EQ(backend->issued.front().at(0), "list-sessions");
  EXPECT_EQ(backend->issued.front().at(1), "-F");
}

TEST(BackendSeam, InvalidWindowLayoutsNeverReachTheExecutor) {
  for (const auto* layout :
       {"unknown-layout", "main-", "0000,80x24,0,0", "d404,80x24,0,0[]"}) {
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{window_row("@3", "work", "$2"), ""});
    const auto windows = libtmux::detail::server_over(backend).windows();
    ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
    ASSERT_EQ(windows->size(), 1U);
    backend->issued.clear();
    const auto selected = windows->front().select_layout(layout);
    ASSERT_FALSE(selected.has_value()) << layout;
    EXPECT_EQ(selected.error().kind, FailureKind::validation);
    EXPECT_EQ(selected.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_TRUE(backend->issued.empty()) << layout;
    EXPECT_EQ(backend->version_queries, 0U);
  }
}

libtmux::Version version_of(std::string_view text) {
  const auto parsed = libtmux::parse_version("tmux " + std::string{text});
  if (!parsed.has_value())
    ADD_FAILURE() << "not a tmux version: " << text;
  return parsed.value_or(libtmux::Version{});
}

TEST(BackendSeam, WindowLayoutNamesUseTheSelectedDaemonVersion) {
  for (const auto* version : {"3.3a", "3.7c"}) {
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{window_row("@3", "work", "$2"), ""},
        version_of(version));
    const auto windows = libtmux::detail::server_over(backend).windows();
    ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
    ASSERT_EQ(windows->size(), 1U);
    backend->issued.clear();
    const auto selected = windows->front().select_layout("main-h");
    EXPECT_EQ(selected.has_value(), std::string_view{version} == "3.3a");
    // Only a daemon that accepts the name is sent the command.
    EXPECT_EQ(backend->issued.size(), std::string_view{version} == "3.3a" ? 1U : 0U);
    EXPECT_EQ(backend->version_queries, 1U);
  }
}

TEST(BackendSeam, LayoutBatchChecksEveryInputBeforeQuerying) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const auto server = libtmux::detail::server_over(backend);
  const std::array requests{libtmux::LayoutRequest{"main-h"},
                            libtmux::LayoutRequest{"tiled"},
                            libtmux::LayoutRequest{"32d2,80x24,0,0{}"}};
  const auto checked = server.validate_layouts(requests);
  ASSERT_FALSE(checked.has_value());
  EXPECT_EQ(checked.error().index, 2U);
  EXPECT_EQ(checked.error().cause.kind, FailureKind::validation);
  EXPECT_TRUE(backend->issued.empty());
  EXPECT_EQ(backend->version_queries, 0U);
}

TEST(BackendSeam, LayoutBatchQueriesOnceAndKeepsTheInvalidIndex) {
  for (const auto* version : {"3.3a", "3.7c"}) {
    const libtmux::ExecutionPolicy policy{.timeout = std::chrono::milliseconds{73},
                                          .output_limit = 8096};
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{},
                                                     version_of(version), policy);
    const std::array requests{libtmux::LayoutRequest{"tiled"},
                              libtmux::LayoutRequest{"main-h"},
                              libtmux::LayoutRequest{"main-v"}};
    const auto checked =
        libtmux::detail::server_over(backend).validate_layouts(requests);
    EXPECT_EQ(checked.has_value(), std::string_view{version} == "3.3a");
    if (!checked) {
      EXPECT_EQ(checked.error().index, 1U);
      EXPECT_EQ(checked.error().cause.kind, FailureKind::validation);
    }
    // The daemon is asked for its version, and that is all it is asked.
    EXPECT_TRUE(backend->issued.empty());
    ASSERT_EQ(backend->version_queries, 1U);
    EXPECT_EQ(backend->version_timeouts.front(), policy.timeout);
    EXPECT_EQ(backend->version_output_limits.front(), policy.output_limit);
  }
}

TEST(BackendSeam, StableLayoutsNeedNoVersionQuery) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const std::array requests{
      libtmux::LayoutRequest{"tiled"}, libtmux::LayoutRequest{"even-h"},
      libtmux::LayoutRequest{"203f,80x24,0,0{39x24,0,0,40x24,40,0}", 2}};
  const auto checked = libtmux::detail::server_over(backend).validate_layouts(requests);
  ASSERT_TRUE(checked.has_value()) << checked.error().cause.diagnostic;
  EXPECT_TRUE(backend->issued.empty());
  EXPECT_EQ(backend->version_queries, 0U);
  EXPECT_FALSE(libtmux::validate_layout(requests.back().layout, 3));
  EXPECT_FALSE(libtmux::validate_layout(""));
}

constexpr std::string_view json_pane =
    R"({"V":2,"L":{"t":"p","w":80,"h":24,"x":0,"y":0,"i":0}})";

TEST(BackendSeam, JsonLayoutsKeepTheirPayloadAndUseTheSelectedDaemonVersion) {
  for (const auto* version : {"3.7c", "next-3.8", "3.8", "next-3.9", "3.9"}) {
    SCOPED_TRACE(version);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{window_row("@3", "work", "$2"), ""},
        version_of(version));
    const auto windows = libtmux::detail::server_over(backend).windows();
    ASSERT_TRUE(windows.has_value());
    backend->issued.clear();
    const auto selected = windows->front().select_layout(json_pane);
    // 3.8 is the first release that sends JSON layouts.
    const std::string_view named{version};
    const bool supported = named != "3.7c" && named != "next-3.8";
    ASSERT_EQ(selected.has_value(), supported);
    // The daemon is asked for its version, never with a command that fires a
    // user's hooks.
    EXPECT_EQ(backend->version_queries, 1U);
    ASSERT_EQ(backend->issued.size(), supported ? 1U : 0U);
    if (supported)
      EXPECT_EQ(backend->issued.back().back(), json_pane);
    else {
      EXPECT_EQ(selected.error().delivery, libtmux::DeliveryStatus::not_started);
      EXPECT_NE(selected.error().diagnostic.find("tmux 3.8 or newer"),
                std::string::npos)
          << selected.error().diagnostic;
    }
  }
}

TEST(BackendSeam, JsonLayoutsCheckEveryInputBeforeMetadata) {
  auto backend =
      std::make_shared<ScriptedBackend>(std::vector<std::string>{"next-3.9"});
  const std::array requests{libtmux::LayoutRequest{"main-h"},
                            libtmux::LayoutRequest{json_pane},
                            libtmux::LayoutRequest{R"({"V":2,"L":{}})"}};
  const auto checked = libtmux::detail::server_over(backend).validate_layouts(requests);
  ASSERT_FALSE(checked.has_value());
  EXPECT_EQ(checked.error().index, 2U);
  EXPECT_TRUE(backend->issued.empty());
  EXPECT_EQ(backend->version_queries, 0U);
}

TEST(BackendSeam, JsonLayoutBatchKeepsTheIndexAndTransportFailure) {
  const std::array requests{libtmux::LayoutRequest{"tiled"},
                            libtmux::LayoutRequest{json_pane},
                            libtmux::LayoutRequest{"even-h"}};
  for (const auto* version : {"3.7c", "next-3.8", "3.8", "next-3.9", "3.9"}) {
    SCOPED_TRACE(version);
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{},
                                                     version_of(version));
    const auto checked =
        libtmux::detail::server_over(backend).validate_layouts(requests);
    const std::string_view named{version};
    const bool supported = named == "3.8" || named == "next-3.9" || named == "3.9";
    EXPECT_EQ(checked.has_value(), supported);
    if (!checked) {
      EXPECT_EQ(checked.error().index, 1U);
      EXPECT_NE(checked.error().cause.diagnostic.find("tmux 3.8 or newer"),
                std::string::npos)
          << checked.error().cause.diagnostic;
    }
    EXPECT_TRUE(backend->issued.empty());
    EXPECT_EQ(backend->version_queries, 1U);
  }
  for (const auto kind : {FailureKind::missing, FailureKind::timeout, FailureKind::pipe,
                          FailureKind::refused, FailureKind::unsupported}) {
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
    backend->version_failure =
        CommandFailure{.kind = kind,
                       .delivery = libtmux::DeliveryStatus::not_started,
                       .exit_code = 19,
                       .diagnostic = "original failure"};
    const auto checked =
        libtmux::detail::server_over(backend).validate_layouts(requests);
    ASSERT_FALSE(checked.has_value());
    EXPECT_EQ(checked.error().index, 1U);
    EXPECT_EQ(checked.error().cause.kind, kind);
    EXPECT_EQ(checked.error().cause.exit_code, 19);
    EXPECT_EQ(checked.error().cause.diagnostic, "original failure");
    EXPECT_TRUE(backend->issued.empty());
    EXPECT_EQ(backend->version_queries, 1U);
  }
}

TEST(BackendSeam, JsonLayoutFieldsRespectNativeBoundsAndRawKeys) {
  const auto replaced = [](std::string_view old_value, std::string_view value) {
    auto layout = std::string{json_pane};
    layout.replace(layout.find(old_value), old_value.size(), value);
    return layout;
  };
  for (const auto* value : {R"("w":1)", R"("w":10000)"})
    EXPECT_TRUE(libtmux::validate_layout(replaced(R"("w":80)", value)));
  for (const auto* value : {R"("w":0)", R"("w":10001)", R"("w":true)"})
    EXPECT_FALSE(libtmux::validate_layout(replaced(R"("w":80)", value)));
  for (const auto* value : {R"("x":-10000)", R"("x":10000)"})
    EXPECT_TRUE(libtmux::validate_layout(replaced(R"("x":0)", value)));
  for (const auto* value : {R"("x":-10001)", R"("x":10001)"})
    EXPECT_FALSE(libtmux::validate_layout(replaced(R"("x":0)", value)));
  EXPECT_TRUE(libtmux::validate_layout(replaced(R"("i":0)", R"("i":2147483647)")));
  EXPECT_FALSE(libtmux::validate_layout(replaced(R"("i":0)", R"("i":2147483648)")));
  EXPECT_FALSE(libtmux::validate_layout(replaced(R"("V":2)", R"("V":3)")));
  EXPECT_FALSE(libtmux::validate_layout(replaced(R"("t":"p")", R"("t":"\u0070")")));
  EXPECT_TRUE(libtmux::validate_layout(
      replaced(R"("t":"p")", R"("t":"p","\u0074":"distinct key")")));
  EXPECT_TRUE(libtmux::validate_layout(
      R"({"V":2,"L":{"t":"h","w":80,"h":24,"x":0,"y":0,"a":[],"l":"ignored","i":false,"z":{},"c":[{"t":"p","w":39,"h":24,"x":0,"y":0,"i":0},{"t":"p","w":40,"h":24,"x":40,"y":0,"i":9}]}})"));
  for (const auto* children : {"[]", "[{}]"})
    EXPECT_FALSE(libtmux::validate_layout(
        std::string{R"({"V":2,"L":{"t":"h","w":80,"h":24,"x":0,"y":0,"c":)"} +
        children + "}}"));
}

TEST(BackendSeam, JsonLayoutSyntaxChecksMetadataWithoutArrangingGeometry) {
  ASSERT_TRUE(libtmux::validate_layout(json_pane));
  EXPECT_FALSE(libtmux::validate_layout(json_pane, 2));
  EXPECT_TRUE(libtmux::validate_layout("\f\v " + std::string{json_pane} + "\t\r\n"));
  for (const char whitespace : {'\f', '\v'}) {
    EXPECT_FALSE(libtmux::validate_layout(std::string{json_pane} + whitespace));
    auto internal = std::string{json_pane};
    internal.insert(5, 1, whitespace);
    EXPECT_FALSE(libtmux::validate_layout(internal));
  }
  for (const auto* suffix :
       {R"(,"a":false,"l":"ignored","I":{"future":true})",
        R"(,"z":2147483646,"l":2147483647)",
        R"(,"unknown":[{}, {"x":"\u0041"}],"low":-9223372036854775808)",
        R"(,"high":9223372036854775807,"negativeZero":-0)"}) {
    std::string layout{json_pane};
    layout.insert(layout.size() - 2, suffix);
    const auto checked = libtmux::validate_layout(layout);
    EXPECT_TRUE(checked.has_value()) << layout << ": " << checked.error().diagnostic;
  }
  for (const auto* suffix :
       {R"(,"a":1)", R"(,"z":2147483647)", R"(,"l":-1)", R"(,"c":[])", R"(,"i":1)",
        R"(,"unknown":null)", R"(,"unknown":"")", R"(,"unknown":[1])",
        R"(,"unknown":1.5)", R"(,"unknown":1e2)", R"(,"unknown":01)",
        R"(,"unknown":9223372036854775808)", R"(,"unknown":"\q")",
        R"(,"unknown":"\u12xz")"}) {
    std::string layout{json_pane};
    layout.insert(layout.size() - 2, suffix);
    EXPECT_FALSE(libtmux::validate_layout(layout).has_value()) << layout;
  }
  const std::string first = R"({"t":"p","w":39,"h":23,"x":0,"y":0,"i":0})";
  const std::string second = R"({"t":"p","w":40,"h":24,"x":40,"y":0,"i":1})";
  const auto tree = [&](std::string left, std::string right) {
    return R"({"V":2,"L":{"t":"h","w":1,"h":1,"x":0,"y":0,"c":[)" + left + "," + right +
           "]}}";
  };
  // tmux corrects root dimensions and may prune before checking inner geometry.
  EXPECT_TRUE(libtmux::validate_layout(tree(first, second), 2).has_value());
  EXPECT_FALSE(libtmux::validate_layout(tree(first, first)).has_value());
  for (const auto* field : {R"(,"z":0)", R"(,"l":0)", R"(,"a":true)"}) {
    auto left = first;
    auto right = second;
    left.insert(left.size() - 1, field);
    right.insert(right.size() - 1, field);
    EXPECT_FALSE(libtmux::validate_layout(tree(left, right)).has_value()) << field;
  }
  std::string nested = "{}";
  for (unsigned depth = 1; depth <= 200; ++depth) {
    std::string layout{json_pane};
    layout.insert(layout.size() - 1, ",\"unknown\":" + nested);
    EXPECT_EQ(libtmux::validate_layout(layout).has_value(), depth < 200) << depth;
    nested = "{\"next\":" + nested + "}";
  }
}

TEST(BackendSeam, LayoutBatchPreservesTransportFailuresWithoutAnotherQuery) {
  for (const auto kind : {FailureKind::missing, FailureKind::timeout, FailureKind::pipe,
                          FailureKind::refused}) {
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
    backend->version_failure =
        CommandFailure{.kind = kind,
                       .delivery = libtmux::DeliveryStatus::not_started,
                       .exit_code = 19,
                       .diagnostic = "original failure"};
    const std::array requests{libtmux::LayoutRequest{"tiled"},
                              libtmux::LayoutRequest{"main-h"}};
    const auto checked =
        libtmux::detail::server_over(backend).validate_layouts(requests);
    ASSERT_FALSE(checked.has_value());
    EXPECT_EQ(checked.error().index, 1U);
    const auto& cause = checked.error().cause;
    EXPECT_EQ(cause.kind, kind);
    EXPECT_EQ(cause.delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_EQ(cause.exit_code, 19);
    EXPECT_EQ(cause.diagnostic, "original failure");
    EXPECT_TRUE(backend->issued.empty());
    EXPECT_EQ(backend->version_queries, 1U);
  }
}

TEST(BackendSeam, RuntimeBackendMismatchesAreRejectedBeforeAdmission) {
  auto backend =
      std::make_shared<ScriptedBackend>(std::vector<std::string>{"must not run"});
  const Server server = libtmux::detail::server_over(backend);
  auto runtime = libtmux::CommandRuntime::start();
  ASSERT_TRUE(runtime.has_value()) << runtime.error().diagnostic;

  auto submitted =
      server.try_submit(*runtime, {"display-message", "-p", "must not run"});

  ASSERT_FALSE(submitted.has_value());
  EXPECT_EQ(submitted.error().kind, FailureKind::unsupported);
  EXPECT_EQ(submitted.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_TRUE(backend->issued.empty());
  const auto snapshot = runtime->snapshot();
  EXPECT_EQ(snapshot.accepted, 0U);
  EXPECT_EQ(snapshot.refused, 1U);
  EXPECT_EQ(snapshot.in_flight, 0U);
}

TEST(BackendSeam, CustomBackendsAreRejectedBeforeAdmission) {
  auto backend =
      std::make_shared<ScriptedBackend>(std::vector<std::string>{"must not run"});
  backend->declared = {.implementation = libtmux::ServerImplementation::tmux,
                       .backend = libtmux::BackendKind::subprocess};
  const Server server = libtmux::detail::server_over(backend);
  auto runtime = libtmux::CommandRuntime::start();
  ASSERT_TRUE(runtime.has_value()) << runtime.error().diagnostic;

  auto submitted =
      server.try_submit(*runtime, {"display-message", "-p", "must not run"});

  ASSERT_FALSE(submitted.has_value());
  EXPECT_EQ(submitted.error().kind, FailureKind::unsupported);
  EXPECT_EQ(submitted.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_TRUE(backend->issued.empty());
  EXPECT_EQ(runtime->snapshot().accepted, 0U);
  EXPECT_EQ(runtime->snapshot().refused, 1U);
}

TEST(BackendSeam, EveryOperationSendsTheArgvItClaimsTo) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{session_row("$0", "work"), "", "", ""});
  const Server server = libtmux::detail::server_over(backend);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const Session& session = sessions->front();

  ASSERT_TRUE(session.rename("renamed").has_value());
  ASSERT_TRUE(session.set_option("status-position", "top").has_value());
  ASSERT_TRUE(session.kill().has_value());

  ASSERT_EQ(backend->issued.size(), 4U);
  // `--` because a name is data: tmux reads a leading dash as a flag.
  EXPECT_EQ(backend->issued[1],
            (std::vector<std::string>{"rename-session", "-t", "$0", "--", "renamed"}));
  EXPECT_EQ(backend->issued[2],
            (std::vector<std::string>{"set-option", "-t", "$0", "--", "status-position",
                                      "top"}));
  EXPECT_EQ(backend->issued[3], (std::vector<std::string>{"kill-session", "-t", "$0"}));
}

// psmux refuses what it cannot target safely, and until now that answer only
// existed in a Windows build. Declaring the implementation reaches it here.
TEST(BackendSeam, APsmuxServerRefusesNavigationWithoutDispatching) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{session_row("$7", "work"), ""});
  backend->declared = {.implementation = libtmux::ServerImplementation::psmux,
                       .backend = libtmux::BackendKind::subprocess};
  const Server server = libtmux::detail::server_over(backend);
  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const auto listed = backend->issued.size();

  const auto moved = sessions->front().select_next_window();

  ASSERT_FALSE(moved.has_value());
  EXPECT_EQ(moved.error().kind, libtmux::FailureKind::unsupported);
  EXPECT_EQ(moved.error().delivery, libtmux::DeliveryStatus::not_started);
  // Nothing ran, so there is no status to report: the exit code every other
  // refusal in this library carries.
  EXPECT_EQ(moved.error().exit_code, 0);
  EXPECT_NE(moved.error().diagnostic.find("session navigation"), std::string::npos);
  EXPECT_EQ(backend->issued.size(), listed) << "refused after dispatching";
}

// The server-scoped surface refuses the same way, and says which state it
// cannot provide rather than failing at the wire.
TEST(BackendSeam, APsmuxServerRefusesServerScopedState) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  backend->declared = {.implementation = libtmux::ServerImplementation::psmux,
                       .backend = libtmux::BackendKind::subprocess};
  const Server server = libtmux::detail::server_over(backend);

  const auto clients = server.clients();

  ASSERT_FALSE(clients.has_value());
  EXPECT_EQ(clients.error().kind, libtmux::FailureKind::unsupported);
  EXPECT_EQ(clients.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(clients.error().exit_code, 0);
  EXPECT_NE(clients.error().diagnostic.find("clients"), std::string::npos);
  EXPECT_TRUE(backend->issued.empty()) << "refused after dispatching";
}

// The same call over a backend nobody recognises still runs: unfamiliar is not
// the same as known-broken.
TEST(BackendSeam, AnUnrecognisedBackendIsNotRefused) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{session_row("$7", "work"), "", ""});
  const Server server = libtmux::detail::server_over(backend);
  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const auto listed = backend->issued.size();

  static_cast<void>(sessions->front().select_next_window());

  EXPECT_GT(backend->issued.size(), listed);
}

TEST(BackendSeam, AnEntityTargetsItsIdRatherThanItsName) {
  // A name that would re-parse as a different target if it were ever used as
  // one. Nothing here may put it in a -t argument.
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{session_row("$7", "left:right.middle"), ""});
  const Server server = libtmux::detail::server_over(backend);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_TRUE(sessions->front().kill().has_value());

  const std::vector<std::string>& killed = backend->issued.back();
  ASSERT_EQ(killed.size(), 3U);
  EXPECT_EQ(killed[2], "$7");
}

// Two panes carry the same id in different sessions. Whether that is one pane
// or two is the server's answer, not the build's: tmux numbers panes uniquely
// across the whole server, so a pane that moves between sessions is still that
// pane; psmux numbers them within a session, so the same id twice is two
// objects. Deciding it with `#if defined(_WIN32)` made two builds of this
// source disagree, and made a psmux-like transport reached through
// `Server::over` read as tmux for running on POSIX.
// A transport answering a number field with something that is not a number is
// refused, naming the field, rather than read as a real-looking zero. An empty
// field still reads as zero: that is tmux having nothing to say.
TEST(BackendSeam, ANumberTmuxDidNotRenderIsRefusedRatherThanReadAsZero) {
  const auto pane_with_index = [](std::string_view index) {
    return entity_row(std::array<std::string_view, libtmux::Pane::kFields.size()>{
        "%1", "sh", "1", "@1", "$0", index, "", "123", "/dev/pts/1", "/tmp", "80", "24",
        "0", "0", "1", "1", "1", "1", "0"});
  };
  const auto listed =
      libtmux::detail::server_over(std::make_shared<ScriptedBackend>(
                                       std::vector<std::string>{pane_with_index("x")}))
          .panes();
  ASSERT_FALSE(listed.has_value()) << "a garbled index read as a pane";
  EXPECT_EQ(listed.error().kind, FailureKind::refused);
  EXPECT_NE(listed.error().diagnostic.find("pane_index"), std::string::npos)
      << listed.error().diagnostic;
  EXPECT_NE(listed.error().diagnostic.find("\"x\""), std::string::npos);

  const auto described =
      libtmux::detail::server_over(std::make_shared<ScriptedBackend>(
                                       std::vector<std::string>{pane_with_index("7x")}))
          .pane("%1");
  ASSERT_FALSE(described.has_value()) << "one object is read the same way as a listing";
  EXPECT_EQ(described.error().kind, FailureKind::refused);

  const auto empty =
      libtmux::detail::server_over(std::make_shared<ScriptedBackend>(
                                       std::vector<std::string>{pane_with_index("")}))
          .panes();
  ASSERT_TRUE(empty.has_value()) << empty.error().diagnostic;
  ASSERT_EQ(empty->size(), 1U);
  EXPECT_EQ(empty->front().index(), 0);
}

TEST(BackendSeam, EntityIdentityFollowsTheServerRatherThanTheBuildPlatform) {
  const auto same_pane_twice = [](libtmux::ServerImplementation implementation) {
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
        pane_row("%1", "@1", "$0") + pane_row("%1", "@2", "$1")});
    backend->declared = libtmux::ServerCapabilities{.implementation = implementation};
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    EXPECT_TRUE(snapshot.has_value());
    EXPECT_EQ((*snapshot)->rows().size(), 2U);
    const libtmux::Pane first{*snapshot, 0};
    const libtmux::Pane second{*snapshot, 1};
    EXPECT_EQ(first.id().str(), second.id().str());
    EXPECT_NE(first.session_id().str(), second.session_id().str());
    return first == second;
  };

  EXPECT_TRUE(same_pane_twice(libtmux::ServerImplementation::tmux))
      << "tmux pane ids are unique across the server, so the session cannot "
         "make one pane into two";
  EXPECT_FALSE(same_pane_twice(libtmux::ServerImplementation::psmux))
      << "psmux scopes pane ids to a session, so the same id in two sessions "
         "is two panes";
}

TEST(BackendSeam, RawTmux37RepairsABrokenOutWindowByStableId) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1"),
      named_window_row("@9", "roomy", "$2", "3.7", "0")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("roomy");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->id().str(), "@9");
  EXPECT_EQ(broken->name(), "roomy");
  EXPECT_EQ(backend->version_queries, 0U);
  ASSERT_EQ(backend->issued.size(), 3U);
  ASSERT_EQ(backend->issued[1].size(), 7U);
  EXPECT_EQ(std::vector(backend->issued[1].begin(), backend->issued[1].begin() + 5),
            (std::vector<std::string>{"if-shell", "-F", "-t", "%7",
                                      "#{==:#{window_panes},1}"}));
  EXPECT_TRUE(backend->issued[1][6].starts_with("break-pane -d -s %7 -t $2: -P -n " +
                                                octal_word("roomy")));
  EXPECT_EQ(backend->issued[1][6].find("roomy"), std::string::npos);
  ASSERT_EQ(backend->batches.size(), 1U);
  ASSERT_EQ(backend->batches.front().size(), 3U);
  const auto& guard = backend->batches.front()[0];
  EXPECT_EQ(guard.front(), "if-shell");
  EXPECT_EQ(guard.back(), "{");
  EXPECT_NE(guard[4].find("after-rename-window"), std::string::npos);
  EXPECT_NE(guard[4].find("window-renamed"), std::string::npos);
  EXPECT_NE(guard[4].find("after-display-message"), std::string::npos);
  EXPECT_EQ(backend->batches.front()[1],
            (std::vector<std::string>{"rename-window", "-t", "$2:@9", "--", "roomy"}));
  EXPECT_EQ(backend->batches.front()[2].front(), "display-message");
}

TEST(BackendSeam, RawTmux37NameRepairTreatsHashesLiterally) {
  constexpr std::string_view requested = "#{session_name}#,},comma";
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1"),
      named_window_row("@9", requested, "$2", "3.7", "0")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out(requested);

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), requested);
  ASSERT_EQ(backend->issued[1].size(), 7U);
  EXPECT_NE(backend->issued[1][5].find(octal_word(libtmux::escape_literal(requested))),
            std::string::npos);
  EXPECT_NE(backend->issued[1][6].find(octal_word(requested)), std::string::npos);
  EXPECT_EQ(backend->issued[1][5].find(requested), std::string::npos);
  EXPECT_EQ(backend->issued[1][6].find(requested), std::string::npos);
  ASSERT_EQ(backend->batches.size(), 1U);
  EXPECT_EQ(backend->batches.front()[1],
            (std::vector<std::string>{"rename-window", "-t", "$2:@9", "--",
                                      "##{session_name}##,},comma"}));
}

TEST(BackendSeam, RawTmux37RepairsACoincidentNaturalName) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1"),
      named_window_row("@9", "sh", "$2", "3.7", "0")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("sh");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), "sh");
  ASSERT_EQ(backend->batches.size(), 1U);
  EXPECT_EQ(backend->batches.front()[1].back(), "sh");
}

TEST(BackendSeam, RawTmux37OnePaneKeepsItsNativeCleanedName) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"),
      named_window_row("@3", R"(back\\slash\t雪)", "$2", "3.7", "0")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("back\\slash\t雪");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), R"(back\\slash\t雪)");
  EXPECT_TRUE(backend->batches.empty());
  EXPECT_EQ(backend->issued.size(), 2U);
}

TEST(BackendSeam, RawTmux37RepairReturnsTmuxsCleanedName) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1"),
      named_window_row("@9", R"(back\\slash\t雪)", "$2", "3.7", "0")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("back\\slash\t雪");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), R"(back\\slash\t雪)");
  EXPECT_EQ(backend->batches.size(), 1U);
}

TEST(BackendSeam, RawTmux37RepairSharesOneDeadline) {
  const libtmux::ExecutionPolicy policy{.timeout = std::chrono::milliseconds{100},
                                        .output_limit = 777U};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"),
                               named_window_row("@9", "sh", "$2", "3.7", "1"),
                               named_window_row("@9", "roomy", "$2", "3.7", "0")},
      libtmux::Version{.major = 3, .minor = 7}, policy);
  backend->delay = std::chrono::milliseconds{5};
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("roomy");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  ASSERT_EQ(backend->command_timeouts.size(), 3U);
  for (std::size_t index = 1U; index < backend->command_timeouts.size(); ++index) {
    ASSERT_TRUE(backend->command_timeouts[index].has_value());
    EXPECT_EQ(backend->command_output_limits[index], 777U);
  }
  EXPECT_GT(*backend->command_timeouts[1], *backend->command_timeouts[2]);
}

TEST(BackendSeam, RawTmux37NameRepairReportsTheMovedPane) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("roomy");

  ASSERT_FALSE(broken.has_value());
  EXPECT_EQ(broken.error().kind, FailureKind::refused);
  EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(broken.error().diagnostic.find("moved pane %7 into window @9"),
            std::string::npos)
      << broken.error().diagnostic;
  EXPECT_NE(broken.error().diagnostic.find(
                "raw tmux 3.7 name repair failed: the script ran out"),
            std::string::npos)
      << broken.error().diagnostic;
  ASSERT_EQ(backend->issued.size(), 3U);
  ASSERT_EQ(backend->batches.size(), 1U);
}

TEST(BackendSeam, NamedBreakMismatchOnAnotherVersionIsReturnedUnchanged) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"),
                               named_window_row("@9", "unexpected", "$2", "3.7a", "0")},
      libtmux::Version{.major = 3, .minor = 7, .revision = 1});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("roomy");

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->id().str(), "@9");
  EXPECT_EQ(broken->name(), "unexpected");
  EXPECT_EQ(backend->version_queries, 0U);
  EXPECT_EQ(backend->issued.size(), 2U);
  EXPECT_TRUE(backend->batches.empty());
}

TEST(BackendSeam, NamedBreakRejectsAReplyFromAnotherSession) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"),
                               named_window_row("@3", "hooked", "$4", "3.7", "0")},
      libtmux::Version{.major = 3, .minor = 7});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out("roomy");

  ASSERT_FALSE(broken.has_value());
  EXPECT_EQ(broken.error().kind, FailureKind::refused);
  EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(broken.error().diagnostic.find("exact connected window"), std::string::npos)
      << broken.error().diagnostic;
  EXPECT_EQ(backend->version_queries, 0U);
  EXPECT_EQ(backend->issued.size(), 2U);
  EXPECT_TRUE(backend->batches.empty());
}

TEST(BackendSeam, EveryOtherTmuxKeepsTheNativeNamedBreakPath) {
  constexpr std::array versions{
      std::string_view{"3.6"},
      std::string_view{"3.7a"},
      std::string_view{"3.7b"},
      std::string_view{"3.8"},
  };
  for (const std::string_view version : versions) {
    SCOPED_TRACE(version);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{pane_row("%7", "@3", "$2"),
                                 named_window_row("@9", "roomy", "$2", version, "0")});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out("roomy");

    ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
    EXPECT_EQ(broken->name(), "roomy");
    EXPECT_EQ(backend->version_queries, 0U);
    ASSERT_EQ(backend->issued.size(), 2U);
    ASSERT_EQ(backend->issued[1].size(), 7U);
    EXPECT_EQ(backend->issued[1][4], "#{==:#{window_panes},1}");
    EXPECT_TRUE(backend->issued[1][6].starts_with("break-pane -d -s %7 -t $2: -P -n " +
                                                  octal_word("roomy")));
    EXPECT_TRUE(backend->batches.empty());
  }
}

TEST(BackendSeam, NamedBreakRejectsMalformedPostMutationMetadata) {
  for (const auto& [version, automatic_rename] :
       {std::pair{std::string_view{"not-a-version"}, std::string_view{"0"}},
        std::pair{std::string_view{"3.7"}, std::string_view{"yes"}}}) {
    SCOPED_TRACE(::testing::Message() << version << '/' << automatic_rename);
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
        pane_row("%7", "@3", "$2"),
        named_window_row("@9", "roomy", "$2", version, automatic_rename)});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out("roomy");

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::refused);
    EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("version or automatic-rename"),
              std::string::npos)
        << broken.error().diagnostic;
  }
}

TEST(BackendSeam, RawTmux37RepairRequiresTheSameWindowAndDurableNamePolicy) {
  for (const std::string& final : {
           named_window_row("@10", "roomy", "$2", "3.7", "0"),
           named_window_row("@9", "roomy", "$3", "3.7", "0"),
           named_window_row("@9", "roomy", "$2", "3.7", "1"),
       }) {
    SCOPED_TRACE(final);
    auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
        pane_row("%7", "@3", "$2"), named_window_row("@9", "sh", "$2", "3.7", "1"),
        final});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out("roomy");

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::refused);
    EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  }
}

TEST(BackendSeam, UnnamedBreakAtomicallyGuardsOnlyRawTmux37) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"),
                               window_row("@9", "sh", "$2")},
      libtmux::Version{.major = 3, .minor = 7});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out();

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), "sh");
  EXPECT_EQ(backend->version_queries, 0U);
  ASSERT_EQ(backend->issued.size(), 2U);
  const std::string reported =
      "break-pane -d -s %7 -t $2: -P -F '" +
      libtmux::detail::format_request(libtmux::Window::kFields) + "'";
  const std::string current =
      "display-message -p -t $2:@3 '" +
      libtmux::detail::format_request(libtmux::Window::kFields) + "'";
  const std::string guarded = "if-shell -F -t %7 '#{==:#{version},3.7}' { " + reported +
                              " -n libtmux } { " + reported + " }";
  EXPECT_EQ(backend->issued[1],
            (std::vector<std::string>{"if-shell", "-F", "-t", "%7",
                                      "#{==:#{window_panes},1}", current, guarded}));
}

TEST(BackendSeam, AFailedInsertedBreakHasNoMaskingFollowup) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2")},
      libtmux::Version{.major = 3, .minor = 7});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out();

  ASSERT_FALSE(broken.has_value());
  EXPECT_EQ(broken.error().kind, FailureKind::refused);
  EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(broken.error().diagnostic, "the script ran out");
  EXPECT_EQ(backend->issued.size(), 2U);
}

TEST(BackendSeam, UnnamedBreakRejectsMalformedOrNoncanonicalWindowRows) {
  for (const std::string& reply :
       {std::string{"$2:@9\n"}, window_row("@09", "sh", "$2"),
        window_row("@9", "sh", "$02"), window_row("@4294967296", "sh", "$2"),
        window_row("@9", "sh", "$4294967296"), window_row("@9", "sh", "$3"),
        window_row("@9", "sh", "$2") + window_row("@10", "sh", "$2")}) {
    SCOPED_TRACE(reply);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{pane_row("%7", "@3", "$2"), reply},
        libtmux::Version{.major = 3, .minor = 7});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out();

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::refused);
    EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("break-pane completed for pane %7"),
              std::string::npos)
        << broken.error().diagnostic;
    EXPECT_EQ(backend->issued.size(), 2U);
  }
}

TEST(BackendSeam, UnnamedBreakPreservesMissingForAReportWithoutOneWindow) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"), ""});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out();

  ASSERT_FALSE(broken.has_value());
  EXPECT_EQ(broken.error().kind, FailureKind::missing);
  EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(broken.error().diagnostic, "tmux has no window %7");
  EXPECT_EQ(backend->issued.size(), 2U);
}

TEST(BackendSeam, UnnamedBreakDecodesItsConnectedWindowRow) {
  const std::string name = "left" + std::string{libtmux::kFormatSeparator} + "middle" +
                           std::string{libtmux::kFormatEscape} + "right";
  const std::string encoded = "left" + std::string{libtmux::kFormatEscape} + "Smiddle" +
                              std::string{libtmux::kFormatEscape} + "Eright";
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{
      pane_row("%7", "@3", "$2"), window_row("@9", encoded, "$2")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out();

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), name);
  EXPECT_TRUE(broken->server().has_value());
  EXPECT_EQ(backend->issued.size(), 2U);
}

TEST(BackendSeam, RawTmux37RejectsAnUnsafeIdBeforeBuildingACommandString) {
  for (const std::string_view id : {"%00", "%4294967296", "%7; kill-server"}) {
    SCOPED_TRACE(id);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{pane_row(id, "@3", "$2")},
        libtmux::Version{.major = 3, .minor = 7});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out();

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::validation);
    EXPECT_EQ(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("stable numeric pane id"),
              std::string::npos)
        << broken.error().diagnostic;
    EXPECT_EQ(backend->issued.size(), 1U);
  }
}

TEST(BackendSeam, BreakOutRejectsAnUnsafeSessionBeforeBuildingACommandString) {
  for (const std::string_view name : {std::string_view{}, std::string_view{"roomy"}}) {
    SCOPED_TRACE(name);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{pane_row("%7", "@3", "$2; kill-server")});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out(name);

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::validation);
    EXPECT_EQ(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("stable numeric session id"),
              std::string::npos)
        << broken.error().diagnostic;
    EXPECT_EQ(backend->issued.size(), 1U);
  }
}

TEST(BackendSeam, BreakOutRejectsAnUnsafeWindowBeforeBuildingACommandString) {
  for (const std::string_view name : {std::string_view{}, std::string_view{"roomy"}}) {
    SCOPED_TRACE(name);
    auto backend = std::make_shared<ScriptedBackend>(
        std::vector<std::string>{pane_row("%7", "@3; kill-server", "$2")});
    const auto snapshot = libtmux::detail::SnapshotFactory::take(
        backend, libtmux::Pane::kFields, {"list-panes"},
        libtmux::detail::FormatArgument::flag);
    ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
    const libtmux::Pane pane{*snapshot, 0};

    const auto broken = pane.break_out(name);

    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().kind, FailureKind::validation);
    EXPECT_EQ(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("stable numeric window id"),
              std::string::npos)
        << broken.error().diagnostic;
    EXPECT_EQ(backend->issued.size(), 1U);
  }
}

TEST(BackendSeam, NamedBreakRejectsNulBeforeBuildingACommandString) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2")});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};
  const std::string name{"room\0y", 6U};

  const auto broken = pane.break_out(name);

  ASSERT_FALSE(broken.has_value());
  EXPECT_EQ(broken.error().kind, FailureKind::validation);
  EXPECT_EQ(broken.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(broken.error().diagnostic.find("cannot contain NUL"), std::string::npos)
      << broken.error().diagnostic;
  EXPECT_EQ(backend->issued.size(), 1U);
}

TEST(BackendSeam, Tmux37aUnnamedBreakLeavesNamingToTmux) {
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{pane_row("%7", "@3", "$2"),
                               window_row("@9", "sh", "$2")},
      libtmux::Version{.major = 3, .minor = 7, .revision = 1});
  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, libtmux::Pane::kFields, {"list-panes"},
      libtmux::detail::FormatArgument::flag);
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const libtmux::Pane pane{*snapshot, 0};

  const auto broken = pane.break_out();

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), "sh");
  EXPECT_EQ(backend->version_queries, 0U);
  ASSERT_EQ(backend->issued.size(), 2U);
  EXPECT_EQ(backend->issued[1].front(), "if-shell");
  const std::string native = "break-pane -d -s %7 -t $2: -P -F '" +
                             libtmux::detail::format_request(libtmux::Window::kFields) +
                             "'";
  EXPECT_EQ(backend->issued[1].back(), "if-shell -F -t %7 '#{==:#{version},3.7}' { " +
                                           native + " -n libtmux } { " + native + " }");
}

TEST(BackendSeam, AFailingExecutorIsReportedNotSwallowed) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const Server server = libtmux::detail::server_over(backend);

  const auto sessions = server.sessions();
  ASSERT_FALSE(sessions.has_value());
  EXPECT_EQ(sessions.error().kind, FailureKind::refused);
  EXPECT_EQ(sessions.error().diagnostic, "the script ran out");
}

TEST(BackendSeam, AnEmptySuccessfulListingIsNotAlive) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{""});
  const Server server = libtmux::detail::server_over(backend);

  const auto alive = server.check_alive();
  ASSERT_FALSE(alive.has_value());
  EXPECT_EQ(alive.error().kind, FailureKind::refused);
  EXPECT_NE(alive.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_EQ(backend->issued.front(),
            (std::vector<std::string>{"list-sessions", "-F", "#{session_id}"}));
}

TEST(BackendSeam, AnUnknownCustomBackendFailsCapabilitiesClosed) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const Server server = libtmux::detail::server_over(std::move(backend));

  const auto capabilities = server.capabilities();
  EXPECT_EQ(capabilities.implementation, libtmux::ServerImplementation::unknown);
  EXPECT_EQ(capabilities.backend, libtmux::BackendKind::custom);
  for (const auto feature : {
           libtmux::ServerFeature::exact_inspection,
           libtmux::ServerFeature::server_cleanup,
           libtmux::ServerFeature::control_mode,
       }) {
    EXPECT_FALSE(capabilities.supports(feature));
  }
}

TEST(BackendSeam, SubprocessCapabilitiesAreLocal) {
  std::size_t observed_commands = 0U;
  const auto opened = Server::at_socket_name(
      "libtmux-capabilities-only",
      [&observed_commands](const CommandReport&) { ++observed_commands; });
  ASSERT_TRUE(opened.has_value());

  const auto capabilities = opened->capabilities();
  EXPECT_EQ(capabilities.implementation, libtmux::ServerImplementation::tmux);
  EXPECT_EQ(capabilities.backend, libtmux::BackendKind::subprocess);
  EXPECT_TRUE(capabilities.supports(libtmux::ServerFeature::exact_inspection));
  EXPECT_TRUE(capabilities.supports(libtmux::ServerFeature::control_mode));
  EXPECT_EQ(observed_commands, 0U);
}

TEST(BackendSeam, VersionDetectionInheritsTheBackendPolicy) {
  const libtmux::ExecutionPolicy policy{.timeout = std::chrono::milliseconds{123},
                                        .output_limit = 456U};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{}, libtmux::Version{.major = 3, .minor = 8}, policy);
  const Server server = libtmux::detail::server_over(backend);

  const auto version = server.tmux_version();

  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  EXPECT_EQ(*version, (libtmux::Version{.major = 3, .minor = 8}));
  ASSERT_EQ(backend->version_timeouts.size(), 1U);
  EXPECT_EQ(backend->version_timeouts.front(), std::chrono::milliseconds{123});
  ASSERT_EQ(backend->version_output_limits.size(), 1U);
  EXPECT_EQ(backend->version_output_limits.front(), 456U);
}

TEST(BackendSeam, ExpansionRejectsAReplyFromAnotherTarget) {
  const std::string separator{libtmux::kFormatSeparator};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{"%8" + separator + "wrong\n"});

  const auto expanded =
      libtmux::detail::expand_format(backend, "%7", "pane_id", "pane", "#{pane_title}");

  ASSERT_FALSE(expanded.has_value());
  EXPECT_EQ(expanded.error().kind, FailureKind::missing);
  EXPECT_NE(expanded.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST(BackendSeam, ExpansionRemovesOnlyTheNewlineTmuxAdds) {
  const std::string separator{libtmux::kFormatSeparator};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{"%7" + separator + "kept\n\n"});

  const auto expanded =
      libtmux::detail::expand_format(backend, "%7", "pane_id", "pane", "#{pane_title}");

  ASSERT_TRUE(expanded.has_value()) << expanded.error().diagnostic;
  EXPECT_EQ(*expanded, "kept\n");
}

TEST(BackendSeam, SnapshotFormattingPrecedesTheCommandTerminator) {
  constexpr std::array<std::string_view, 1> fields{"session_id"};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{"$0" + std::string{libtmux::kFormatSeparator} + "\n"});

  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, fields, {"new-session", "-d", "--", "command"},
      libtmux::detail::FormatArgument::flag);

  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const auto& command = backend->issued.front();
  const auto format = std::ranges::find(command, "-F");
  const auto terminator = std::ranges::find(command, "--");
  ASSERT_NE(format, command.end());
  ASSERT_NE(terminator, command.end());
  EXPECT_EQ(std::distance(command.begin(), format), 1);
  EXPECT_LT(format, terminator);
}

TEST(BackendSeam, SnapshotFormattingIgnoresFlagValueNamedDoubleDash) {
  constexpr std::array<std::string_view, 1> fields{"window_id"};
  auto backend = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{"@0" + std::string{libtmux::kFormatSeparator} + "\n"});

  const auto snapshot = libtmux::detail::SnapshotFactory::take(
      backend, fields, {"new-window", "-t", "$0", "-P", "-n", "--", "-d"},
      libtmux::detail::FormatArgument::flag);

  ASSERT_TRUE(snapshot.has_value()) << snapshot.error().diagnostic;
  const auto& command = backend->issued.front();
  ASSERT_EQ(command.size(), 9U);
  EXPECT_EQ(command[0], "new-window");
  EXPECT_EQ(command[1], "-F");
  EXPECT_EQ(command[6], "-n");
  EXPECT_EQ(command[7], "--");
  EXPECT_EQ(command[8], "-d");
}

TEST(BackendSeam, SelectionMutationPromotesNotStartedFollowUpFailure) {
  const auto run_case = [](const auto& call, std::string_view row,
                           std::string_view action, std::size_t fail_at_call,
                           libtmux::DeliveryStatus injected,
                           libtmux::DeliveryStatus expected_delivery,
                           bool expect_mutation_prefix) {
    class FailAtCallBackend final : public libtmux::detail::Backend {
    public:
      FailAtCallBackend(std::string first_row, std::size_t fail_at,
                        libtmux::DeliveryStatus delivery)
          : first_row_{std::move(first_row)}, fail_at_{fail_at}, delivery_{delivery} {}
      expected<std::string, CommandFailure>
      run(const libtmux::CommandRequest& command,
          std::optional<std::chrono::milliseconds>,
          std::optional<std::size_t>) const override {
        ++calls;
        if (calls == fail_at_) {
          return unexpected(CommandFailure{.kind = FailureKind::timeout,
                                           .delivery = delivery_,
                                           .exit_code = 7,
                                           .diagnostic = "injected failure for " +
                                                         command.argv().front()});
        }
        if (calls == 1U) {
          return first_row_;
        }
        return std::string{};
      }
      const std::vector<std::string>& connection() const noexcept override {
        return connection_;
      }
      expected<libtmux::Version, CommandFailure> version() const override {
        return libtmux::Version{.major = 3, .minor = 7, .revision = 2};
      }
      mutable std::size_t calls{};

    private:
      std::string first_row_;
      std::size_t fail_at_;
      libtmux::DeliveryStatus delivery_;
      std::vector<std::string> connection_{"-S", "/scripted"};
    };

    auto backend =
        std::make_shared<FailAtCallBackend>(std::string{row}, fail_at_call, injected);
    const Server server = libtmux::detail::server_over(backend);
    const auto result = call(server);
    ASSERT_FALSE(result.has_value()) << action;
    EXPECT_EQ(backend->calls, fail_at_call) << action;
    EXPECT_EQ(result.error().kind, FailureKind::timeout) << action;
    EXPECT_EQ(result.error().exit_code, 7) << action;
    EXPECT_EQ(result.error().delivery, expected_delivery) << action;
    EXPECT_NE(result.error().diagnostic.find("injected failure"), std::string::npos)
        << result.error().diagnostic;
    if (expect_mutation_prefix) {
      EXPECT_NE(result.error().diagnostic.find(action), std::string::npos)
          << result.error().diagnostic;
      EXPECT_NE(result.error().diagnostic.find("changed the selection"),
                std::string::npos)
          << result.error().diagnostic;
    } else {
      EXPECT_EQ(result.error().diagnostic.find("changed the selection"),
                std::string::npos)
          << result.error().diagnostic;
    }
  };

  for (const auto injected :
       {libtmux::DeliveryStatus::not_started, libtmux::DeliveryStatus::written,
        libtmux::DeliveryStatus::indeterminate, libtmux::DeliveryStatus::replied}) {
    const auto expected_delivery = injected == libtmux::DeliveryStatus::not_started
                                       ? libtmux::DeliveryStatus::replied
                                       : injected;
    run_case(
        [](const Server& server) {
          return server.sessions()->front().select_next_window();
        },
        session_row("$1", "work"), "next-window", 3U, injected, expected_delivery,
        true);
    run_case(
        [](const Server& server) {
          return server.sessions()->front().select_previous_window();
        },
        session_row("$1", "work"), "previous-window", 3U, injected, expected_delivery,
        true);
    run_case(
        [](const Server& server) {
          return server.sessions()->front().select_last_window();
        },
        session_row("$1", "work"), "last-window", 3U, injected, expected_delivery,
        true);
    run_case(
        [](const Server& server) {
          return server.windows()->front().select_last_pane();
        },
        window_row("@1", "work", "$1"), "select-pane", 3U, injected, expected_delivery,
        true);
  }

  // A step-1 failure before any mutation must stay not_started.
  run_case(
      [](const Server& server) {
        return server.sessions()->front().select_next_window();
      },
      session_row("$1", "work"), "next-window", 2U,
      libtmux::DeliveryStatus::not_started, libtmux::DeliveryStatus::not_started,
      false);
  run_case(
      [](const Server& server) {
        return server.sessions()->front().select_previous_window();
      },
      session_row("$1", "work"), "previous-window", 2U,
      libtmux::DeliveryStatus::not_started, libtmux::DeliveryStatus::not_started,
      false);
  run_case(
      [](const Server& server) {
        return server.sessions()->front().select_last_window();
      },
      session_row("$1", "work"), "last-window", 2U,
      libtmux::DeliveryStatus::not_started, libtmux::DeliveryStatus::not_started,
      false);
  run_case(
      [](const Server& server) { return server.windows()->front().select_last_pane(); },
      window_row("@1", "work", "$1"), "select-pane", 2U,
      libtmux::DeliveryStatus::not_started, libtmux::DeliveryStatus::not_started,
      false);
}

#if defined(LIBTMUX_FAULT_INJECTION)
TEST(BackendSeam, ControlExecutorPreservesAbsentTimeoutOnFallback) {
  auto scripted = std::make_shared<ScriptedBackend>(
      std::vector<std::string>{std::string{}, std::string{}},
      libtmux::Version{.major = 3, .minor = 7, .revision = 2},
      libtmux::ExecutionPolicy{.timeout = std::chrono::milliseconds{150}});
  const auto executor = libtmux::detail::make_control_executor_for_test({}, scripted);

  const auto unbounded =
      executor->run({"wait-for", "--", "channel"}, std::nullopt, std::nullopt);
  ASSERT_TRUE(unbounded.has_value()) << unbounded.error().diagnostic;
  ASSERT_EQ(scripted->command_timeouts.size(), 1U);
  EXPECT_FALSE(scripted->command_timeouts.back().has_value());

  const auto bounded = executor->run({"wait-for", "--", "channel"},
                                     std::chrono::milliseconds{250}, std::nullopt);
  ASSERT_TRUE(bounded.has_value()) << bounded.error().diagnostic;
  ASSERT_EQ(scripted->command_timeouts.size(), 2U);
  ASSERT_TRUE(scripted->command_timeouts.back().has_value());
  EXPECT_GT(*scripted->command_timeouts.back(), std::chrono::milliseconds{0});
  EXPECT_LE(*scripted->command_timeouts.back(), std::chrono::milliseconds{250});
}
#endif

TEST(BackendSeam, InvalidEnvironmentNamesFailBeforeDispatch) {
  for (const std::string& name : {std::string{}, std::string{"BAD=NAME"}}) {
    libtmux::CommandRequest command{"new-session"};
    const auto appended =
        libtmux::detail::append_environment(command, {{name, "value"}});
    ASSERT_FALSE(appended.has_value());
    EXPECT_EQ(appended.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_EQ(command.argv(), (std::vector<std::string>{"new-session"}));
  }
}

TEST(BackendSeam, ACompositeArgumentRedactsItsSensitivePart) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const std::string secret{"sensitive-part-only"};
  libtmux::CommandRequest command{"new-session", "-e"};
  constexpr std::string_view prefix{"PUBLIC_NAME="};
  command.push_back(libtmux::CommandArgument::sensitive_range(
      std::string{prefix} + secret, prefix.size(), secret.size()));
  libtmux::CommandRequest copied = command;
  libtmux::CommandRequest moved = std::move(copied);

  const auto scrubbed = backend->report(
      CommandFailure{.diagnostic = "tmux rejected value " + secret}, moved);

  EXPECT_EQ(scrubbed.diagnostic.find(secret), std::string::npos) << scrubbed.diagnostic;
  EXPECT_NE(scrubbed.diagnostic.find("[REDACTED]"), std::string::npos)
      << scrubbed.diagnostic;
  const std::string rendered = libtmux::detail::rendered_command(moved);
  EXPECT_EQ(rendered.find(secret), std::string::npos) << rendered;
  EXPECT_NE(rendered.find("PUBLIC_NAME="), std::string::npos) << rendered;
}

TEST(BackendSeam, ASecretCannotReappearThroughTheRedactionMarker) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const std::string secret{"[REDACTED]"};
  libtmux::CommandRequest command{"display-message"};
  command.push_back(libtmux::CommandArgument::sensitive(secret));

  const auto failure =
      backend->report(CommandFailure{.diagnostic = "tmux repeated " + secret}, command);
  const std::string rendered = libtmux::detail::rendered_command(command);

  EXPECT_EQ(failure.diagnostic.find(secret), std::string::npos) << failure.diagnostic;
  EXPECT_EQ(rendered.find(secret), std::string::npos) << rendered;
}

TEST(BackendSeam, AnInvalidEmptySensitiveRangeFailsClosed) {
  libtmux::CommandRequest command{"display-message"};
  command.push_back(
      libtmux::CommandArgument::sensitive_range("must-stay-private", 99U, 0U));

  const std::string rendered = libtmux::detail::rendered_command(command);

  EXPECT_EQ(rendered.find("must-stay-private"), std::string::npos) << rendered;
}

// U+241E is 3 bytes (`\xE2\x90\x9E`); placed at 298 ASCII bytes in, its
// middle byte sits exactly on the 300-byte truncation cutoff.
TEST(BackendSeam, TruncationStaysOnAUtf8Boundary) {
  const std::string marker{"\xE2\x90\x9E"};
  libtmux::CommandRequest command{std::string(298U, 'a') + marker +
                                  std::string(20U, 'b')};

  const std::string rendered = libtmux::detail::rendered_command(command);

  EXPECT_EQ(rendered, std::string(298U, 'a') + "...") << rendered;
}

TEST(BackendSeam, UnreadableKeyTablesFailBeforeDispatch) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{});
  const Server server = libtmux::detail::server_over(backend);

  const auto bound = server.keys().bind("bad table", "x", {"display-message"});

  ASSERT_FALSE(bound.has_value());
  EXPECT_EQ(bound.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_TRUE(backend->issued.empty());
}

TEST(BackendSeam, BufferLoadingNamesTheDestination) {
  auto backend = std::make_shared<ScriptedBackend>(std::vector<std::string>{""});
  const Server server = libtmux::detail::server_over(backend);

  const auto loaded = server.buffers().load("named", "/tmp/libtmux-buffer");

  ASSERT_TRUE(loaded.has_value()) << loaded.error().diagnostic;
  ASSERT_EQ(backend->issued.size(), 1U);
  EXPECT_EQ(backend->issued.front(),
            (std::vector<std::string>{"load-buffer", "-b", "named", "--",
                                      "/tmp/libtmux-buffer"}));
}

TEST(BackendSeam, NotificationRetentionDropsTheOldestAtItsBound) {
  constexpr std::size_t expected_bound = 4096U;
  libtmux::detail::NotificationStream notifications;
  const auto cursor = notifications.subscribe(true);
  for (std::size_t index = 0U; index <= expected_bound; ++index) {
    libtmux::Notification notification;
    notification.body.push_back(static_cast<std::byte>(index & 0xffU));
    notifications.push(std::move(notification));
  }

  EXPECT_EQ(notifications.dropped(cursor), 1U);
  auto held = notifications.take(cursor);
  ASSERT_EQ(held.size(), expected_bound);
  ASSERT_FALSE(held.front().body.empty());
  EXPECT_EQ(held.front().body.front(), std::byte{1});
  EXPECT_TRUE(notifications.take(cursor).empty());
}

TEST(BackendSeam, NotificationRetentionAlsoBoundsBytes) {
  libtmux::detail::NotificationStream notifications{8U, 5U};
  const auto cursor = notifications.subscribe(true);
  notifications.push(libtmux::Notification{.body = bytes("old")});
  notifications.push(libtmux::Notification{.body = bytes("new")});

  auto held = notifications.take(cursor);

  ASSERT_EQ(held.size(), 1U);
  EXPECT_EQ(held.front().body, bytes("new"));
  EXPECT_EQ(notifications.dropped(cursor), 1U);

  notifications.push(libtmux::Notification{.body = bytes("oversized")});
  EXPECT_TRUE(notifications.take(cursor).empty());
  EXPECT_EQ(notifications.dropped(cursor), 2U);
}

TEST(BackendSeam, NotificationDropsBelongToTheCursorThatFellBehind) {
  libtmux::detail::NotificationStream notifications{2U, 1024U};
  const auto fast = notifications.subscribe(true);
  const auto slow = notifications.subscribe(true);

  notifications.push(libtmux::Notification{.body = bytes("one")});
  notifications.push(libtmux::Notification{.body = bytes("two")});
  ASSERT_EQ(notifications.take(fast).size(), 2U);

  notifications.push(libtmux::Notification{.body = bytes("three")});
  const auto fast_tail = notifications.take(fast);
  const auto slow_tail = notifications.take(slow);

  ASSERT_EQ(fast_tail.size(), 1U);
  EXPECT_EQ(fast_tail.front().body, bytes("three"));
  EXPECT_EQ(notifications.dropped(fast), 0U);
  ASSERT_EQ(slow_tail.size(), 2U);
  EXPECT_EQ(slow_tail.front().body, bytes("two"));
  EXPECT_EQ(notifications.dropped(slow), 1U);
}

TEST(BackendSeam, ADeadlineClampsBothEndsOfItsBudget) {
  using libtmux::detail::Deadline;
  // A budget past the clock's range is a call that waits as long as it takes,
  // not a signed overflow.
  const Deadline huge = Deadline::within(std::chrono::milliseconds::max());
  EXPECT_FALSE(huge.bounded());
  EXPECT_FALSE(huge.expired());
  EXPECT_FALSE(huge.remaining().has_value());
  // A negative budget is already over, and reads as zero left.
  const Deadline negative = Deadline::within(std::chrono::milliseconds::min());
  EXPECT_TRUE(negative.bounded());
  EXPECT_TRUE(negative.expired());
  EXPECT_EQ(negative.remaining(), std::chrono::milliseconds{0});
  const Deadline ordinary = Deadline::within(std::chrono::seconds{60});
  EXPECT_TRUE(ordinary.bounded());
  EXPECT_FALSE(ordinary.expired());
}

} // namespace
