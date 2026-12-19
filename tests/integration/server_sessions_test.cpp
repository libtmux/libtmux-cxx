// Making a session, and ending the server that holds it.

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include "libtmux/entities.hpp"
#include "libtmux/relations.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::Server;

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

TEST(ServerSessions, NewSessionCreatesOneAndHandsItBack) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto created = server.new_session("made");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  EXPECT_EQ(created->name(), "made");

  // The server agrees it exists, and the returned value names the same one.
  const auto found = server.session("made");
  ASSERT_TRUE(found.has_value()) << found.error().diagnostic;
  EXPECT_EQ(found->id().str(), created->id().str());

  // Detached, so a library call never takes the terminal.
  EXPECT_FALSE(created->attached());
}

TEST(ServerSessions, MissingSessionLookupKeepsTheServerAlive) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto missing = server.session("missing-workspace");
  ASSERT_FALSE(missing.has_value());
  EXPECT_EQ(missing.error().kind, libtmux::FailureKind::missing);
  const auto keeper = server.session(fixture->session_name());
  ASSERT_TRUE(keeper.has_value()) << keeper.error().diagnostic;
  EXPECT_EQ(keeper->name(), fixture->session_name());
}

TEST(ServerSessions, KillEndsTheServerAndEverythingOnIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  ASSERT_TRUE(server.new_session("doomed").has_value());
  ASSERT_TRUE(server.is_alive());

  ASSERT_TRUE(server.kill().has_value());

  // Not "the sessions are gone" — the server itself is, which is why the
  // sessions are. Listing a dead server answers empty rather than failing.
  EXPECT_FALSE(server.is_alive());
  const auto listed = server.sessions();
  EXPECT_TRUE(!listed.has_value() || listed->empty());
}

} // namespace

// Fields tmux answers for every session and window, which nothing read.
//
// `libtmux.compatibility` proves tmux 3.3a knows each of these format tokens.
// That is a different claim from the value decoding correctly, and these are
// the four where nothing made the second one.

TEST(SessionFields, ReportsWhenTheSessionWasCreated) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto before = std::chrono::floor<std::chrono::seconds>(
      std::chrono::system_clock::now() - std::chrono::minutes{5});

  const Server server = connect(*fixture);
  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_FALSE(sessions->empty());

  // A timestamp rather than a number that happens to parse: it has to sit
  // between a moment before the fixture started and a moment after.
  const auto created = sessions->at(0).created();
  const auto after = std::chrono::floor<std::chrono::seconds>(
      std::chrono::system_clock::now() + std::chrono::minutes{5});
  EXPECT_GT(created, before);
  EXPECT_LT(created, after);
}

TEST(SessionFields, ReportsGroupMembership) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_FALSE(sessions->empty());
  // A session made on its own belongs to no group, and says so rather than
  // leaving the reader to interpret an empty name.
  EXPECT_FALSE(sessions->at(0).grouped());
  EXPECT_TRUE(sessions->at(0).group().empty());

  // Through `run`, because `NewSessionOptions` has no way to say "grouped
  // with": the typed surface cannot create the state these two fields report.
  const auto grouped = server.run({"new-session", "-d", "-s", "in-a-group", "-t",
                                   std::string{fixture->session_name()}});
  ASSERT_TRUE(grouped.has_value()) << grouped.error().diagnostic;

  const auto after = server.sessions();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  bool saw_group = false;
  for (const libtmux::Session& session : *after) {
    if (session.grouped()) {
      saw_group = true;
      EXPECT_FALSE(session.group().empty()) << session.name();
    }
  }
  EXPECT_TRUE(saw_group) << "a grouped session reported no group";
}

TEST(WindowFields, ReportsWhetherAWindowIsZoomed) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto windows = server.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_FALSE(windows->empty());
  const std::string id{windows->at(0).id().str()};
  EXPECT_FALSE(windows->at(0).zoomed()) << "a fresh window reported zoomed";

  // Zooming needs something to zoom into, so split first.
  const auto split = server.run({"split-window", "-d", "-t", id});
  ASSERT_TRUE(split.has_value()) << split.error().diagnostic;

  const auto zoomed = server.run({"resize-pane", "-Z", "-t", id});
  ASSERT_TRUE(zoomed.has_value()) << zoomed.error().diagnostic;

  const auto after = server.window(id);
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_TRUE(after->zoomed()) << "zoomed a window and it said otherwise";
}

TEST(ServerSessions, TypedEntityIdsResolveLookupsFiltersAndWait) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);
  const auto windows = server.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_FALSE(windows->empty());
  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());

  const libtmux::SessionId session_id = sessions->front().id();
  const libtmux::WindowId window_id = windows->front().id();
  const libtmux::PaneId pane_id = panes->front().id();

  const auto s = server.session(session_id);
  ASSERT_TRUE(s.has_value()) << s.error().diagnostic;
  EXPECT_EQ(s->id(), session_id);
  const auto w = server.window(window_id);
  ASSERT_TRUE(w.has_value()) << w.error().diagnostic;
  EXPECT_EQ(w->id(), window_id);
  const auto p = server.pane(pane_id);
  ASSERT_TRUE(p.has_value()) << p.error().diagnostic;
  EXPECT_EQ(p->id(), pane_id);

  EXPECT_EQ(
      std::ranges::distance(*panes | libtmux::matching(libtmux::pane::id == pane_id)),
      1);
  EXPECT_EQ(
      std::ranges::distance(
          *windows | libtmux::matching(libtmux::window::session_id == session_id)),
      static_cast<std::ptrdiff_t>(windows->size()));
  const auto windows_of =
      libtmux::children_of(*windows, libtmux::window::session_id, libtmux::session::id);
  EXPECT_EQ(std::ranges::distance(windows_of(*s)),
            static_cast<std::ptrdiff_t>(windows->size()));
  const auto owner =
      libtmux::parent_of(*sessions, libtmux::window::session_id, libtmux::session::id);
  ASSERT_NE(owner(*w), nullptr);
  EXPECT_EQ(owner(*w)->id(), session_id);

  ASSERT_TRUE(p->send_line("printf 'typed-id-ok\\n'").has_value());
  libtmux::WaitOptions options;
  options.timeout = std::chrono::seconds{5};
  const auto waited = server.wait_for_text(pane_id, "typed-id-ok", options);
  ASSERT_TRUE(waited.has_value()) << waited.error().diagnostic;
  EXPECT_TRUE(waited->matched());
  EXPECT_EQ(waited->outcome, libtmux::WaitOutcome::matched);
  EXPECT_EQ(waited->pane_id, pane_id.str());
  EXPECT_FALSE(waited->reason.has_value());

  const auto bad_session = server.session(libtmux::SessionId{"work.name"});
  ASSERT_FALSE(bad_session.has_value());
  EXPECT_EQ(bad_session.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(bad_session.error().delivery, libtmux::DeliveryStatus::not_started);
  const auto bad_window = server.window(libtmux::WindowId{});
  ASSERT_FALSE(bad_window.has_value());
  EXPECT_EQ(bad_window.error().kind, libtmux::FailureKind::validation);
  const auto bad_pane = server.pane(libtmux::PaneId{"@1"});
  ASSERT_FALSE(bad_pane.has_value());
  EXPECT_EQ(bad_pane.error().kind, libtmux::FailureKind::validation);
  const auto bad_wait = server.wait_for_text(libtmux::PaneId{"$1"}, "x", options);
  ASSERT_FALSE(bad_wait.has_value());
  EXPECT_EQ(bad_wait.error().kind, libtmux::FailureKind::validation);
}

TEST(ServerSessions, SubHandlesOutliveTheirServerValue) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  std::optional<libtmux::ServerBuffers> buffers;
  std::optional<libtmux::ServerKeys> keys;
  std::optional<libtmux::ServerEnvironment> env;
  std::optional<libtmux::ServerOptions> options;
  {
    auto server = Server::at_socket_path(fixture->socket_path().string());
    ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
    buffers.emplace(server->buffers());
    keys.emplace(server->keys());
    env.emplace(server->environment());
    options.emplace(server->options());
  }
  ASSERT_TRUE(buffers->set("sub", "hello").has_value());
  const auto listed_buffers = buffers->list();
  ASSERT_TRUE(listed_buffers.has_value()) << listed_buffers.error().diagnostic;
  EXPECT_FALSE(listed_buffers->empty());

  ASSERT_TRUE(keys->bind("subtable", "x", {"display-message", "ok"}).has_value());
  ASSERT_TRUE(keys->unbind("subtable", "x").has_value());

  ASSERT_TRUE(env->set("SUB_KEY", "val").has_value());
  const auto listed_env = env->list();
  ASSERT_TRUE(listed_env.has_value()) << listed_env.error().diagnostic;
  ASSERT_TRUE(env->unset("SUB_KEY").has_value());

  ASSERT_TRUE(options->set_global("@sub-opt", "42").has_value());
  const auto listed_opts = options->global();
  ASSERT_TRUE(listed_opts.has_value()) << listed_opts.error().diagnostic;
}

TEST(ServerSessions, ServerGuardKillsOnExitReleasesAndMoves) {
  struct TempDir {
    std::filesystem::path path;
    ~TempDir() {
      if (!path.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
      }
    }
  };
  char dir_a[] = "/tmp/libtmux-guard-a-XXXXXX";
  char dir_b[] = "/tmp/libtmux-guard-b-XXXXXX";
  char dir_c[] = "/tmp/libtmux-guard-c-XXXXXX";
  ASSERT_NE(::mkdtemp(dir_a), nullptr);
  const TempDir cleanup_a{dir_a};
  ASSERT_NE(::mkdtemp(dir_b), nullptr);
  const TempDir cleanup_b{dir_b};
  ASSERT_NE(::mkdtemp(dir_c), nullptr);
  const TempDir cleanup_c{dir_c};
  const auto sock_a = cleanup_a.path / "tmux.sock";
  const auto sock_b = cleanup_b.path / "tmux.sock";
  const auto sock_c = cleanup_c.path / "tmux.sock";

  auto srv_a =
      Server::startable_at_socket_path(sock_a, std::filesystem::path{"/dev/null"});
  auto srv_b =
      Server::startable_at_socket_path(sock_b, std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(srv_a.has_value()) << srv_a.error().diagnostic;
  ASSERT_TRUE(srv_b.has_value()) << srv_b.error().diagnostic;

  // Release disarms without killing.
  {
    auto released_guard = srv_a->kill_on_exit();
    ASSERT_TRUE(released_guard.armed());
    ASSERT_TRUE(released_guard.server().new_session("keep").has_value());
    ASSERT_TRUE(srv_a->is_alive());
    auto released = released_guard.release();
    EXPECT_FALSE(released_guard.armed());
    EXPECT_TRUE(released.has_value());
  }
  EXPECT_TRUE(srv_a->is_alive());

  // Move-assigning two handles for the same live server must not kill it.
  {
    auto alias_a = Server::at_socket_path(sock_a);
    ASSERT_TRUE(alias_a.has_value()) << alias_a.error().diagnostic;
    auto guard_one = srv_a->kill_on_exit();
    auto guard_two = alias_a->kill_on_exit();
    guard_one = std::move(guard_two);
    EXPECT_FALSE(guard_two.armed());
    EXPECT_TRUE(guard_one.armed());
    EXPECT_TRUE(srv_a->is_alive());
    static_cast<void>(guard_one.release());
  }
  EXPECT_TRUE(srv_a->is_alive());

  // Move-assign kills the previously armed server when target differs.
  {
    auto guard_a = srv_a->kill_on_exit();
    ASSERT_TRUE(srv_b->new_session("second").has_value());
    ASSERT_TRUE(srv_b->is_alive());
    auto guard_b = srv_b->kill_on_exit();
    guard_a = std::move(guard_b);
    EXPECT_FALSE(guard_b.armed());
    EXPECT_FALSE(srv_a->is_alive());
    EXPECT_TRUE(srv_b->is_alive());
    const auto killed = guard_a.kill_now();
    ASSERT_TRUE(killed.has_value()) << killed.error().diagnostic;
    EXPECT_FALSE(guard_a.armed());
    EXPECT_FALSE(srv_b->is_alive());
  }

  // Scope exit kills an armed server automatically.
  auto srv_c =
      Server::startable_at_socket_path(sock_c, std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(srv_c.has_value()) << srv_c.error().diagnostic;
  {
    auto guard = srv_c->kill_on_exit();
    const auto created = srv_c->new_session("ephemeral");
    ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
    ASSERT_TRUE(srv_c->is_alive());
  }
  EXPECT_FALSE(srv_c->is_alive());
}

TEST(ServerSessions, ServerSnapshotNavigatesLocallyWithoutExtraCommands) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  std::atomic<std::size_t> commands{0U};
  auto server = Server::at_socket_path(
      fixture->socket_path().string(),
      [&commands](const libtmux::CommandReport&) { commands.fetch_add(1U); });
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const auto second = server->new_session("other");
  ASSERT_TRUE(second.has_value()) << second.error().diagnostic;
  const auto linked = server->windows();
  ASSERT_TRUE(linked.has_value()) << linked.error().diagnostic;
  ASSERT_FALSE(linked->empty());
  const auto link_res = server->run({"link-window", "-s", linked->front().id().str(),
                                     "-t", second->id().str() + ":9"});
  ASSERT_TRUE(link_res.has_value()) << link_res.error().diagnostic;

  const std::size_t before = commands.load();
  const auto snap = server->snapshot();
  ASSERT_TRUE(snap.has_value()) << snap.error().diagnostic;
  const std::size_t after_snapshot = commands.load();
  EXPECT_EQ(after_snapshot - before, 3U);

  const auto s = snap->session(second->id());
  ASSERT_TRUE(s.has_value());
  const auto wins = snap->windows_of(*s);
  ASSERT_GE(wins.size(), 2U);
  for (const auto& w : wins) {
    const auto owner = snap->session_of(w);
    ASSERT_TRUE(owner.has_value());
    EXPECT_EQ(owner->id(), second->id());
    const auto panes = snap->panes_of(w);
    EXPECT_FALSE(panes.empty());
    for (const auto& p : panes) {
      const auto parent_w = snap->window_of(p);
      ASSERT_TRUE(parent_w.has_value());
      EXPECT_EQ(parent_w->session_id(), second->id());
      EXPECT_EQ(parent_w->id(), w.id());
      const auto parent_s = snap->session_of(p);
      ASSERT_TRUE(parent_s.has_value());
      EXPECT_EQ(parent_s->id(), second->id());
    }
  }
  const auto active_w = snap->active_window_of(*s);
  ASSERT_TRUE(active_w.has_value());
  const auto active_p = snap->active_pane_of(*s);
  ASSERT_TRUE(active_p.has_value());
  EXPECT_EQ(active_p->window_id(), active_w->id());
  EXPECT_EQ(snap->active_pane_of(*active_w)->id(), active_p->id());
  EXPECT_EQ(snap->pane(active_p->id())->id(), active_p->id());
  EXPECT_EQ(snap->window(active_w->id())->id(), active_w->id());
  // Linked window appears once per session when queried by bare WindowId.
  EXPECT_GE(snap->panes_of(linked->front().id()).size(), 2U);

  EXPECT_EQ(commands.load(), after_snapshot);
}

TEST(ServerSessions, OverControlReturnsCommandFailureAndChains) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const std::string socket = fixture->socket_path().string();

  const auto zero = Server::at_socket_path(socket).and_then(
      [&](const Server& s) { return s.over_control(fixture->session_name(), 0U); });
  ASSERT_FALSE(zero.has_value());
  EXPECT_EQ(zero.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(zero.error().delivery, libtmux::DeliveryStatus::not_started);

  const auto bad_id = Server::at_socket_path(socket).and_then(
      [](const Server& s) { return s.over_control(libtmux::SessionId{"@1"}); });
  ASSERT_FALSE(bad_id.has_value());
  EXPECT_EQ(bad_id.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(bad_id.error().delivery, libtmux::DeliveryStatus::not_started);

  const auto server = connect(*fixture);
  const auto supported = server.available(libtmux::ServerFeature::control_mode);
  ASSERT_TRUE(supported.has_value()) << supported.error().diagnostic;
  if (!*supported) {
    const auto refused = server.over_control(fixture->session_name());
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, libtmux::FailureKind::unsupported);
    EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started);
  }
}
