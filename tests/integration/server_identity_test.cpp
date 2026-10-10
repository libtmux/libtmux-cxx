// Which tmux server a value came from, and what depends on knowing.
//
// tmux numbers ids per server. Two servers started a second apart both hold
// `$0`, `@0` and `%0`, so an id carried from one to the other does not fail to
// resolve — it resolves to something else, and tmux reports success. Every
// assertion here rests on that: the fixtures deliberately collide.

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>

#if !defined(_WIN32)
#include <cerrno>
#include <csignal>
#include <cstring>
// mkdtemp is POSIX and glibc declares it in <stdlib.h>; <cstdlib>
// promises only the std:: names.
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <gtest/gtest.h>

#include "libtmux/cardinality.hpp"
#include "libtmux/command.hpp"
#include "libtmux/control.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/environment_guard.hpp"
#include "libtmux/testing/scoped_server.hpp"
#include "support/sandbox.hpp"

namespace {

using libtmux::Server;

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

class ServerCleanup final {
public:
  explicit ServerCleanup(Server server) : server_{std::move(server)} {}
  ~ServerCleanup() { static_cast<void>(server_.kill()); }

  ServerCleanup(const ServerCleanup&) = delete;
  ServerCleanup& operator=(const ServerCleanup&) = delete;

private:
  Server server_;
};

struct ServerIdentity {
  std::string pid;
  std::string socket;
};

// Which server answers this handle, as that server says.
std::optional<ServerIdentity> identify(const Server& server) {
  const auto pid = server.expand("#{pid}");
  const auto socket = server.expand("#{socket_path}");
  if (!pid.has_value() || !socket.has_value()) {
    return std::nullopt;
  }
  return ServerIdentity{*pid, *socket};
}

bool is_under(const std::filesystem::path& path, const std::filesystem::path& tree) {
  std::error_code failed;
  const auto resolved = std::filesystem::weakly_canonical(path, failed);
  const auto root = std::filesystem::canonical(tree, failed);
  if (failed) {
    return false;
  }
  const auto relative = resolved.lexically_relative(root);
  return !relative.empty() && *relative.begin() != "..";
}

bool process_gone(const std::string& text) {
  long number = 0;
  if (std::from_chars(text.data(), text.data() + text.size(), number).ec !=
      std::errc{}) {
    return false;
  }
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  while (std::chrono::steady_clock::now() < deadline) {
    if (::kill(static_cast<pid_t>(number), 0) != 0 && errno == ESRCH) {
      return true;
    }
#if defined(__linux__)
    // Dead but not yet reaped by whatever adopted the daemon.
    std::ifstream stat{"/proc/" + text + "/stat"};
    std::string line;
    if (std::getline(stat, line) && line.rfind(") Z ") != std::string::npos) {
      return true;
    }
#endif
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  return false;
}

// Ends the server a case started, and only that one. A handle that names no
// socket sends `kill-server` to whichever server tmux resolves for itself,
// which inside a pane is the server the suite was started from, so the server
// that answers is identified first and the command is withheld unless it is
// the one `record()` saw, in the case's private tree.
class OwnServerCleanup final {
public:
  OwnServerCleanup(Server server, std::filesystem::path private_tree)
      : server_{std::move(server)}, tree_{std::move(private_tree)} {}
  ~OwnServerCleanup() { finish(); }

  OwnServerCleanup(const OwnServerCleanup&) = delete;
  OwnServerCleanup& operator=(const OwnServerCleanup&) = delete;

  // Call once the server exists.
  std::optional<ServerIdentity> record() {
    started_ = identify(server_);
    return started_;
  }

  void finish() {
    if (finished_) {
      return;
    }
    finished_ = true;
    const auto answering = identify(server_);
    if (!answering.has_value()) {
      // Nothing answers: either the server is gone or its socket is, and a
      // server whose socket is gone can no longer be told to exit.
      if (started_.has_value()) {
        EXPECT_TRUE(process_gone(started_->pid))
            << "the server this case started no longer answers and is still running";
      }
      return;
    }
    const bool private_socket = is_under(answering->socket, tree_);
    const bool started_here = !started_.has_value() || started_->pid == answering->pid;
    if (!private_socket || !started_here) {
      ADD_FAILURE() << "kill-server withheld: "
                    << (private_socket
                            ? "a server this case did not start answered"
                            : "a server outside the case's private tree answered");
      return;
    }
    static_cast<void>(server_.kill());
    EXPECT_TRUE(process_gone(answering->pid))
        << "the server this case started is still running after kill-server";
  }

private:
  Server server_;
  std::filesystem::path tree_;
  std::optional<ServerIdentity> started_;
  bool finished_{false};
};

// Removes a case's private tree when the case ends. Declare it before the
// cleanup of the server inside the tree: destruction runs the other way, so the
// server is stopped while its socket still exists. Once the directory is gone,
// nothing can tell the server to exit, and it outlives the suite.
class RemovedTree final {
public:
  explicit RemovedTree(std::filesystem::path tree) : tree_{std::move(tree)} {}
  ~RemovedTree() {
    std::error_code ignored;
    std::filesystem::remove_all(tree_, ignored);
  }

  RemovedTree(const RemovedTree&) = delete;
  RemovedTree& operator=(const RemovedTree&) = delete;

private:
  std::filesystem::path tree_;
};

class ReplacedSocket final {
public:
  ReplacedSocket(std::filesystem::path selected, std::filesystem::path retained,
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

  ~ReplacedSocket() { static_cast<void>(restore()); }

  ReplacedSocket(const ReplacedSocket&) = delete;
  ReplacedSocket& operator=(const ReplacedSocket&) = delete;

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

enum class StartableSelector { path, name, default_ };

class StartableServerIdentity : public testing::TestWithParam<StartableSelector> {};

std::string
selector_name(const testing::TestParamInfo<StartableSelector>& information) {
  switch (information.param) {
  case StartableSelector::path:
    return "Path";
  case StartableSelector::name:
    return "Name";
  case StartableSelector::default_:
    return "Default";
  }
  return "Unknown";
}

TEST_P(StartableServerIdentity, PublishesTheCreatedServersExactIdentity) {
  libtmux::test::ScopedTmuxServerOptions owner_options;
  owner_options.mode = libtmux::test::SocketMode::Name;
  auto owner = libtmux::test::ScopedTmuxServer::start(std::move(owner_options));
  ASSERT_TRUE(owner.has_value()) << owner.error();
  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               owner->tmux_tmpdir().string()};
  // `startable_at_default()` names no socket, so tmux chooses the server: the
  // one TMUX names when it is set, which inside a pane is the server this suite
  // was started from.
  const libtmux::test_support::ScopedUnset no_tmux{"TMUX"};
  const libtmux::test_support::ScopedUnset no_pane{"TMUX_PANE"};
  const libtmux::test_support::ScopedUnset no_socket_name{"LIBTMUX_SOCKET"};
  const libtmux::test_support::ScopedUnset no_socket_path{"LIBTMUX_SOCKET_PATH"};
  const std::filesystem::path selected = owner->tmux_tmpdir() / "startable.sock";
  // tmux spends `$TMUX_TMPDIR/tmux-<uid>/` before this name, and macOS gives
  // `sun_path` four fewer bytes than Linux does. `startable-name` overran it by
  // one byte under a real `$TMPDIR`.
  constexpr std::string_view socket_name{"startable"};

  const auto open = [&]() -> libtmux::expected<Server, libtmux::CommandFailure> {
    switch (GetParam()) {
    case StartableSelector::path:
      return Server::startable_at_socket_path(selected.string(),
                                              std::filesystem::path{"/dev/null"});
    case StartableSelector::name:
      return Server::startable_at_socket_name(socket_name,
                                              std::filesystem::path{"/dev/null"});
    case StartableSelector::default_:
      return Server::startable_at_default(std::filesystem::path{"/dev/null"});
    }
    return Server::startable_at_default(std::filesystem::path{"/dev/null"});
  };
  auto opened = open();
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  OwnServerCleanup cleanup{*opened, owner->tmux_tmpdir()};

  const auto created = opened->new_session("startable-original");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  // The server this case started, and what the end of it may kill.
  const auto started = cleanup.record();
  ASSERT_TRUE(started.has_value());
  EXPECT_TRUE(is_under(started->socket, owner->tmux_tmpdir()))
      << "the server this case started listens outside its private tree";
  EXPECT_NE(started->pid, std::to_string(owner->server_pid()))
      << "the case reached the owner's server, not one of its own";
  const auto attach = created->attach_command();
  ASSERT_TRUE(attach.has_value()) << attach.error().diagnostic;
  ASSERT_GE(attach->argv().size(), 5U);
  EXPECT_EQ(attach->argv()[1], "-S");
  EXPECT_NE(attach->argv()[2], opened->socket_path());
  const auto aliased =
      libtmux::test::same_socket_inode(attach->argv()[2], opened->socket_path());
  ASSERT_TRUE(aliased.has_value()) << aliased.error();
  EXPECT_TRUE(*aliased);

  const auto reopen = [&]() -> libtmux::expected<Server, libtmux::CommandFailure> {
    switch (GetParam()) {
    case StartableSelector::path:
      return Server::at_socket_path(opened->socket_path());
    case StartableSelector::name:
      return Server::at_socket_name(socket_name);
    case StartableSelector::default_:
      return Server::at_default();
    }
    return Server::at_default();
  };
  auto reopened = reopen();
  ASSERT_TRUE(reopened.has_value()) << reopened.error().diagnostic;
  const auto sessions = reopened->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const auto same = std::ranges::find(*sessions, created->id(), &libtmux::Session::id);
  ASSERT_NE(same, sessions->end());
  EXPECT_EQ(*created, *same);

  const auto windows = opened->windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  ASSERT_FALSE(windows->empty());
  const auto destination = reopened->new_session("startable-cross-handle");
  ASSERT_TRUE(destination.has_value()) << destination.error().diagnostic;
  EXPECT_TRUE(windows->front().link_to(*destination).has_value());

  cleanup.finish();
  EXPECT_TRUE(owner->is_alive()) << "kill-server reached the owner's server";
}

INSTANTIATE_TEST_SUITE_P(AllSelectors, StartableServerIdentity,
                         testing::Values(StartableSelector::path,
                                         StartableSelector::name,
                                         StartableSelector::default_),
                         selector_name);

#if !defined(_WIN32)
// PublishesTheCreatedServersExactIdentity above points TMUX_TMPDIR at an
// owner ScopedTmuxServer's own directory, whose startup already created
// `tmux-<uid>/` as a side effect — masking the defect this proves fixed:
// `startable_at_*` pinned its very first command, the one that has to
// create that directory, to `-S <resolved path>`. tmux only creates a
// missing `tmux-<uid>/` when it resolves the path itself (no selector, or
// `-L`); handed one directly with `-S`, it prints "error creating ..." on
// stderr and still exits 0, so nothing upstream saw it fail. This points
// TMUX_TMPDIR at a directory nothing has touched, so `tmux-<uid>/` is
// missing exactly as it would be for a first run.
TEST(ServerIdentity, StartableAtSocketNameSucceedsUnderAFreshTmuxTmpdir) {
  std::error_code parent_error;
  const auto parent =
      std::filesystem::canonical(std::filesystem::temp_directory_path(), parent_error);
  ASSERT_FALSE(parent_error) << parent_error.message();
  auto pattern = (parent / "libtmux-cxx-fresh-XXXXXX").string();
  ASSERT_NE(::mkdtemp(pattern.data()), nullptr) << std::strerror(errno);
  const std::filesystem::path fresh_tmpdir{pattern};
  const RemovedTree removal{fresh_tmpdir};
  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR", fresh_tmpdir.string()};

  auto opened = Server::startable_at_socket_name("cxx12-fresh",
                                                 std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  OwnServerCleanup cleanup{*opened, fresh_tmpdir};

  const auto created = opened->new_session("fresh-tmpdir-session");
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;
  ASSERT_TRUE(cleanup.record().has_value());

  // Stopped here, or by `cleanup` on a failure above, and only then is the tree
  // removed. The server has to be gone, not merely unreachable.
  cleanup.finish();
  EXPECT_FALSE(opened->is_alive()) << "a server still answers after kill-server";
}
#endif

TEST(ServerIdentity, ConcurrentFirstStartPinsTheOriginalServer) {
  auto owner = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(owner.has_value()) << owner.error();
  const std::filesystem::path selected = owner->tmux_tmpdir() / "concurrent.sock";
  auto opened = Server::startable_at_socket_path(selected.string(),
                                                 std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  ServerCleanup cleanup{*opened};

  auto first = std::async(std::launch::async,
                          [&opened] { return opened->new_session("concurrent-one"); });
  auto second = std::async(std::launch::async,
                           [&opened] { return opened->new_session("concurrent-two"); });
  const auto one = first.get();
  const auto two = second.get();
  ASSERT_TRUE(one.has_value()) << one.error().diagnostic;
  ASSERT_TRUE(two.has_value()) << two.error().diagnostic;
  EXPECT_EQ(one->connection_identity(), two->connection_identity());
  const auto attach = one->attach_command();
  ASSERT_TRUE(attach.has_value()) << attach.error().diagnostic;
  ASSERT_GE(attach->argv().size(), 3U);
  const std::filesystem::path retained = attach->argv()[2];

  auto replacement = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(replacement.has_value()) << replacement.error();
  {
    ReplacedSocket replaced{selected, retained, replacement->socket_path()};
    ASSERT_FALSE(replaced.error()) << replaced.error().message();
    const auto still_original = opened->sessions();
    ASSERT_TRUE(still_original.has_value()) << still_original.error().diagnostic;
    std::vector<std::string> names;
    for (const libtmux::Session& session : *still_original) {
      names.emplace_back(session.name());
    }
    std::ranges::sort(names);
    EXPECT_EQ(names, (std::vector<std::string>{"concurrent-one", "concurrent-two"}));

    auto now_selected = Server::at_socket_path(selected.string());
    ASSERT_TRUE(now_selected.has_value()) << now_selected.error().diagnostic;
    const auto replacement_sessions = now_selected->sessions();
    ASSERT_TRUE(replacement_sessions.has_value())
        << replacement_sessions.error().diagnostic;
    ASSERT_FALSE(replacement_sessions->empty());
    EXPECT_NE(one.value(), replacement_sessions->front());
    const auto windows = opened->windows();
    ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
    ASSERT_FALSE(windows->empty());
    const auto crossed = windows->front().link_to(replacement_sessions->front());
    ASSERT_FALSE(crossed.has_value());
    EXPECT_EQ(crossed.error().kind, libtmux::FailureKind::validation);

    const std::error_code restored = replaced.restore();
    ASSERT_FALSE(restored) << restored.message();
  }
  const auto aliased = libtmux::test::same_socket_inode(selected, retained);
  ASSERT_TRUE(aliased.has_value()) << aliased.error();
  EXPECT_TRUE(*aliased);
}

// A `-S` selector under a parent directory that does not exist yet is a
// shape tmux itself cannot self-heal (unlike `-L`/no-selector, which get
// its own `tmux-<uid>/` auto-mkdir).
// Raw tmux prints "error creating <path> (No such file or directory)" to
// stderr and still exits 0, so the failure is invisible unless that stderr
// is read - the same quirk `StartableAtSocketNameSucceedsUnderAFreshTmuxTmpdir`
// guards for the auto-mkdir path. The previous message here gave no reason
// at all. The diagnostic has to carry tmux's reason when there is one and say
// there was none when there is not - never a bare message a reader cannot act
// on.
TEST(ServerIdentity, StartableAtSocketPathUnderAMissingParentSurfacesTmuxsOwnReason) {
  auto scratch = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(scratch.has_value()) << scratch.error();
  const std::filesystem::path selected =
      scratch->tmux_tmpdir() / "not-yet-created" / "mysock";

  auto opened = Server::startable_at_socket_path(selected.string(),
                                                 std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  ServerCleanup cleanup{*opened};

  const auto created = opened->new_session("first");
  ASSERT_FALSE(created.has_value());
  EXPECT_FALSE(opened->is_alive());
  const bool explained =
      created.error().diagnostic.find("error creating") != std::string::npos ||
      created.error().diagnostic.find("tmux gave no reason") != std::string::npos;
  EXPECT_TRUE(explained) << created.error().diagnostic;
}

// The two servers really do use the same ids, which is what makes every
// refusal below load-bearing rather than theoretical.
TEST(ServerIdentity, TwoServersNumberTheirObjectsTheSameWay) {
  auto left = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(left.has_value()) << left.error();
  auto right = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(right.has_value()) << right.error();

  const auto here = connect(*left).panes();
  ASSERT_TRUE(here.has_value()) << here.error().diagnostic;
  const auto there = connect(*right).panes();
  ASSERT_TRUE(there.has_value()) << there.error().diagnostic;
  ASSERT_FALSE(here->empty());
  ASSERT_FALSE(there->empty());

  EXPECT_EQ(here->front().id().value(), there->front().id().value());
  // Same id, different servers, so not the same pane.
  EXPECT_NE(here->front(), there->front());
}

TEST(ServerIdentity, SwappingPanesAcrossServersIsRefusedRatherThanMisdirected) {
  auto left = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(left.has_value()) << left.error();
  auto right = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(right.has_value()) << right.error();

  const Server here = connect(*left);
  const Server there = connect(*right);
  const auto mine = here.panes();
  ASSERT_TRUE(mine.has_value()) << mine.error().diagnostic;
  const auto theirs = there.panes();
  ASSERT_TRUE(theirs.has_value()) << theirs.error().diagnostic;

  // Without the check this ran against `left` carrying `right`'s pane id,
  // found the pane of that id on `left`, swapped it, and answered success.
  const auto refused = mine->front().swap_with(theirs->front());
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started)
      << "a refusal before dispatch is what makes it safe to report";
  EXPECT_NE(refused.error().diagnostic.find("different tmux servers"),
            std::string::npos)
      << "diagnostic was: " << refused.error().diagnostic;
}

TEST(ServerIdentity, EveryCommandCombiningTwoValuesChecksTheirServers) {
  auto left = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(left.has_value()) << left.error();
  auto right = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(right.has_value()) << right.error();

  const Server here = connect(*left);
  const Server there = connect(*right);

  const auto my_sessions = here.sessions();
  ASSERT_TRUE(my_sessions.has_value()) << my_sessions.error().diagnostic;
  const auto their_sessions = there.sessions();
  ASSERT_TRUE(their_sessions.has_value()) << their_sessions.error().diagnostic;
  const auto my_windows = here.windows();
  ASSERT_TRUE(my_windows.has_value()) << my_windows.error().diagnostic;
  const auto their_windows = there.windows();
  ASSERT_TRUE(their_windows.has_value()) << their_windows.error().diagnostic;
  const auto my_panes = here.panes();
  ASSERT_TRUE(my_panes.has_value()) << my_panes.error().diagnostic;
  const auto their_panes = there.panes();
  ASSERT_TRUE(their_panes.has_value()) << their_panes.error().diagnostic;

  const auto refuses = [](const auto& outcome, std::string_view what) {
    ASSERT_FALSE(outcome.has_value()) << what << " should have been refused";
    EXPECT_EQ(outcome.error().kind, libtmux::FailureKind::validation) << what;
    EXPECT_EQ(outcome.error().delivery, libtmux::DeliveryStatus::not_started) << what;
  };

  refuses(my_windows->front().link_to(their_sessions->front()), "link_to");
  refuses(my_windows->front().swap_with(their_windows->front()), "window swap_with");
  refuses(my_panes->front().swap_with(their_panes->front()), "pane swap_with");
  refuses(my_panes->front().join(their_windows->front()), "join");

  ASSERT_TRUE(there.set_buffer("crossed", "content").has_value());
  const auto their_buffers = there.buffers();
  ASSERT_TRUE(their_buffers.has_value()) << their_buffers.error().diagnostic;
  ASSERT_FALSE(their_buffers->empty());
  refuses(my_panes->front().paste(their_buffers->front()), "paste");
}

// The same server reached twice is one server. Two `Server` values over one
// socket used to produce entities that compared unequal, because equality was
// which handle they came through rather than which tmux they name.
TEST(ServerIdentity, TwoHandlesOnOneSocketDescribeTheSameObjects) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();

  const Server first = connect(*fixture);
  const Server second = connect(*fixture);
  ASSERT_NE(&first, &second);

  const auto here = first.sessions();
  ASSERT_TRUE(here.has_value()) << here.error().diagnostic;
  const auto there = second.sessions();
  ASSERT_TRUE(there.has_value()) << there.error().diagnostic;
  ASSERT_FALSE(here->empty());
  ASSERT_FALSE(there->empty());

  EXPECT_EQ(here->front(), there->front());
  // Equal values hash alike, so one keys a container the other can look in.
  std::unordered_set<libtmux::Session> seen;
  seen.insert(here->front());
  EXPECT_EQ(seen.count(there->front()), 1U);

  // And a command combining them is allowed, because it is one server.
  const auto windows = first.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  const auto other = second.new_session("elsewhere");
  ASSERT_TRUE(other.has_value()) << other.error().diagnostic;
  EXPECT_TRUE(windows->front().link_to(*other).has_value());
}

// Every command is dispatched through the private hard-link alias
// `pin_under` substitutes for the socket selector (the `sockaddr_un`
// length workaround), so a message tmux builds
// from its own invocation - "no server running on <socket>" - names that
// alias rather than the path the operator configured. Kill the server out
// from under a live handle so the next command's failure is tmux's own,
// genuinely mentioning a socket path, then check which path it names.
TEST(ServerIdentity, ADeadServerDiagnosticNamesTheOperatorsSocketNotTheAlias) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const std::string operator_path = fixture->socket_path().string();

  // Forces the alias to be pinned before the server dies, matching ordinary
  // use: a handle used at all before its server disappears.
  const auto before = server.sessions();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;

  ASSERT_TRUE(server.kill().has_value());
  const auto stopped_by = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  while (fixture->is_alive() && std::chrono::steady_clock::now() < stopped_by) {
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  ASSERT_FALSE(fixture->is_alive());

  const auto after = server.sessions();
  ASSERT_FALSE(after.has_value());
  EXPECT_NE(after.error().diagnostic.find(operator_path), std::string::npos)
      << after.error().diagnostic;
  EXPECT_EQ(after.error().diagnostic.find("/.libtmux-"), std::string::npos)
      << after.error().diagnostic;
}

TEST(ServerIdentity, RestartAtTheSameSocketIsANewServer) {
  auto original = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(original.has_value()) << original.error();
  const std::filesystem::path socket = original->socket_path();

  const Server stale = connect(*original);
  const auto stale_sessions = stale.sessions();
  ASSERT_TRUE(stale_sessions.has_value()) << stale_sessions.error().diagnostic;
  const auto stale_windows = stale.windows();
  ASSERT_TRUE(stale_windows.has_value()) << stale_windows.error().diagnostic;
  ASSERT_FALSE(stale_sessions->empty());
  ASSERT_FALSE(stale_windows->empty());

  ASSERT_TRUE(stale.kill().has_value());
  const auto stopped_by = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  while (original->is_alive() && std::chrono::steady_clock::now() < stopped_by) {
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  ASSERT_FALSE(original->is_alive());
  std::error_code removed;
  ASSERT_TRUE(std::filesystem::remove(socket, removed));
  ASSERT_FALSE(removed) << removed.message();

  auto replacement = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(replacement.has_value()) << replacement.error();
  std::error_code linked;
  std::filesystem::create_hard_link(replacement->socket_path(), socket, linked);
  ASSERT_FALSE(linked) << linked.message();

  const auto current = Server::at_socket_path(socket.string());
  ASSERT_TRUE(current.has_value()) << current.error().diagnostic;
  const auto current_sessions = current->sessions();
  ASSERT_TRUE(current_sessions.has_value()) << current_sessions.error().diagnostic;
  ASSERT_FALSE(current_sessions->empty());
  EXPECT_EQ(stale_sessions->front().id().value(),
            current_sessions->front().id().value());
  EXPECT_NE(stale_sessions->front(), current_sessions->front());

  std::unordered_set<libtmux::Session> sessions;
  sessions.insert(stale_sessions->front());
  sessions.insert(current_sessions->front());
  EXPECT_EQ(sessions.size(), 2U);

  const auto renamed = stale_sessions->front().rename("stale-write");
  EXPECT_FALSE(renamed.has_value());
  const auto after_rename = current->sessions();
  ASSERT_TRUE(after_rename.has_value()) << after_rename.error().diagnostic;
  EXPECT_EQ(after_rename->front().name(), replacement->session_name());

  const auto destination = current->new_session("destination");
  ASSERT_TRUE(destination.has_value()) << destination.error().diagnostic;
  const auto crossed = stale_windows->front().link_to(*destination);
  ASSERT_FALSE(crossed.has_value());
  EXPECT_EQ(crossed.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(crossed.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST(ServerIdentity, AHandleOpenedBeforeTheSocketExistsNeverAcquiresAServer) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto late_socket = fixture->tmux_tmpdir() / "late-socket";

  const auto stale = Server::at_socket_path(late_socket.string());
  ASSERT_TRUE(stale.has_value()) << stale.error().diagnostic;

  const auto creation = stale->new_session("must-not-start");
  ASSERT_FALSE(creation.has_value());
  EXPECT_EQ(creation.error().kind, libtmux::FailureKind::missing);
  EXPECT_EQ(creation.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_FALSE(stale->is_alive());

  const auto direct_control = stale->control("must-not-start");
  ASSERT_FALSE(direct_control.has_value());
  EXPECT_NE(direct_control.error().message.find("no socket"), std::string::npos);

  std::error_code linked;
  std::filesystem::create_hard_link(fixture->socket_path(), late_socket, linked);
  ASSERT_FALSE(linked) << linked.message();

  const auto refused = stale->sessions();
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().kind, libtmux::FailureKind::missing);
  EXPECT_EQ(refused.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(refused.error().diagnostic.find("reopen it after the server starts"),
            std::string::npos)
      << refused.error().diagnostic;

  const auto current = Server::at_socket_path(late_socket.string());
  ASSERT_TRUE(current.has_value()) << current.error().diagnostic;
  const auto sessions = current->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_FALSE(sessions->empty());
}

// A path and the name that resolves to it select one server, so values from
// the two spellings are the same values. Comparing the argv instead called
// them two.
TEST(ServerIdentity, ANameAndThePathItResolvesToAreOneServer) {
  libtmux::test::ScopedTmuxServerOptions options;
  options.mode = libtmux::test::SocketMode::Name;
  auto fixture = libtmux::test::ScopedTmuxServer::start(std::move(options));
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto name = fixture->socket_name();
  ASSERT_TRUE(name.has_value());

  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               fixture->tmux_tmpdir().string()};
  const auto by_name = Server::at_socket_name(std::string{*name});
  ASSERT_TRUE(by_name.has_value());

  // Ask tmux where that name landed, then reach the same server by that path.
  const auto socket = by_name->expand("#{socket_path}");
  ASSERT_TRUE(socket.has_value()) << socket.error().diagnostic;
  const auto by_path = Server::at_socket_path(*socket);
  ASSERT_TRUE(by_path.has_value());

  const auto named = by_name->sessions();
  ASSERT_TRUE(named.has_value()) << named.error().diagnostic;
  const auto pathed = by_path->sessions();
  ASSERT_TRUE(pathed.has_value()) << pathed.error().diagnostic;
  ASSERT_FALSE(named->empty());
  ASSERT_FALSE(pathed->empty());

  EXPECT_EQ(named->front(), pathed->front())
      << "the same tmux reached two ways is the same tmux";
}

// The resolution here is a copy of tmux's, so tmux is the oracle: if a release
// changes where a label lands, this fails rather than the library quietly
// deciding two servers are one.
TEST(ServerIdentity, ResolutionAgreesWithTheRunningTmux) {
  libtmux::test::ScopedTmuxServerOptions options;
  options.mode = libtmux::test::SocketMode::Name;
  auto fixture = libtmux::test::ScopedTmuxServer::start(std::move(options));
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto name = fixture->socket_name();
  ASSERT_TRUE(name.has_value());

  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               fixture->tmux_tmpdir().string()};
  const auto server = Server::at_socket_name(std::string{*name});
  ASSERT_TRUE(server.has_value());

  const auto reported = server->expand("#{socket_path}");
  ASSERT_TRUE(reported.has_value()) << reported.error().diagnostic;

  // A path-selected server over the same socket must identify as the same
  // string the name-selected one resolved to, which is only true when the
  // resolution matched what tmux did.
  const auto twin = Server::at_socket_path(*reported);
  ASSERT_TRUE(twin.has_value());
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const auto twin_sessions = twin->sessions();
  ASSERT_TRUE(twin_sessions.has_value()) << twin_sessions.error().diagnostic;
  ASSERT_FALSE(sessions->empty());
  ASSERT_FALSE(twin_sessions->empty());
  EXPECT_EQ(sessions->front().connection_identity(),
            twin_sessions->front().connection_identity())
      << "resolved to " << sessions->front().connection_identity() << ", tmux says "
      << *reported;
}

} // namespace

// `Server::from_env()` — the one factory that reaches a server this process
// did not create.
//
// It reads `$TMUX`, which tmux sets inside every pane as
// `<socket path>,<server pid>,<session id>`. A socket path may itself contain
// a comma, so the split is at the last one that could begin the pid rather
// than the first found — and until these tests there was nothing holding that
// apart from the simpler reading that breaks on such a path.

TEST(ServerFromEnvironment, RefusesWhenNotRunningInsideTmux) {
  const libtmux::test::EnvironmentGuard outside{"TMUX", ""};
  const auto server = Server::from_env();
  ASSERT_FALSE(server.has_value());
  EXPECT_EQ(server.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(server.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_NE(server.error().diagnostic.find("not running inside tmux"),
            std::string::npos)
      << server.error().diagnostic;
}

TEST(ServerFromEnvironment, RefusesAValueThatNamesNoSocket) {
  const libtmux::test::EnvironmentGuard inside{"TMUX", ",1,0"};
  const auto server = Server::from_env();
  ASSERT_FALSE(server.has_value());
  EXPECT_EQ(server.error().kind, libtmux::FailureKind::validation);
  EXPECT_NE(server.error().diagnostic.find("no socket path"), std::string::npos)
      << server.error().diagnostic;
}

TEST(ServerFromEnvironment, ReachesTheServerTheValueNames) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();

  const libtmux::test::EnvironmentGuard inside{
      "TMUX", fixture->socket_path().string() + "," +
                  std::to_string(fixture->server_pid()) + ",0"};
  const auto server = Server::from_env();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  bool found = false;
  for (const libtmux::Session& session : *sessions) {
    found = found || session.name() == fixture->session_name();
  }
  EXPECT_TRUE(found) << "reached a server, but not the one $TMUX named";
}

// The case the split exists for. `mkdtemp` never produces a comma, so this
// path cannot arise by accident and would go unnoticed until someone's
// directory had one.
TEST(ServerFromEnvironment, ReadsASocketPathThatContainsACommaItself) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();

  const auto comma_directory = fixture->tmux_tmpdir() / "a,b";
  std::error_code created;
  std::filesystem::create_directory(comma_directory, created);
  ASSERT_FALSE(created) << created.message();

  const auto socket = comma_directory / "socket";
  std::error_code linked;
  std::filesystem::create_symlink(fixture->socket_path(), socket, linked);
  ASSERT_FALSE(linked) << linked.message();

  const libtmux::test::EnvironmentGuard inside{
      "TMUX", socket.string() + "," + std::to_string(fixture->server_pid()) + ",0"};
  const auto server = Server::from_env();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_FALSE(sessions->empty());
}

// A handle that names no socket reaches what a bare `tmux` does, and inside a
// pane that is the server `TMUX` names. It used to look at the default socket
// whatever `TMUX` said, so a pane on another socket drove the wrong server, and
// the handle said it had reached the default one.
namespace {

// `TMUX` as tmux writes it for a pane on this server.
std::string tmux_variable(const libtmux::test::ScopedTmuxServer& pane_server) {
  return pane_server.socket_path().string() + "," +
         std::to_string(pane_server.server_pid()) + ",0";
}

} // namespace

TEST(ServerDefault, InsideTmuxTheServerTmuxNamesIsReachedAndReported) {
  const libtmux::test_support::ScopedUnset no_socket_name{"LIBTMUX_SOCKET"};
  const libtmux::test_support::ScopedUnset no_socket_path{"LIBTMUX_SOCKET_PATH"};
  auto inside = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(inside.has_value()) << inside.error();
  // The default socket under this directory is another server, or none: a
  // handle that ignored `TMUX` would look there.
  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               inside->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard pane{"TMUX", tmux_variable(*inside)};

  const auto server = Server::at_default();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  const auto answering = identify(*server);
  ASSERT_TRUE(answering.has_value());
  EXPECT_EQ(answering->pid, std::to_string(inside->server_pid()))
      << "reached a server other than the one TMUX names";
  const auto same =
      libtmux::test::same_socket_inode(server->socket_path(), inside->socket_path());
  ASSERT_TRUE(same.has_value()) << same.error();
  EXPECT_TRUE(*same) << "the handle reports a socket other than the one it reached";
}

TEST(ServerDefault, AControlConnectionAttachesToTheServerTheCommandsReach) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  const libtmux::test_support::ScopedUnset no_socket_name{"LIBTMUX_SOCKET"};
  const libtmux::test_support::ScopedUnset no_socket_path{"LIBTMUX_SOCKET_PATH"};
  auto inside = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(inside.has_value()) << inside.error();
  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               inside->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard pane{"TMUX", tmux_variable(*inside)};

  const auto server = Server::at_default();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  const auto control = server->control(inside->session_name());
  ASSERT_TRUE(control.has_value()) << control.error().message;

  // A control client drops `TMUX`, so it goes where the handle's socket path
  // says. It is on the server the commands reach only if the two agree.
  std::size_t attached = 0;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
  while (attached == 0U && std::chrono::steady_clock::now() < deadline) {
    const auto clients = server->clients();
    attached = clients.has_value() ? clients->size() : 0U;
    if (attached == 0U) {
      std::this_thread::sleep_for(std::chrono::milliseconds{25});
    }
  }
  EXPECT_EQ(attached, 1U) << "no control client is attached to the server that the "
                             "commands reach";
}

// A path nothing has created. A socket file that a dead server left behind is
// pinned like any existing socket, so a server started through it runs on the
// private alias; that is not covered here.
TEST(ServerDefault, AnAbsentSocketTmuxNamesIsStartedWhereTmuxNamesIt) {
  const libtmux::test_support::ScopedUnset no_socket_name{"LIBTMUX_SOCKET"};
  const libtmux::test_support::ScopedUnset no_socket_path{"LIBTMUX_SOCKET_PATH"};
  auto owner = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(owner.has_value()) << owner.error();
  const auto named = owner->tmux_tmpdir() / "absent.sock";
  const libtmux::test::EnvironmentGuard tmpdir{"TMUX_TMPDIR",
                                               owner->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard pane{"TMUX", named.string() + ",1,0"};

  auto opened = Server::startable_at_default(std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(opened.has_value()) << opened.error().diagnostic;
  OwnServerCleanup cleanup{*opened, owner->tmux_tmpdir()};
  EXPECT_TRUE(std::filesystem::weakly_canonical(std::string{opened->socket_path()}) ==
              std::filesystem::weakly_canonical(named))
      << "the handle describes a socket other than the one TMUX names";

  ASSERT_TRUE(opened->new_session("again").has_value());
  const auto started = cleanup.record();
  ASSERT_TRUE(started.has_value());
  EXPECT_NE(started->pid, std::to_string(owner->server_pid()));
  EXPECT_TRUE(is_under(started->socket, owner->tmux_tmpdir()));
  EXPECT_EQ(std::filesystem::path{started->socket}.filename(), "absent.sock")
      << "the server was not started where TMUX names it";
  cleanup.finish();
  EXPECT_TRUE(owner->is_alive()) << "kill-server reached the owner's server";
}

TEST(ServerDefaults, PathEnvironmentSelectsTheOrdinaryHandle) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH",
                                             fixture->socket_path().string()};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", "invalid/name"};
  const libtmux::test::EnvironmentGuard context{"TMUX", "invalid-context"};

  for (const auto& server :
       {Server::at_default(), Server::startable_at_default(std::nullopt)}) {
    ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
    EXPECT_EQ(server->socket_path(), fixture->socket_path().string());
    const auto sessions = server->sessions();
    ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
    ASSERT_EQ(sessions->size(), 1U);
    EXPECT_EQ(sessions->front().name(), fixture->session_name());
  }
}

TEST(ServerDefaults, NameEnvironmentUsesTheCapturedRoot) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.mode = libtmux::test::SocketMode::Name,
       .socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  ASSERT_TRUE(fixture->socket_name().has_value());
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH", ""};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", *fixture->socket_name()};
  const libtmux::test::EnvironmentGuard context{"TMUX", "invalid-context"};

  auto server = Server::at_default();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  EXPECT_EQ(server->socket_path(), fixture->socket_path().string());
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);
  EXPECT_EQ(sessions->front().name(), fixture->session_name());
}

TEST(ServerDefaults, TmuxContextSelectsTheOrdinaryHandle) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH", ""};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", ""};
  const libtmux::test::EnvironmentGuard context{
      "TMUX", fixture->socket_path().string() + "," +
                  std::to_string(fixture->server_pid()) + ",-1"};

  auto server = Server::at_default();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  EXPECT_EQ(server->socket_path(), fixture->socket_path().string());
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_FALSE(sessions->empty());
}

TEST(ServerDefaults, InvalidSelectedPathDoesNotFallThrough) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH",
                                             std::string(256, 'x')};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", ""};
  const libtmux::test::EnvironmentGuard context{
      "TMUX", fixture->socket_path().string() + ",1,0"};
  const auto server = Server::at_default();
  ASSERT_FALSE(server.has_value());
  EXPECT_EQ(server.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(server.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST(ServerDefaults, ExplicitPathIgnoresInvalidLowerPrecedenceValues) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR", "relative/root"};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH", "relative/socket"};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", "invalid/name"};
  const libtmux::test::EnvironmentGuard context{"TMUX", "invalid-context"};
  const auto server = Server::at_socket_path(fixture->socket_path());
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_EQ(sessions->size(), 1U);
  EXPECT_EQ(sessions->front().name(), fixture->session_name());
}

TEST(ServerDefaults, EmptyEnvironmentSelectorsRetainTheNormalDefaultName) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.mode = libtmux::test::SocketMode::Name,
       .socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH", ""};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", ""};
  const libtmux::test::EnvironmentGuard context{"TMUX", ""};
  const auto server = Server::at_default();
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  EXPECT_EQ(server->socket_path(),
            (fixture->socket_path().parent_path() / "default").string());
  // Only inspect the selected endpoint. This test does not connect to it.
}

TEST(ServerDefaults, DefaultSelectorUsesTheTmuxSocketPrefix) {
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("defaults")});
  ASSERT_TRUE(fixture);
  const libtmux::test::EnvironmentGuard root{"TMUX_TMPDIR",
                                             fixture->tmux_tmpdir().string()};
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH", " "};
  const libtmux::test::EnvironmentGuard name{"LIBTMUX_SOCKET", ""};
  for (const std::string_view suffix : {"", ",pid", ",0,0", ",malformed,metadata"}) {
    SCOPED_TRACE(suffix);
    const libtmux::test::EnvironmentGuard context{
        "TMUX", fixture->socket_path().string() + std::string{suffix}};
    const auto server = Server::at_default();
    ASSERT_TRUE(server) << server.error().diagnostic;
    EXPECT_EQ(server->socket_path(), fixture->socket_path().string());
    EXPECT_TRUE(server->sessions());
  }
}

namespace {

libtmux::ExecutionPolicy
fixture_policy(const libtmux::test::ScopedTmuxServer& fixture) {
  libtmux::ExecutionPolicy policy;
  policy.child_environment = fixture.child_environment();
  libtmux::test::erase_environment(*policy.child_environment, "LIBTMUX_SOCKET_PATH");
  libtmux::test::erase_environment(*policy.child_environment, "LIBTMUX_SOCKET");
  return policy;
}

TEST(ServerDefaults, CapturesEndpointAndChildEnvironmentForBothTransports) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  auto policy = fixture_policy(*fixture);
  const auto wrapper = fixture->tmux_tmpdir() / "tmux";
  {
    std::ofstream script{wrapper};
    script << "#!/bin/sh\n"
              "test \"$CAPTURED_VALUE\" = kept || exit 73\n"
              "test -z \"${ADDED_LATER+x}\" || exit 74\n"
              "test -z \"${TMUX+x}\" || exit 75\n"
              "test -z \"${TMUX_PANE+x}\" || exit 76\n"
              "exec \"$LIBTMUX_REAL_TMUX\" \"$@\"\n";
    ASSERT_TRUE(script.good());
  }
  ASSERT_EQ(::chmod(wrapper.c_str(), 0700), 0);
  libtmux::test::set_environment(*policy.child_environment, "PATH",
                                 fixture->tmux_tmpdir().string());
  libtmux::test::set_environment(*policy.child_environment, "LIBTMUX_SOCKET_PATH",
                                 fixture->socket_path().string());
  libtmux::test::set_environment(*policy.child_environment, "CAPTURED_VALUE", "kept");
  libtmux::test::set_environment(*policy.child_environment, "LIBTMUX_REAL_TMUX",
                                 LIBTMUX_TEST_TMUX_PATH);
  libtmux::test::set_environment(*policy.child_environment, "TMUX",
                                 "malformed-ignored");
  libtmux::test::set_environment(*policy.child_environment, "TMUX_PANE", "%9");
  auto server = Server::at_default({}, policy);
  ASSERT_TRUE(server) << server.error().diagnostic;
  const libtmux::test::EnvironmentGuard changed{"CAPTURED_VALUE", "changed"};
  const libtmux::test::EnvironmentGuard added{"ADDED_LATER", "new"};
  const libtmux::test::EnvironmentGuard path{"PATH", "/no-such-programs"};
  const libtmux::test::EnvironmentGuard selected{"LIBTMUX_SOCKET_PATH", "relative"};
  const libtmux::test::EnvironmentGuard context{"TMUX", "host-context"};
  const libtmux::test::EnvironmentGuard pane{"TMUX_PANE", "%host"};
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions) << sessions.error().diagnostic;
  const auto version = server->tmux_version();
  ASSERT_TRUE(version) << version.error().diagnostic;
  auto connection = server->control(fixture->session_name());
  if (*version < libtmux::Version{.major = 3, .minor = 7}) {
    EXPECT_FALSE(connection);
  } else {
    ASSERT_TRUE(connection) << connection.error().message;
  }
  EXPECT_EQ(std::string{std::getenv("CAPTURED_VALUE")}, "changed");
  EXPECT_EQ(std::string{std::getenv("TMUX")}, "host-context");
  EXPECT_EQ(std::string{std::getenv("TMUX_PANE")}, "%host");
}

TEST(ServerDefaults, AbsentEnvironmentResolvesTheDefaultWithoutRunningAClient) {
  libtmux::ExecutionPolicy policy;
  policy.tmux_binary = "/must-not-launch";
  policy.child_environment = std::vector<std::string>{};
  const auto server = Server::at_default({}, policy);
  ASSERT_TRUE(server) << server.error().diagnostic;
  const auto directory =
      std::filesystem::canonical("/tmp") / ("tmux-" + std::to_string(::getuid()));
  EXPECT_EQ(server->socket_path(), (directory / "default").string());
}

TEST(ServerDefaults, HostSnapshotIsCapturedBeforeTheFirstCommand) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  const libtmux::test::EnvironmentGuard path{"LIBTMUX_SOCKET_PATH",
                                             fixture->socket_path().string()};
  const libtmux::test::EnvironmentGuard binary{
      "PATH", std::filesystem::path{LIBTMUX_TEST_TMUX_PATH}.parent_path().string()};
  const auto server = Server::at_default();
  ASSERT_TRUE(server) << server.error().diagnostic;
  const libtmux::test::EnvironmentGuard changed{"PATH", "/missing"};
  const libtmux::test::EnvironmentGuard redirected{"LIBTMUX_SOCKET_PATH", "relative"};
  const auto sessions = server->sessions();
  ASSERT_TRUE(sessions) << sessions.error().diagnostic;
  EXPECT_EQ(sessions->front().name(), fixture->session_name());
}

TEST(ServerFromEnvironment, ContextPreservesCommasAndWhitespaceInPaths) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  auto policy = fixture_policy(*fixture);
  const auto path = fixture->tmux_tmpdir() / " comma,path ";
  std::filesystem::create_hard_link(fixture->socket_path(), path);
  for (const auto suffix : {",0001,0", ",1,$0", ",1,-1"}) {
    libtmux::test::set_environment(*policy.child_environment, "TMUX",
                                   path.string() + suffix);
    const auto server = Server::from_env({}, policy);
    ASSERT_TRUE(server) << server.error().diagnostic;
    EXPECT_EQ(server->socket_path(), path.string());
    EXPECT_TRUE(server->sessions());
  }
}

TEST(ServerDefaults, SelectedNamesAndPathsAreValidated) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  const auto policy = fixture_policy(*fixture);
  for (const std::string& name : {std::string{}, std::string{"."}, std::string{".."},
                                  std::string{"a/b"}, std::string{"a\0b", 3}}) {
    const auto server = Server::at_socket_name(name, {}, policy);
    ASSERT_FALSE(server) << name;
    EXPECT_EQ(server.error().kind, libtmux::FailureKind::validation);
  }
  for (const std::string& path : {std::string{}, std::string{"/a\0b", 4}}) {
    const auto server = Server::at_socket_path(path, {}, policy);
    ASSERT_FALSE(server);
    EXPECT_EQ(server.error().kind, libtmux::FailureKind::validation);
  }
  auto invalid = policy;
  libtmux::test::set_environment(*invalid.child_environment, "LIBTMUX_SOCKET", "..");
  libtmux::test::set_environment(*invalid.child_environment, "TMUX",
                                 fixture->socket_path().string() + ",1,0");
  EXPECT_FALSE(Server::at_default({}, invalid));
  EXPECT_TRUE(Server::at_socket_name("valid", {}, invalid));
}

TEST(ServerDefaults, FreshNamedRootIsFrozenAndPreparedWithPrivatePermissions) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  auto policy = fixture_policy(*fixture);
  const auto wrapper = fixture->tmux_tmpdir() / "launch";
  const auto trace = fixture->tmux_tmpdir() / "launch-arguments";
  {
    std::ofstream script{wrapper};
    script << "#!/bin/sh\n"
              "if test ! -e \"$LAUNCH_TRACE\"; then\n"
              "printf '%s\\n' \"$@\" > \"$LAUNCH_TRACE\"\n"
              "fi\nexec \"$LIBTMUX_REAL_TMUX\" \"$@\"\n";
    ASSERT_TRUE(script.good());
  }
  ASSERT_EQ(::chmod(wrapper.c_str(), 0700), 0);
  policy.tmux_binary = wrapper;
  libtmux::test::set_environment(*policy.child_environment, "LAUNCH_TRACE",
                                 trace.string());
  libtmux::test::set_environment(*policy.child_environment, "LIBTMUX_REAL_TMUX",
                                 LIBTMUX_TEST_TMUX_PATH);
  const auto root = fixture->tmux_tmpdir() / "fresh";
  ASSERT_TRUE(std::filesystem::create_directory(root));
  libtmux::test::set_environment(*policy.child_environment, "TMUX_TMPDIR",
                                 root.string());
  libtmux::test::set_environment(*policy.child_environment, "LIBTMUX_SOCKET", "frozen");
  auto server =
      Server::startable_at_default(std::filesystem::path{"/dev/null"}, {}, policy);
  ASSERT_TRUE(server) << server.error().diagnostic;
  ServerCleanup cleanup{*server};
  const libtmux::test::EnvironmentGuard changed{"TMUX_TMPDIR", "/does-not-exist"};
  const auto created = server->new_session("owned");
  ASSERT_TRUE(created) << created.error().diagnostic;
  const auto directory = root / ("tmux-" + std::to_string(::getuid()));
  struct stat metadata {};
  ASSERT_EQ(::lstat(directory.c_str(), &metadata), 0);
  EXPECT_EQ(metadata.st_mode & 0777, 0700);
  EXPECT_EQ(server->socket_path(), (directory / "frozen").string());
  EXPECT_TRUE(std::filesystem::exists(directory / "frozen"));
  std::ifstream recorded{trace};
  std::vector<std::string> arguments;
  for (std::string argument; std::getline(recorded, argument);) {
    arguments.push_back(std::move(argument));
  }
  const auto flag = std::ranges::find(arguments, "-L");
  ASSERT_NE(flag, arguments.end());
  ASSERT_NE(std::next(flag), arguments.end());
  EXPECT_EQ(*std::next(flag), "frozen");
  EXPECT_EQ(std::ranges::find(arguments, "-S"), arguments.end());
  EXPECT_TRUE(server->kill());
}

TEST(ServerDefaults, RemovedCapturedNamedRootCannotLaunchAtFallback) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  auto policy = fixture_policy(*fixture);
  const auto root = fixture->tmux_tmpdir() / "removed";
  ASSERT_TRUE(std::filesystem::create_directory(root));
  libtmux::test::set_environment(*policy.child_environment, "TMUX_TMPDIR",
                                 root.string());
  policy.tmux_binary = "/must-not-launch";
  const auto server =
      Server::startable_at_socket_name("never", std::nullopt, {}, policy);
  ASSERT_TRUE(server) << server.error().diagnostic;
  ASSERT_TRUE(std::filesystem::remove(root));
  const auto failed = server->new_session("never");
  ASSERT_FALSE(failed);
  EXPECT_EQ(failed.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(failed.error().delivery, libtmux::DeliveryStatus::not_started);
  EXPECT_FALSE(std::filesystem::exists(root));
}

TEST(ServerDefaults, NamedDirectoryChecksAllowGroupsAndRejectSymlinksAndOthers) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  for (const auto mode : {0700, 0770, 0707}) {
    auto policy = fixture_policy(*fixture);
    const auto root = fixture->tmux_tmpdir() / std::to_string(mode);
    const auto directory = root / ("tmux-" + std::to_string(::getuid()));
    ASSERT_TRUE(std::filesystem::create_directories(directory));
    ASSERT_EQ(::chmod(directory.c_str(), static_cast<mode_t>(mode)), 0);
    libtmux::test::set_environment(*policy.child_environment, "TMUX_TMPDIR",
                                   root.string());
    const auto server = Server::startable_at_socket_name(
        "owned", std::filesystem::path{"/dev/null"}, {}, policy);
    if (mode == 0707) {
      ASSERT_FALSE(server);
      EXPECT_EQ(server.error().delivery, libtmux::DeliveryStatus::not_started);
      continue;
    }
    ASSERT_TRUE(server) << server.error().diagnostic;
    ServerCleanup cleanup{*server};
    const auto created = server->new_session("owned");
    ASSERT_TRUE(created) << created.error().diagnostic;
    EXPECT_TRUE(server->kill());
  }
  const auto root = fixture->tmux_tmpdir() / "linked";
  ASSERT_TRUE(std::filesystem::create_directory(root));
  const auto directory = root / ("tmux-" + std::to_string(::getuid()));
  std::filesystem::create_directory_symlink(fixture->tmux_tmpdir(), directory);
  auto policy = fixture_policy(*fixture);
  libtmux::test::set_environment(*policy.child_environment, "TMUX_TMPDIR",
                                 root.string());
  const auto server =
      Server::startable_at_socket_name("refused", std::nullopt, {}, policy);
  ASSERT_FALSE(server);
  EXPECT_EQ(server.error().delivery, libtmux::DeliveryStatus::not_started);
}

TEST(ServerDefaults, ExplicitPathsDoNotCreateParentsOrEraseMissingComponents) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture) << fixture.error();
  const auto selected = fixture->tmux_tmpdir() / "missing" / ".." / "uncreated.sock";
  const auto server =
      Server::startable_at_socket_path(selected, std::filesystem::path{"/dev/null"});
  ASSERT_TRUE(server) << server.error().diagnostic;
  EXPECT_EQ(server->socket_path(),
            std::filesystem::weakly_canonical(selected).string());
  const auto created = server->new_session("never");
  EXPECT_FALSE(created);
  EXPECT_FALSE(std::filesystem::exists(fixture->tmux_tmpdir() / "uncreated.sock"));
  EXPECT_FALSE(std::filesystem::exists(fixture->tmux_tmpdir() / "missing"));
}

TEST(ServerDefaults, EnvironmentGuardRestoresAbsentPriorAndRepeatedValuesOnException) {
  constexpr auto key = "LIBTMUX_CXX_GUARD_RESTORE_TEST";
  ASSERT_EQ(std::getenv(key), nullptr);
  {
    const libtmux::test::EnvironmentGuard first{key, "prior"};
    try {
      const libtmux::test::EnvironmentGuard second{key, "changed"};
      const libtmux::test::EnvironmentGuard third{key, "last"};
      ASSERT_EQ(std::string{std::getenv(key)}, "last");
      throw std::runtime_error{"body failure"};
    } catch (const std::runtime_error&) {
      EXPECT_EQ(std::string{std::getenv(key)}, "prior");
    }
  }
  EXPECT_EQ(std::getenv(key), nullptr);
}

} // namespace
