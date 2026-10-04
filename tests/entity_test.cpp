// What an entity can do besides be read.
//
// These are the contracts that separate a tmux command runner from a tmux
// library: an entity knows the server it came from, so it can reach its
// children, its parents, and the commands that change it.

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ranges>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "libtmux/cardinality.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::CommandFailure;
using libtmux::FailureKind;
using libtmux::first;
using libtmux::matching;
using libtmux::Pane;
using libtmux::Server;
using libtmux::Session;
using libtmux::Window;
namespace pane = libtmux::pane;
namespace window = libtmux::window;

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

// The directory a pane reports is its process's, and tmux answers before that
// process exists: immediately after a split the field is empty, and fills in.
std::string settled_path(const Pane& pane) {
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    const auto current = pane.refresh();
    if (current.has_value() && !current->path().empty()) {
      return std::string{current->path()};
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  return {};
}

Session only_session(const Server& server) {
  auto sessions = server.sessions();
  EXPECT_TRUE(sessions.has_value());
  EXPECT_EQ(sessions->size(), 1U);
  return sessions.value().at(0);
}

TEST(Entity, ASessionReachesItsWindowsAndTheirPanes) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto created = session.new_window("editor");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  EXPECT_EQ(created->name(), "editor");
  EXPECT_EQ(created->session_id().value(), session.id().value());

  const auto windows = session.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  EXPECT_EQ(windows->size(), 2U);

  const auto panes = created->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 1U);
  EXPECT_EQ(panes->front().window_id().value(), created->id().value());
}

TEST(Entity, APaneReachesItsWindowAndSession) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const Pane& pane = panes->front();

  const auto window = pane.window();
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  EXPECT_EQ(window->id().value(), pane.window_id().value());

  const auto owner = pane.session();
  ASSERT_TRUE(owner.has_value()) << owner.error().diagnostic;
  EXPECT_EQ(owner->id().value(), session.id().value());
}

TEST(Entity, EntitiesOutliveTheCallThatListedThem) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();

  // Both the server value and the listing call are gone by the time the
  // entity is read: an entity keeps alive everything it needs.
  const std::vector<Window> windows = [&fixture] {
    const Server server = connect(*fixture);
    auto listed = server.windows();
    EXPECT_TRUE(listed.has_value());
    return std::move(listed).value();
  }();

  ASSERT_FALSE(windows.empty());
  EXPECT_FALSE(windows.front().id().value().empty());

  const auto panes = windows.front().panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_FALSE(panes->empty());
}

TEST(Entity, ASnapshotIsAMomentAndRefreshTakesANewOne) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto created = session.new_window("before");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;

  const auto renamed = created->rename("after");
  ASSERT_TRUE(renamed.has_value()) << renamed.error().diagnostic;

  // The entity still reads what tmux said when it was listed.
  EXPECT_EQ(created->name(), "before");

  const auto current = created->refresh();
  ASSERT_TRUE(current.has_value()) << current.error().diagnostic;
  EXPECT_EQ(current->name(), "after");
  EXPECT_EQ(current->id().value(), created->id().value());
}

TEST(Entity, RefreshingSomethingTmuxNoLongerHasIsMissingNotEmpty) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto created = session.new_window("doomed");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  const auto killed = created->kill();
  ASSERT_TRUE(killed.has_value()) << killed.error().diagnostic;

  // tmux answers a format query about a dead window with empty fields and a
  // zero exit status, so the library has to notice rather than hand back an
  // entity whose id is the empty string.
  const auto current = created->refresh();
  ASSERT_FALSE(current.has_value());
  EXPECT_EQ(current.error().kind, FailureKind::missing);
  EXPECT_NE(current.error().diagnostic.find(created->id().value()), std::string::npos);
}

TEST(Entity, RefreshingADeadWindowDoesNotAnswerAboutAnotherOne) {
  // A window target is qualified by its session, because a window linked into
  // several sessions has several homes. That makes the missing case harder,
  // not easier: asked about `$0:@dead`, tmux resolves the session, fails to
  // find the window, and answers with whatever that session is showing —
  // fields for a real, different window, with a zero exit status.
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto doomed = session.new_window("doomed");
  ASSERT_TRUE(doomed.has_value()) << doomed.error().diagnostic;
  const std::string dead_id{doomed->id().value()};
  ASSERT_TRUE(doomed->kill().has_value());

  const auto current = doomed->refresh();
  ASSERT_FALSE(current.has_value())
      << "refresh answered about " << current->id().value() << " when asked about "
      << dead_id;
  EXPECT_EQ(current.error().kind, FailureKind::missing);
}

TEST(Entity, APaneRunsWhatItIsSentAndCapturesTheResult) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("shell");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const Pane& pane = panes->front();

  // The quotes make the produced text differ from the typed text, so the
  // shell's echo of the command cannot satisfy the assertion: only running it
  // can. Without them this passes with no Enter sent at all.
  ASSERT_TRUE(pane.send_text("echo libtmux''-marker").has_value());

  const auto captured_now = [&pane] {
    const auto text = pane.capture();
    return text.has_value() ? *text : std::string{};
  };
  EXPECT_EQ(captured_now().find("libtmux-marker"), std::string::npos)
      << "the echo of the command already satisfied the assertion";

  ASSERT_TRUE(pane.send_key("Enter").has_value());

  std::string captured;
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    captured = captured_now();
    if (captured.find("libtmux-marker") != std::string::npos) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  EXPECT_NE(captured.find("libtmux-marker"), std::string::npos);

  // The same two acts as one invocation. The quotes do the same work here:
  // only a line that was submitted can produce the text.
  ASSERT_TRUE(pane.send_line("echo libtmux''-line").has_value());
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    captured = captured_now();
    if (captured.find("libtmux-line") != std::string::npos) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  EXPECT_NE(captured.find("libtmux-line"), std::string::npos);

  // Empty text is Enter alone rather than a refusal, which is what submitting
  // a blank line means.
  EXPECT_TRUE(pane.send_line("").has_value());
}

TEST(Entity, AnAnswerThatDoesNotFitIsReportedNotCut) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  // Before the pane exists, not after. A pane takes its scrollback bound when
  // it is created and older tmux never revisits it, so raising the limit
  // afterwards left this pane at the default two thousand — and the wait below
  // then sat watching a counter that had already stopped at 1978, which reads
  // exactly like a slow machine.
  ASSERT_TRUE(server.run({"set-option", "-g", "history-limit", "5000"}).has_value());

  const auto window = session.new_window("noisy");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  const std::string pane_id{panes->at(0).id().value()};

  ASSERT_TRUE(
      panes->at(0)
          .send_text("for i in $(seq 1 3000); do echo \"padding padding $i\"; done")
          .has_value());
  ASSERT_TRUE(panes->at(0).send_key("Enter").has_value());

  // Wait for the shell to actually produce the scrollback. How long three
  // thousand lines take to render is a property of the machine, not of the
  // library: a fixed budget generous on a workstation expires on a loaded
  // continuous integration runner, and reports a slow render as a library bug.
  //
  // So this waits for progress to stop rather than for a clock to run out —
  // slow is tolerated, stalled is not, and the two are told apart.
  int history_size = 0;
  int reads_without_progress = 0;
  const auto give_up_at = std::chrono::steady_clock::now() + std::chrono::seconds{120};
  while (history_size <= 2500 && std::chrono::steady_clock::now() < give_up_at) {
    const auto history =
        server.run({"display-message", "-p", "-t", pane_id, "#{history_size}"});
    ASSERT_TRUE(history.has_value()) << history.error().diagnostic;
    const int seen = std::stoi(*history);
    reads_without_progress = seen == history_size ? reads_without_progress + 1 : 0;
    history_size = seen;
    // Five seconds without a new line means the shell has finished and simply
    // did not get there. That is a real failure, and worth reaching quickly.
    if (reads_without_progress >= 200) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  ASSERT_GT(history_size, 2500) << "the shell never produced the scrollback";

  // The scrollback, which is the answer that outgrows a bound in practice.
  const std::vector<std::string> whole_history{"capture-pane", "-p",   "-S", "-",
                                               "-t",           pane_id};

  // Too small: reported, rather than returned as a prefix whose last line is
  // cut mid-word and reads like data.
  const auto cut = server.run(whole_history, {}, 1024U);
  ASSERT_FALSE(cut.has_value())
      << "a capture of " << cut->size() << " bytes fitted 1024";
  EXPECT_EQ(cut.error().kind, FailureKind::truncated);
  EXPECT_NE(cut.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(cut.error().diagnostic.find("1024"), std::string::npos);

  // Room enough, and the whole thing arrives.
  const auto whole = server.run(whole_history, {}, 8U * 1024U * 1024U);
  ASSERT_TRUE(whole.has_value()) << whole.error().diagnostic;
  EXPECT_GT(whole->size(), 1024U);
}

TEST(Entity, SplittingAWindowReturnsTheNewPane) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("split");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;

  const auto added = window->split();
  ASSERT_TRUE(added.has_value()) << added.error().diagnostic;
  EXPECT_EQ(added->window_id().value(), window->id().value());

  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_EQ(panes->size(), 2U);
}

TEST(Entity, ListedEntitiesFilterWithoutReachingTmuxAgain) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  ASSERT_TRUE(session.new_window("editor").has_value());
  ASSERT_TRUE(session.new_window("logs").has_value());

  const auto windows = session.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;

  auto editors = *windows | matching(window::name == "editor");
  const auto found = first(editors);
  ASSERT_TRUE(found.has_value());
  EXPECT_EQ(found->get().name(), "editor");

  std::string excluded = "editor";
  const auto others = window::name != excluded;
  const auto copied = others;
  excluded[0] = 'x';
  EXPECT_FALSE(others(found->get()));
  EXPECT_FALSE(copied(found->get()));
  EXPECT_EQ(std::ranges::count_if(*windows, others), windows->size() - 1);
  EXPECT_EQ(std::ranges::count_if(*windows, copied), windows->size() - 1);
  EXPECT_EQ(std::ranges::count_if(*windows, window::active && window::zoomed), 0);
  EXPECT_EQ(std::ranges::count_if(*windows, window::active || window::zoomed), 1);
  EXPECT_EQ(std::ranges::count_if(*windows, window::active != false), 1);
}

TEST(Entity, PanesAreArrangedByLayoutAndSize) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("arranged");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());

  // Side by side, so a width is a thing a pane can be given.
  ASSERT_TRUE(window->select_layout("even-horizontal").has_value());
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 2U);

  ASSERT_TRUE(panes->front().set_width(20).has_value());
  const auto narrowed = panes->front().refresh();
  ASSERT_TRUE(narrowed.has_value()) << narrowed.error().diagnostic;
  EXPECT_EQ(narrowed->width(), 20);

  // A layout description round-trips: the one tmux reports is one it accepts.
  const auto described = window->refresh();
  ASSERT_TRUE(described.has_value()) << described.error().diagnostic;
  EXPECT_TRUE(window->select_layout(described->layout()).has_value());

  EXPECT_FALSE(window->select_layout("").has_value());
  EXPECT_FALSE(panes->front().set_width(0).has_value());
}

TEST(Entity, SelectLayoutRefusesALeadingDashInsteadOfRunningItAsAFlag) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("layout-guard");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());
  ASSERT_TRUE(window->split().has_value());

  ASSERT_TRUE(window->select_layout("tiled").has_value());
  const auto tiled = window->refresh();
  ASSERT_TRUE(tiled.has_value()) << tiled.error().diagnostic;
  const std::string tiled_layout{tiled->layout()};

  ASSERT_TRUE(window->select_layout("main-vertical").has_value());
  const auto arranged = window->refresh();
  ASSERT_TRUE(arranged.has_value()) << arranged.error().diagnostic;
  const std::string main_vertical_layout{arranged->layout()};
  ASSERT_NE(main_vertical_layout, tiled_layout);

  // Unguarded, tmux reads a leading "-o" as its own undo flag rather than a
  // layout value, and quietly reverts to the layout applied before this one.
  const auto undone = window->select_layout("-o");
  ASSERT_FALSE(undone.has_value());
  EXPECT_EQ(undone.error().kind, FailureKind::validation);

  const auto after = window->refresh();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_EQ(std::string{after->layout()}, main_vertical_layout)
      << "\"-o\" ran as tmux's undo flag instead of being refused as an "
         "invalid layout";
}

TEST(Entity, SelectLayoutRefusesAnUnrecognisedValueWithoutCrashingTheServer) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("layout-crash-guard");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());

  // Not shaped like a preset, a saved layout, or JSON. Raw tmux 3.3 and
  // 3.3a crash their server outright for exactly this input instead of
  // refusing it; every other supported version refuses it cleanly. Either
  // way, this is refused before dispatch, so the server survives here
  // regardless of which version this runs against.
  const auto refused = window->select_layout("garbage");
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, FailureKind::validation);
  EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started);

  EXPECT_TRUE(server.is_alive());
  const auto still_there = window->refresh();
  ASSERT_TRUE(still_there.has_value()) << still_there.error().diagnostic;
}

TEST(Entity, SelectLayoutGatesMirroredPresetsAndJsonByVersion) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto version = server.tmux_version();
  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  const Session session = only_session(server);

  const auto window = session.new_window("layout-version-gate");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());

  const auto mirrored = window->select_layout("main-vertical-mirrored");
  if (*version < libtmux::Version{.major = 3, .minor = 5}) {
    ASSERT_FALSE(mirrored.has_value());
    EXPECT_EQ(mirrored.error().kind, FailureKind::validation);
  } else {
    EXPECT_TRUE(mirrored.has_value()) << mirrored.error().diagnostic;
  }
  EXPECT_TRUE(server.is_alive());

  const auto json_attempt =
      window->select_layout(R"({"V":2,"L":{"t":"p","w":1,"h":1,"x":0,"y":0,"i":0}})");
  if (*version < libtmux::Version{.major = 3, .minor = 8}) {
    ASSERT_FALSE(json_attempt.has_value());
    EXPECT_EQ(json_attempt.error().kind, FailureKind::validation);
  } else if (!json_attempt.has_value()) {
    // Past the version gate: whatever this shape of JSON gets from tmux is
    // tmux's own refusal, not this method's.
    EXPECT_NE(json_attempt.error().kind, FailureKind::validation);
  }
  EXPECT_TRUE(server.is_alive());
}

// `layout_set_lookup` (layout-set.c) is a prefix match in tmux itself: `tile`
// and `even-h` apply cleanly on every supported version, never reaching the
// layout-string parser 3.3/3.3a crashes on.
TEST(Entity, SelectLayoutAcceptsAUniquePresetPrefix) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("layout-prefix");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());
  ASSERT_TRUE(window->split().has_value());

  ASSERT_TRUE(window->select_layout("tiled").has_value());
  const auto tiled = window->refresh();
  ASSERT_TRUE(tiled.has_value()) << tiled.error().diagnostic;
  const std::string tiled_layout{tiled->layout()};

  ASSERT_TRUE(window->select_layout("main-vertical").has_value());
  const auto arranged = window->refresh();
  ASSERT_TRUE(arranged.has_value()) << arranged.error().diagnostic;
  ASSERT_NE(std::string{arranged->layout()}, tiled_layout);

  // "tile" and "even-h" are each a unique prefix of exactly one preset
  // name ("tiled", "even-horizontal") - neither is ambiguous, and neither
  // is a preset name tmux does not know.
  const auto tile_prefix = window->select_layout("tile");
  ASSERT_TRUE(tile_prefix.has_value()) << tile_prefix.error().diagnostic;
  const auto after_tile = window->refresh();
  ASSERT_TRUE(after_tile.has_value()) << after_tile.error().diagnostic;
  EXPECT_EQ(std::string{after_tile->layout()}, tiled_layout);

  const auto even_h_prefix = window->select_layout("even-h");
  ASSERT_TRUE(even_h_prefix.has_value()) << even_h_prefix.error().diagnostic;
  const auto after_even_h = window->refresh();
  ASSERT_TRUE(after_even_h.has_value()) << after_even_h.error().diagnostic;
  EXPECT_NE(std::string{after_even_h->layout()}, tiled_layout);

  EXPECT_TRUE(server.is_alive());
}

// The other half: a prefix ambiguous among the presets it could name is
// refused, naming what it could mean, rather than silently picking one or
// claiming tmux does not know it.
TEST(Entity, SelectLayoutRefusesAnAmbiguousPresetPrefixNamingCandidates) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("layout-ambiguous-prefix");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());

  // "even-" is a prefix of both "even-horizontal" and "even-vertical" on
  // every supported version - unconditionally ambiguous, never a name tmux
  // itself would resolve.
  const auto refused = window->select_layout("even-");
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, FailureKind::validation);
  EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(refused.error().diagnostic.find("even-horizontal"), std::string::npos)
      << refused.error().diagnostic;
  EXPECT_NE(refused.error().diagnostic.find("even-vertical"), std::string::npos)
      << refused.error().diagnostic;

  EXPECT_TRUE(server.is_alive());
}

// Below the version that adds the mirrored pair, "main-v"/"main-h" are
// unambiguous prefixes (apply on 3.3a, 3.4); at or after it they are ambiguous
// and refused (3.5 on).
TEST(Entity, SelectLayoutPrefixAmbiguityTracksTheMirroredPresetFloor) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto version = server.tmux_version();
  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  const Session session = only_session(server);

  const auto window = session.new_window("layout-mirrored-floor");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->split().has_value());

  const auto main_vertical_prefix = window->select_layout("main-v");
  const auto main_horizontal_prefix = window->select_layout("main-h");
  if (*version < libtmux::Version{.major = 3, .minor = 5}) {
    ASSERT_TRUE(main_vertical_prefix.has_value())
        << main_vertical_prefix.error().diagnostic;
    ASSERT_TRUE(main_horizontal_prefix.has_value())
        << main_horizontal_prefix.error().diagnostic;
  } else {
    ASSERT_FALSE(main_vertical_prefix.has_value());
    EXPECT_EQ(main_vertical_prefix.error().kind, FailureKind::validation);
    EXPECT_NE(main_vertical_prefix.error().diagnostic.find("main-vertical"),
              std::string::npos)
        << main_vertical_prefix.error().diagnostic;
    EXPECT_NE(main_vertical_prefix.error().diagnostic.find("main-vertical-mirrored"),
              std::string::npos)
        << main_vertical_prefix.error().diagnostic;

    ASSERT_FALSE(main_horizontal_prefix.has_value());
    EXPECT_EQ(main_horizontal_prefix.error().kind, FailureKind::validation);
    EXPECT_NE(
        main_horizontal_prefix.error().diagnostic.find("main-horizontal-mirrored"),
        std::string::npos)
        << main_horizontal_prefix.error().diagnostic;
  }
  EXPECT_TRUE(server.is_alive());
}

TEST(Entity, ToggleZoomZoomsAndUnzoomsAPane) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("zoom-guard");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto other = window->split();
  ASSERT_TRUE(other.has_value()) << other.error().diagnostic;

  const auto before = window->refresh();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  EXPECT_FALSE(before->zoomed());

  ASSERT_TRUE(other->toggle_zoom().has_value());
  const auto zoomed = window->refresh();
  ASSERT_TRUE(zoomed.has_value()) << zoomed.error().diagnostic;
  EXPECT_TRUE(zoomed->zoomed());

  ASSERT_TRUE(other->toggle_zoom().has_value());
  const auto unzoomed = window->refresh();
  ASSERT_TRUE(unzoomed.has_value()) << unzoomed.error().diagnostic;
  EXPECT_FALSE(unzoomed->zoomed());
}

TEST(Entity, AWindowMovesToAnIndexInItsOwnSession) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  // A second session whose indexes overlap, so a bare index would be
  // ambiguous and could land in the wrong place.
  const auto other = server.new_session("elsewhere");
  ASSERT_TRUE(other.has_value()) << other.error().diagnostic;

  const auto window = session.new_window("travelling");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  ASSERT_TRUE(window->move_to(9).has_value());

  const auto moved = window->refresh();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  EXPECT_EQ(moved->index(), 9);
  EXPECT_EQ(moved->session_id().value(), session.id().value());

  const auto elsewhere = other->windows();
  ASSERT_TRUE(elsewhere.has_value()) << elsewhere.error().diagnostic;
  EXPECT_EQ(elsewhere->size(), 1U);
}

TEST(Entity, MovingAWindowLeavesItsOtherLinksAlone) {
  // A window can be linked into several sessions, so a bare window id is not
  // a unique target: tmux resolves it to one of its homes and moving that one
  // unlinks the window from the session the caller never mentioned.
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto shared = session.new_window("shared");
  ASSERT_TRUE(shared.has_value()) << shared.error().diagnostic;

  const auto elsewhere = server.new_session("elsewhere");
  ASSERT_TRUE(elsewhere.has_value()) << elsewhere.error().diagnostic;
  ASSERT_TRUE(server
                  .run({"link-window", "-s", std::string{shared->id().value()}, "-t",
                        std::string{elsewhere->id().value()} + ":9"})
                  .has_value());

  ASSERT_TRUE(shared->move_to(5).has_value());

  const auto moved = shared->refresh();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  EXPECT_EQ(moved->index(), 5);

  // The link into the other session is still there, at the index it had.
  const auto linked = elsewhere->windows();
  ASSERT_TRUE(linked.has_value()) << linked.error().diagnostic;
  bool still_linked = false;
  for (const Window& window : *linked) {
    if (window.id().value() == shared->id().value()) {
      still_linked = true;
      EXPECT_EQ(window.index(), 9);
    }
  }
  EXPECT_TRUE(still_linked) << "moving a window unlinked it from another session";

  // And the move did not drag the user's focus along with it.
  const auto active = session.active_window();
  ASSERT_TRUE(active.has_value()) << active.error().diagnostic;
  EXPECT_NE(active->id().value(), shared->id().value());
}

TEST(Entity, APaneBreaksOutIntoAWindowOfItsOwn) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("crowded");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto added = window->split();
  ASSERT_TRUE(added.has_value()) << added.error().diagnostic;

  const auto broken = added->break_out("roomy");
  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), "roomy");
  EXPECT_NE(broken->id().value(), window->id().value());

  const auto moved = added->refresh();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  EXPECT_EQ(moved->window_id().value(), broken->id().value());

  // Unnamed is the path that crashes tmux 3.7, so it is exercised too.
  const auto second = window->split();
  ASSERT_TRUE(second.has_value()) << second.error().diagnostic;
  const auto unnamed = second->break_out();
  ASSERT_TRUE(unnamed.has_value()) << unnamed.error().diagnostic;
  EXPECT_FALSE(unnamed->id().value().empty());
  EXPECT_TRUE(server.is_alive()) << "break-pane took the server down";

  const auto literal_pane = window->split();
  ASSERT_TRUE(literal_pane.has_value()) << literal_pane.error().diagnostic;
  const auto literal = literal_pane->break_out("#{session_name}#");
  ASSERT_TRUE(literal.has_value()) << literal.error().diagnostic;
  EXPECT_EQ(literal->name(), "#{session_name}#");
}

TEST(Entity, BreakingAnOnlyPanePreservesItsWindow) {
  LIBTMUX_REQUIRES_TMUX(3, 6, "break-pane's created-window report");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session source = only_session(server);

  const auto original = source.active_window();
  ASSERT_TRUE(original.has_value()) << original.error().diagnostic;
  ASSERT_TRUE(original->rename("original").has_value());
  const auto pane = original->active_pane();
  ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;

  const auto destination = server.new_session("destination");
  ASSERT_TRUE(destination.has_value()) << destination.error().diagnostic;
  const auto broken = pane->break_out();

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->id().value(), original->id().value());
  EXPECT_EQ(broken->name(), "original");
  EXPECT_EQ(broken->session_id().value(), source.id().value());
  const auto moved = pane->refresh();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  EXPECT_EQ(moved->window_id().value(), original->id().value());
}

TEST(Entity, NamingAnOnlyPaneRenamesItInPlace) {
  LIBTMUX_REQUIRES_TMUX(3, 6, "break-pane's created-window report");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session source = only_session(server);

  const auto original = source.active_window();
  ASSERT_TRUE(original.has_value()) << original.error().diagnostic;
  const auto pane = original->active_pane();
  ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;

  const auto destination = server.new_session("destination");
  ASSERT_TRUE(destination.has_value()) << destination.error().diagnostic;
  constexpr std::string_view requested = "#{session_name}#,},comma";
  const auto broken = pane->break_out(requested);

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->id().value(), original->id().value());
  EXPECT_EQ(broken->name(), requested);
  EXPECT_EQ(broken->session_id().value(), source.id().value());
  const auto moved = pane->refresh();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  EXPECT_EQ(moved->window_id().value(), original->id().value());
}

TEST(Entity, RawTmux37RepairsACoincidentNaturalWindowName) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto version = server.tmux_version();
  ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
  if (*version != libtmux::Version{.major = 3, .minor = 7}) {
    GTEST_SKIP() << "raw tmux 3.7 compatibility path";
  }
  ASSERT_TRUE(server.set_global_option("automatic-rename", "on").has_value());
  const Session source = only_session(server);
  const auto crowded = source.new_window("crowded");
  ASSERT_TRUE(crowded.has_value()) << crowded.error().diagnostic;
  const auto pane = crowded->split();
  ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;
  const auto current = pane->refresh();
  ASSERT_TRUE(current.has_value()) << current.error().diagnostic;
  ASSERT_FALSE(current->command().empty());
  const std::string natural_name{current->command()};

  const auto broken = current->break_out(natural_name);

  ASSERT_TRUE(broken.has_value()) << broken.error().diagnostic;
  EXPECT_EQ(broken->name(), natural_name);
  const auto automatic_rename = broken->expand("#{automatic-rename}");
  ASSERT_TRUE(automatic_rename.has_value()) << automatic_rename.error().diagnostic;
  EXPECT_EQ(*automatic_rename, "0");
}

TEST(Entity, RawTmux37RejectsHooksBeforeNameRepair) {
  constexpr std::array hooks{
      std::string_view{"after-rename-window"},
      std::string_view{"window-renamed"},
      std::string_view{"after-display-message"},
  };
  for (const std::string_view hook : hooks) {
    SCOPED_TRACE(hook);
    auto fixture = libtmux::test::ScopedTmuxServer::start();
    ASSERT_TRUE(fixture.has_value()) << fixture.error();
    const Server server = connect(*fixture);
    const auto version = server.tmux_version();
    ASSERT_TRUE(version.has_value()) << version.error().diagnostic;
    if (*version != libtmux::Version{.major = 3, .minor = 7}) {
      GTEST_SKIP() << "raw tmux 3.7 compatibility path";
    }
    const auto configured = server.run(
        {"set-hook", "-g", std::string{hook}, "set-option -w @libtmux-hook 1"});
    ASSERT_TRUE(configured.has_value()) << configured.error().diagnostic;
    const Session source = only_session(server);
    const auto crowded = source.new_window("crowded");
    ASSERT_TRUE(crowded.has_value()) << crowded.error().diagnostic;
    const auto pane = crowded->split();
    ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;

    const auto broken = pane->break_out("roomy");

    ASSERT_FALSE(broken.has_value());
    EXPECT_NE(broken.error().delivery, libtmux::DeliveryStatus::not_started);
    EXPECT_NE(broken.error().diagnostic.find("name repair failed"), std::string::npos)
        << broken.error().diagnostic;
    const auto marker = server.run({"display-message", "-p", "still-alive"});
    ASSERT_TRUE(marker.has_value()) << marker.error().diagnostic;
    EXPECT_EQ(*marker, "still-alive\n");
  }
}

TEST(Entity, NumericFieldsCompareAsNumbersNotAsText) {
  // Indexes 2 and 10, which order the other way round as text.
  const auto recording = [](std::initializer_list<std::string_view> values) {
    EXPECT_EQ(values.size(), Window::kFields.size());
    std::string line;
    for (const std::string_view value : values) {
      line += value;
      line += libtmux::kFormatSeparator;
    }
    return line + "\n";
  };
  const std::string output = recording({"@0", "small", "1", "$0", "2", "1", "80", "24",
                                        "", "0", "0", "0", "1"}) +
                             recording({"@1", "large", "0", "$0", "10", "4", "200",
                                        "50", "", "0", "0", "0", "1"});

  const auto recorded = libtmux::Snapshot::from_recording(Window::kFields, output);
  ASSERT_NE(recorded, nullptr);
  const std::vector<Window> windows{Window{recorded, 0}, Window{recorded, 1}};

  auto later = windows | matching(window::index > 5);
  const auto found = first(later);
  ASSERT_TRUE(found.has_value());
  EXPECT_EQ(found->get().name(), "large");

  auto wide = windows | matching(window::width >= 200 && window::pane_count != 1);
  EXPECT_EQ(std::ranges::distance(wide), 1);

  auto none = windows | matching(window::height < 0);
  EXPECT_EQ(std::ranges::distance(none), 0);

  // The same comparison as text would have said "10" < "2".
  EXPECT_TRUE((window::index == 10)(windows.back()));
  EXPECT_FALSE((window::index <= 2)(windows.back()));

  // A handle projects as well as compares, and a number projects as a number:
  // ordering on the text tmux rendered would put index 10 ahead of index 2.
  std::vector<Window> reordered{Window{recorded, 1}, Window{recorded, 0}};
  std::ranges::sort(reordered, {}, window::index);
  EXPECT_EQ(reordered.front().index(), 2);
  EXPECT_EQ(reordered.back().index(), 10);

  // A string handle projects too, and a flag handle is a whole predicate, so
  // neither needs a lambda repeating the accessor.
  std::ranges::sort(reordered, std::ranges::greater{}, window::name);
  EXPECT_EQ(reordered.front().name(), "small");
  EXPECT_EQ(std::ranges::count_if(reordered, window::active), 1);
  EXPECT_EQ(std::ranges::max(reordered, {}, window::width).name(), "large");
}

TEST(Entity, CreationVerbsCarryTheFlagsTmuxHas) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  // A window that starts somewhere, split side by side, with the new pane
  // starting somewhere else — none of which was expressible before.
  const auto window = session.new_window(
      {.name = "arranged", .start_directory = "/tmp", .after_current = true});
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  EXPECT_EQ(window->name(), "arranged");

  const auto first = window->panes();
  ASSERT_TRUE(first.has_value()) << first.error().diagnostic;
  ASSERT_EQ(first->size(), 1U);
  // Resolved on both sides: macOS makes /tmp a symlink to /private/tmp, and the
  // pane reports where it actually is. Comparing the literal string would be
  // testing the platform's symlink layout rather than the start directory.
  EXPECT_EQ(std::filesystem::path{settled_path(first->at(0))},
            std::filesystem::canonical("/tmp"));

  const auto added =
      window->split({.horizontal = true, .start_directory = "/", .percentage = 25});
  ASSERT_TRUE(added.has_value()) << added.error().diagnostic;
  EXPECT_EQ(settled_path(*added), "/");

  const auto both = window->panes();
  ASSERT_TRUE(both.has_value()) << both.error().diagnostic;
  ASSERT_EQ(both->size(), 2U);
  // Side by side: they share a height and divide the width.
  EXPECT_EQ(both->at(0).height(), both->at(1).height());
  EXPECT_LT(both->at(1).width(), both->at(0).width());

  // Creating something does not move the user.
  const auto active = session.active_window();
  ASSERT_TRUE(active.has_value()) << active.error().diagnostic;
  EXPECT_NE(active->id().value(), window->id().value());

  EXPECT_FALSE(window->split({.percentage = 0}).has_value());
  EXPECT_FALSE(window->split({.percentage = 101}).has_value());
}

TEST(Entity, ASessionIsCreatedAtASizeAndADirectory) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto created = server.new_session({.name = "sized",
                                           .start_directory = "/tmp",
                                           .first_window_name = "shell",
                                           .width = 120,
                                           .height = 40});
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  EXPECT_EQ(created->name(), "sized");
  EXPECT_EQ(created->path(), "/tmp");

  const auto windows = created->windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_EQ(windows->size(), 1U);
  EXPECT_EQ(windows->at(0).name(), "shell");
  EXPECT_EQ(windows->at(0).width(), 120);
  EXPECT_EQ(windows->at(0).height(), 40);
}

TEST(Entity, CaptureReadsTheScrollbackWhenAskedTo) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto window = session.new_window("history");
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  const Pane& pane = panes->at(0);

  ASSERT_TRUE(pane.send_text("for i in $(seq 1 200); do echo scroll''back $i; done")
                  .has_value());
  ASSERT_TRUE(pane.send_key("Enter").has_value());

  std::string visible;
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    const auto text = pane.capture();
    ASSERT_TRUE(text.has_value()) << text.error().diagnostic;
    visible = *text;
    if (visible.find("scrollback 200") != std::string::npos) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  ASSERT_NE(visible.find("scrollback 200"), std::string::npos);
  // The visible pane has scrolled past the beginning.
  EXPECT_EQ(visible.find("scrollback 1\n"), std::string::npos);

  const auto history = pane.capture({.whole_history = true});
  ASSERT_TRUE(history.has_value()) << history.error().diagnostic;
  EXPECT_NE(history->find("scrollback 1\n"), std::string::npos);
  EXPECT_GT(history->size(), visible.size());
}

TEST(Entity, AWholeWorkspaceIsBuiltFromTypedVerbsAlone) {
  // The acceptance test for the option aggregates: a session, a window in a
  // directory, two panes side by side each running something, and a layout —
  // with no raw argv anywhere. The workspace consumer had to reach past the
  // library for every one of these.
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto session = server.new_session({.name = "typed", .start_directory = "/tmp"});
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;

  const auto editor = session->new_window({.name = "editor", .start_directory = "/"});
  ASSERT_TRUE(editor.has_value()) << editor.error().diagnostic;

  const auto logs = editor->split({.horizontal = true, .start_directory = "/tmp"});
  ASSERT_TRUE(logs.has_value()) << logs.error().diagnostic;
  ASSERT_TRUE(editor->select_layout("even-horizontal").has_value());

  const auto panes = editor->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_EQ(panes->size(), 2U);
  EXPECT_EQ(settled_path(panes->at(0)), "/");
  EXPECT_EQ(std::filesystem::path{settled_path(panes->at(1))},
            std::filesystem::canonical("/tmp"));

  // And the session the caller asked for is the one that exists.
  const auto listed = server.sessions();
  ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
  EXPECT_TRUE(std::ranges::any_of(
      *listed, [](const Session& row) { return row.name() == "typed"; }));
}

TEST(Entity, ARecordedSnapshotFiltersButCannotAct) {
  // What `list-panes -F` prints, written out: one value per field, each
  // closed by the separator, one line per pane.
  const auto recording = [](std::initializer_list<std::string_view> values) {
    EXPECT_EQ(values.size(), Pane::kFields.size());
    std::string line;
    for (const std::string_view value : values) {
      line += value;
      line += libtmux::kFormatSeparator;
    }
    return line + "\n";
  };
  const std::string output =
      recording({"%0",         "nvim",       "1",  "@0", "$0", "0", "editor", "4210",
                 "/dev/pts/3", "/home/user", "80", "24", "0",  "0", "1",      "0",
                 "1",          "1",          "0",  "0",  "0",  ""}) +
      recording({"%1",         "zsh",        "0",  "@0", "$0", "1", "shell", "4211",
                 "/dev/pts/4", "/home/user", "80", "24", "0",  "0", "0",     "1",
                 "1",          "1",          "1",  "40", "0",  ""});

  const auto recorded = libtmux::Snapshot::from_recording(Pane::kFields, output);
  ASSERT_NE(recorded, nullptr);
  ASSERT_EQ(recorded->rows().size(), 2U);

  const Pane editing{recorded, 0};
  EXPECT_EQ(editing.command(), "nvim");
  EXPECT_TRUE(editing.active());
  EXPECT_EQ(editing.pid(), 4210);
  EXPECT_EQ(editing.width(), 80);
  EXPECT_TRUE(editing.at_top());
  EXPECT_FALSE(editing.at_bottom());
  EXPECT_FALSE(editing.piping());
  EXPECT_EQ(editing.left(), 0);
  EXPECT_EQ(editing.top(), 0);
  EXPECT_TRUE(editing.session_name().empty());

  const Pane shell{recorded, 1};
  EXPECT_EQ(shell.left(), 40);
  EXPECT_EQ(shell.top(), 0);
  EXPECT_TRUE((pane::command.starts_with("nv") && pane::active)(editing));

  const auto killed = editing.kill();
  ASSERT_FALSE(killed.has_value());
  EXPECT_EQ(killed.error().kind, FailureKind::validation);
  EXPECT_EQ(killed.error().delivery, libtmux::DeliveryStatus::not_started);
}

// A recording is whatever field list its author passed, and a released schema
// is one of them: `pane_left` and `pane_top` were added after 0.1.0-alpha.8,
// so every recording written against that release names nineteen fields while
// this header names twenty-one. Reading one must answer, not run off the row.
//
// Under a sanitizer this is the whole test: an unbounded positional read
// reports a heap-buffer-overflow inside `Row::value` rather than failing an
// expectation.
TEST(Entity, ARecordingOfAnOlderSchemaReadsItsAbsentFieldsAsZero) {
  static constexpr std::array kReleasedPaneFields{
      std::string_view{"pane_id"},      std::string_view{"pane_current_command"},
      std::string_view{"pane_active"},  std::string_view{"window_id"},
      std::string_view{"session_id"},   std::string_view{"pane_index"},
      std::string_view{"pane_title"},   std::string_view{"pane_pid"},
      std::string_view{"pane_tty"},     std::string_view{"pane_current_path"},
      std::string_view{"pane_width"},   std::string_view{"pane_height"},
      std::string_view{"pane_dead"},    std::string_view{"pane_in_mode"},
      std::string_view{"pane_at_top"},  std::string_view{"pane_at_bottom"},
      std::string_view{"pane_at_left"}, std::string_view{"pane_at_right"},
      std::string_view{"pane_pipe"}};
  static_assert(kReleasedPaneFields.size() < Pane::kFields.size(),
                "this test is about a recording naming fewer fields than the "
                "entity does; make it one short again if a field was removed");

  std::string output;
  for (const std::string_view value :
       {"%0", "nvim", "1", "@0", "$0", "0", "editor", "4210", "/dev/pts/3", "/home",
        "80", "24", "0", "0", "1", "0", "1", "1", "0"}) {
    output += value;
    output += libtmux::kFormatSeparator;
  }
  output += "\n";

  const auto recorded = libtmux::Snapshot::from_recording(kReleasedPaneFields, output);
  ASSERT_NE(recorded, nullptr);

  const Pane pane{recorded, 0};
  EXPECT_EQ(pane.id().value(), "%0");
  EXPECT_EQ(pane.command(), "nvim");
  EXPECT_EQ(pane.width(), 80);
  EXPECT_TRUE(pane.piping() == false);
  // Named by this header, absent from the recording.
  EXPECT_EQ(pane.left(), 0);
  EXPECT_EQ(pane.top(), 0);

  // The row index is the caller's too, and out of range is not a row.
  const Pane absent{recorded, 7};
  EXPECT_TRUE(absent.id().value().empty());
  EXPECT_EQ(absent.left(), 0);
}

// The two listings a caller is most likely to search are the two that could
// not be searched: which commands this tmux understands, and which buffer
// holds what. Both list like every other entity, so both filter like one.
TEST(Entity, CommandsAndBuffersFilterLikeEveryOtherListing) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto commands = server.commands();
  ASSERT_TRUE(commands.has_value()) << commands.error().diagnostic;
  ASSERT_FALSE(commands->empty());

  auto listing = *commands | matching(libtmux::command::name == "list-panes");
  const auto listed = libtmux::first(listing);
  ASSERT_TRUE(listed.has_value()) << "every supported tmux has list-panes";
  EXPECT_EQ(listed->get().name(), "list-panes");
  // `lsp` is its alias on every version in the supported range.
  EXPECT_EQ(listed->get().alias(), "lsp");

  ASSERT_TRUE(server.set_buffer("greeting", "hello").has_value());
  ASSERT_TRUE(server.set_buffer("other", "xy").has_value());

  const auto buffers = server.buffers();
  ASSERT_TRUE(buffers.has_value()) << buffers.error().diagnostic;

  auto named = *buffers | matching(libtmux::buffer::name == "greeting");
  const auto greeting = libtmux::first(named);
  ASSERT_TRUE(greeting.has_value());
  EXPECT_EQ(greeting->get().size(), 5);

  // A number compares as a number, which is the point of the typed handle.
  auto larger = *buffers | matching(libtmux::buffer::size > 2);
  EXPECT_EQ(std::ranges::distance(larger), 1);
}

// A pane that has exited is the one a supervisor most wants to ask about, and
// the status it exited with was the one thing an entity could not say.
TEST(Entity, ADeadPaneReportsWhatItExitedWith) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const Session session = only_session(server);

  const auto gate_path = fixture->tmux_tmpdir() / "exit-gate";
  ASSERT_EQ(::mkfifo(gate_path.c_str(), 0600), 0);
  std::fstream gate{gate_path, std::ios::in | std::ios::out};
  ASSERT_TRUE(gate.is_open());

  const auto window = session.new_window(
      {.name = "exiting", .start_directory = fixture->tmux_tmpdir().string()});
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto panes = window->panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());
  const Pane& pane = panes->front();

  // Still running, so there is no status — not a status of zero.
  EXPECT_FALSE(pane.exit_status().has_value());

  // Without this tmux destroys the pane and there is nothing left to ask.
  ASSERT_TRUE(pane.set_option("remain-on-exit", "on").has_value());
  ASSERT_TRUE(server
                  .run({"set-hook", "-p", "-t", pane.id().value(), "pane-died",
                        "wait-for -S exited"})
                  .has_value());

  // tmux 3.4 can lose SIGCHLD in libutempter's PTY teardown.
  // Hold the PTY until the shell's exit status is recorded.
  ASSERT_TRUE(pane.send_line("trap '' HUP; exec 3< exit-gate; "
                             "{ read -r release <&3; } & exit 7")
                  .has_value());
  const auto exited = server.wait_for("exited", libtmux::test::kHangGuard);
  ASSERT_TRUE(exited.has_value()) << exited.error().diagnostic;
  gate.close();

  const auto dead = pane.refresh();
  ASSERT_TRUE(dead.has_value()) << dead.error().diagnostic;

  const auto status = dead->exit_status();
  ASSERT_TRUE(status.has_value()) << "a dead pane reported no status";
  EXPECT_EQ(*status, 7);

  // And the same value is what a filter sees.
  const std::vector<Pane> one{*dead};
  EXPECT_EQ(std::ranges::distance(one | matching(pane::exit_status == 7)), 1);
  EXPECT_EQ(std::ranges::distance(one | matching(pane::exit_status == 0)), 0);
}

// The environment a new process starts with was reachable only as raw argv,
// which is why the MCP server issued `show-environment` by hand.
TEST(Entity, TheServerEnvironmentIsReadAndWrittenByName) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  ASSERT_TRUE(server.set_environment("LIBTMUX_PROBE", "seven").has_value());
  // Empty is a value, not an absence.
  ASSERT_TRUE(server.set_environment("LIBTMUX_EMPTY", "").has_value());
  // Remembered, as an instruction to keep it out of a child.
  ASSERT_TRUE(server.remove_environment("LIBTMUX_GONE").has_value());
  ASSERT_TRUE(server.set_environment("-r", "LIBTMUX_PROBE").has_value());

  const auto environment = server.environment();
  ASSERT_TRUE(environment.has_value()) << environment.error().diagnostic;

  const auto find = [&](std::string_view name) {
    return std::ranges::find(*environment, name, &libtmux::EnvironmentEntry::name);
  };

  const auto probe = find("LIBTMUX_PROBE");
  ASSERT_NE(probe, environment->end());
  ASSERT_TRUE(probe->value.has_value());
  EXPECT_EQ(*probe->value, "seven");

  const auto empty = find("LIBTMUX_EMPTY");
  ASSERT_NE(empty, environment->end());
  ASSERT_TRUE(empty->value.has_value()) << "an empty value is still a value";
  EXPECT_TRUE(empty->value->empty());

  // tmux prints this one as `-LIBTMUX_GONE`; it is a name with no value
  // rather than a name bound to nothing.
  const auto gone = find("LIBTMUX_GONE");
  ASSERT_NE(gone, environment->end());
  EXPECT_FALSE(gone->value.has_value());

  const auto dashed = find("-r");
  ASSERT_NE(dashed, environment->end());
  ASSERT_TRUE(dashed->value.has_value());
  EXPECT_EQ(*dashed->value, "LIBTMUX_PROBE");
  ASSERT_TRUE(server.unset_environment("-r").has_value());
  ASSERT_TRUE(server.remove_environment("-u").has_value());

  // Forgetting takes the name out of the listing altogether.
  ASSERT_TRUE(server.unset_environment("LIBTMUX_PROBE").has_value());
  const auto after = server.environment();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_EQ(
      std::ranges::find(*after, "LIBTMUX_PROBE", &libtmux::EnvironmentEntry::name),
      after->end());
  EXPECT_EQ(std::ranges::find(*after, "-r", &libtmux::EnvironmentEntry::name),
            after->end());
  const auto removed_dash =
      std::ranges::find(*after, "-u", &libtmux::EnvironmentEntry::name);
  ASSERT_NE(removed_dash, after->end());
  EXPECT_FALSE(removed_dash->value.has_value());
}

TEST(Entity, ANewSessionComesBackAsASession) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto created = server.new_session("second");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  EXPECT_EQ(created->name(), "second");

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_EQ(sessions->size(), 2U);

  ASSERT_TRUE(created->kill().has_value());
  const auto remaining = server.sessions();
  ASSERT_TRUE(remaining.has_value()) << remaining.error().diagnostic;
  EXPECT_EQ(remaining->size(), 1U);
}

} // namespace
