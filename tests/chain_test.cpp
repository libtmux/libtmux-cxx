#include "libtmux/chain.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "libtmux/cardinality.hpp"
#include "libtmux/keys.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::Chain;
using libtmux::first;
using libtmux::matching;
using libtmux::Server;
namespace window = libtmux::window;

TEST(Chain, StopsAtTheFirstBadStepAndNamesIt) {
  Chain chain;
  chain.new_session("work").new_window("a:b", "editor").new_window("work", "logs");
  EXPECT_FALSE(chain.valid());
  EXPECT_NE(chain.error().find("session name"), std::string::npos);
  // Accumulation stops, so a later good step cannot mask the bad one.
  EXPECT_EQ(chain.batch().size(), 1U);
}

TEST(Chain, RejectsAKeyTmuxWouldSwallow) {
  Chain chain;
  chain.send_key("%0", "NoSuchKey");
  EXPECT_FALSE(chain.valid());
  EXPECT_NE(chain.error().find("NoSuchKey"), std::string::npos);
}

TEST(Chain, SendsTextLiterallyRatherThanAsKeys) {
  Chain chain;
  chain.send_text("%0", "Enter C-a");
  ASSERT_TRUE(chain.valid());
  const auto argv = chain.batch().argv();
  EXPECT_NE(std::ranges::find(argv, "-l"), argv.end());
  EXPECT_NE(std::ranges::find(argv, "Enter C-a"), argv.end());
}

TEST(Chain, AnInvalidChainNeverReachesTmux) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  Chain chain;
  chain.new_window("a:b", "never");
  const auto outcome = server->run_chain(chain);
  ASSERT_FALSE(outcome.has_value());
  EXPECT_EQ(outcome.error().delivery, libtmux::DeliveryStatus::not_started);
}

// A chain step and the entity method it mirrors are the same tmux command.
//
// They were not: both asked `literal_arguments` for the fragment, and only
// `Pane::send_text` added the `--` that keeps a leading dash out of
// `send-keys`' own flags. Text starting with a dash therefore worked through a
// pane and was refused through a chain — the failure a second argv builder
// exists to produce. This asserts the argv, because the divergence was in the
// argv and a behavioural check on ordinary text never saw it.
TEST(Chain, SendsTheSameCommandAPaneWouldForTextStartingWithADash) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  const auto panes = server->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const auto& pane = panes->front();

  Chain chain;
  chain.send_text(std::string{pane.id().str()}, "-n not a flag");
  ASSERT_TRUE(chain.valid()) << chain.error();
  const auto argv = chain.batch().argv();
  EXPECT_EQ(argv,
            (std::vector<std::string>{"send-keys", "-t", std::string{pane.id().str()},
                                      "-l", "--", "-n not a flag"}));

  // And tmux takes it, over both spellings, rather than reading `-n` as an
  // option it does not have.
  EXPECT_TRUE(server->run_chain(chain).has_value());
  const auto sent = pane.send_text("-n not a flag");
  EXPECT_TRUE(sent.has_value()) << sent.error().diagnostic;
}

TEST(Chain, BuildsRealWindowsInOneGroup) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());
  const std::string session{fixture->session_name()};

  Chain chain;
  chain.new_window(session, "chained").split_window(session, "chained");
  const auto outcome = server->run_chain(chain);
  ASSERT_TRUE(outcome.has_value()) << outcome.error().diagnostic;

  const auto windows = server->windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  auto chained = *windows | matching(window::name == "chained");
  EXPECT_NE(first(chained), nullptr);
}

TEST(Chain, PreservesFormatMarkersInSessionAndWindowNames) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());
  const std::string literal{"dev-#{session_name}"};

  Chain chain;
  chain.new_session(literal).new_window(fixture->session_name(), literal);
  ASSERT_TRUE(chain.valid()) << chain.error();
  const auto outcome = server->run_chain(chain);
  ASSERT_TRUE(outcome.has_value()) << outcome.error().diagnostic;

  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  auto created_session = *sessions | matching(libtmux::session::name == literal);
  EXPECT_NE(first(created_session), nullptr);

  const auto windows = server->windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  auto created_window = *windows | matching(window::name == literal);
  EXPECT_NE(first(created_window), nullptr);
}

TEST(ServerDiagnostics, CarriesTheReasonTmuxRefused) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  // tmux writes why it refused to stderr, so a diagnostic built from stdout
  // alone is empty for every ordinary failure.
  const auto refused = server->run({"kill-session", "-t", "no-such-session"});
  ASSERT_FALSE(refused.has_value());
  EXPECT_NE(refused.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(refused.error().diagnostic.find("no-such-session"), std::string::npos)
      << "diagnostic was: " << refused.error().diagnostic;
}

TEST(KeyNames, RejectsAFunctionKeyTooLongToAccumulate) {
  EXPECT_FALSE(libtmux::is_key_name("F99999999999"));
  EXPECT_FALSE(libtmux::is_key_name("F013"));
  EXPECT_TRUE(libtmux::is_key_name("F12"));
}

TEST(Chain, RejectsInvalidTargetsAndTypedIds) {
  for (const std::string_view bad : {"", "   ", "a\nb", "a\x7f"}) {
    Chain text;
    text.send_text(bad, "hello");
    EXPECT_FALSE(text.valid());

    Chain key;
    key.send_key(bad, "Enter");
    EXPECT_FALSE(key.valid());

    Chain line;
    line.send_line(bad, "echo hi");
    EXPECT_FALSE(line.valid());

    Chain split;
    split.split_window(bad, {.horizontal = true});
    EXPECT_FALSE(split.valid());
  }

  Chain bad_session;
  bad_session.new_window(libtmux::SessionId{"work"}, "editor");
  EXPECT_FALSE(bad_session.valid());

  Chain bad_window;
  bad_window.split_window(libtmux::WindowId{"%1"});
  EXPECT_FALSE(bad_window.valid());

  Chain bad_pane;
  bad_pane.send_line(libtmux::PaneId{}, "echo hi");
  EXPECT_FALSE(bad_pane.valid());

  Chain bad_percent;
  bad_percent.split_window("%0", {.percentage = 0});
  EXPECT_FALSE(bad_percent.valid());

  Chain bad_env;
  bad_env.new_session({.name = "bad", .environment = {{"A=B", "1"}}});
  EXPECT_FALSE(bad_env.valid());
}

TEST(Chain, OptionStructsAndTypedIdsRunAndEscapeLiterals) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  const auto session = server->session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  const auto window = session->active_window();
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto pane = window->active_pane();
  ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;

  const std::string literal{"opt-#{session_name}"};
  Chain chain;
  chain
      .new_session({.name = literal,
                    .first_window_name = literal,
                    .environment = {{"CHAIN_SECRET", "s3cr3t"}}})
      .new_window(session->id(), {.name = literal})
      .split_window(window->id(), {.horizontal = true, .percentage = 40})
      .send_line(pane->id(), "printf 'chain-line-ok\\n'")
      .send_line(pane->id(), "");
  ASSERT_TRUE(chain.valid()) << chain.error();
  ASSERT_TRUE(server->run_chain(chain).has_value());

  const auto waited =
      pane->wait_for_text("chain-line-ok", {.timeout = std::chrono::seconds{5}});
  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
  EXPECT_TRUE(waited->matched());

  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  auto created = *sessions | matching(libtmux::session::name == literal);
  EXPECT_NE(first(created), nullptr);

  const auto windows = server->windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  auto created_win = *windows | matching(window::name == literal);
  EXPECT_NE(first(created_win), nullptr);

  const auto panes = server->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_GE(panes->size(), 3U);
}

TEST(Chain, NewWindowByNameCreatesDetachedWindowMatchingOptions) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  const auto session = server->session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  const auto initial_active = session->active_window();
  ASSERT_TRUE(initial_active.has_value()) << initial_active.error().diagnostic;

  Chain chain;
  chain.new_window(session->name(), "background");
  ASSERT_TRUE(chain.valid()) << chain.error();
  const auto argv = chain.batch().argv();
  EXPECT_NE(std::ranges::find(argv, "-d"), argv.end());

  const auto applied = server->run_chain(chain);
  ASSERT_TRUE(applied.has_value()) << applied.error().diagnostic;

  const auto after_active = session->active_window();
  ASSERT_TRUE(after_active.has_value()) << after_active.error().diagnostic;
  EXPECT_EQ(after_active->id(), initial_active->id());
}

TEST(Chain, SplitWindowByNameCreatesDetachedPaneMatchingOptions) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto server = Server::at_socket_path(fixture->socket_path().string());
  ASSERT_TRUE(server.has_value());

  const auto session = server->session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  const auto window = session->active_window();
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto initial_active = window->active_pane();
  ASSERT_TRUE(initial_active.has_value()) << initial_active.error().diagnostic;

  Chain chain;
  chain.split_window(session->name(), window->name());
  ASSERT_TRUE(chain.valid()) << chain.error();
  const auto argv = chain.batch().argv();
  EXPECT_NE(std::ranges::find(argv, "-d"), argv.end());

  const auto applied = server->run_chain(chain);
  ASSERT_TRUE(applied.has_value()) << applied.error().diagnostic;

  const auto after_active = window->active_pane();
  ASSERT_TRUE(after_active.has_value()) << after_active.error().diagnostic;
  EXPECT_EQ(after_active->id(), initial_active->id());
}

TEST(Chain, OptionCreationRejectsMissingOrEmptyNames) {
  Chain missing_session;
  missing_session.new_session(libtmux::NewSessionOptions{});
  EXPECT_FALSE(missing_session.valid());
  EXPECT_EQ(missing_session.error(), "session name is empty");

  Chain empty_session;
  empty_session.new_session(libtmux::NewSessionOptions{.name = ""});
  EXPECT_FALSE(empty_session.valid());
  EXPECT_EQ(empty_session.error(), "session name is empty");

  Chain missing_window;
  missing_window.new_window("work", libtmux::NewWindowOptions{});
  EXPECT_FALSE(missing_window.valid());
  EXPECT_EQ(missing_window.error(), "window name is empty");

  Chain empty_window;
  empty_window.new_window("work", libtmux::NewWindowOptions{.name = ""});
  EXPECT_FALSE(empty_window.valid());
  EXPECT_EQ(empty_window.error(), "window name is empty");
}

} // namespace
