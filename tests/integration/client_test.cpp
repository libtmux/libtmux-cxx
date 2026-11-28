// Clients, which are the one part of tmux this library cannot become.
//
// A tmux client needs a terminal, and every command here talks to tmux over
// pipes. So the library observes and commands clients rather than being one,
// and hands back the command line for a caller that does own a terminal.
//
// A control-mode connection is a client without a terminal, which is what
// makes these testable at all.

#include <cerrno>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <sys/stat.h>

#include <gtest/gtest.h>

#include "libtmux/control.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::Client;
using libtmux::Server;
using libtmux::Session;

bool same_inode(const std::filesystem::path& left, const std::filesystem::path& right,
                std::error_code& error) {
  struct stat left_metadata {};
  if (::lstat(left.c_str(), &left_metadata) != 0) {
    error = {errno, std::generic_category()};
    return false;
  }
  struct stat right_metadata {};
  if (::lstat(right.c_str(), &right_metadata) != 0) {
    error = {errno, std::generic_category()};
    return false;
  }
  error.clear();
  return left_metadata.st_dev == right_metadata.st_dev &&
         left_metadata.st_ino == right_metadata.st_ino;
}

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

// A control-mode client attaches without a terminal, but tmux registers it a
// moment after the connection returns.
std::vector<Client> clients_once_attached(const Server& server) {
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    auto clients = server.clients();
    EXPECT_TRUE(clients.has_value());
    if (!clients->empty()) {
      return *std::move(clients);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  return {};
}

TEST(Client, AControlConnectionIsAClientTheServerReports) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");

  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto listed_before = server.clients();
  ASSERT_TRUE(listed_before.has_value()) << listed_before.error().diagnostic;
  EXPECT_TRUE(listed_before->empty());

  const auto control = server.control(fixture->session_name());
  ASSERT_TRUE(control.has_value()) << control.error().message;

  const std::vector<Client> clients = clients_once_attached(server);
  ASSERT_EQ(clients.size(), 1U);
  const Client& client = clients.front();
  EXPECT_TRUE(client.control_mode());
  EXPECT_FALSE(client.name().empty());
  EXPECT_EQ(client.session_name(), fixture->session_name());

  const auto attached = client.session();
  ASSERT_TRUE(attached.has_value()) << attached.error().diagnostic;
  EXPECT_EQ(attached->name(), fixture->session_name());
}

TEST(Client, AClientIsPointedAtAnotherSessionAndThenSentAway) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto elsewhere = server.new_session("elsewhere");
  ASSERT_TRUE(elsewhere.has_value()) << elsewhere.error().diagnostic;

  const auto control = server.control(fixture->session_name());
  ASSERT_TRUE(control.has_value()) << control.error().message;
  const std::vector<Client> clients = clients_once_attached(server);
  ASSERT_EQ(clients.size(), 1U);

  EXPECT_GT(clients.front().pid(), 0);
  EXPECT_FALSE(clients.front().flags().empty());
  const auto initial = server.session(fixture->session_name());
  ASSERT_TRUE(initial.has_value());
  const auto initial_pane = initial->active_pane();
  ASSERT_TRUE(initial_pane.has_value());
  EXPECT_EQ(clients.front().active_pane_id(), initial_pane->id());
  EXPECT_EQ(clients.front().window_id(), initial_pane->window_id());
  ASSERT_TRUE(clients.front().switch_to(*elsewhere).has_value());
  const auto moved = server.clients();
  ASSERT_TRUE(moved.has_value()) << moved.error().diagnostic;
  ASSERT_EQ(moved->size(), 1U);
  EXPECT_EQ(moved->front().session_name(), "elsewhere");
  EXPECT_EQ(moved->front().pid(), clients.front().pid());
  EXPECT_EQ(moved->front().created(), clients.front().created());
  const auto moved_pane = elsewhere->active_pane();
  ASSERT_TRUE(moved_pane.has_value());
  EXPECT_EQ(moved->front().active_pane_id(), moved_pane->id());
  EXPECT_EQ(moved->front().window_id(), moved_pane->window_id());

  ASSERT_TRUE(moved->front().detach().has_value());
  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    const auto remaining = server.clients();
    ASSERT_TRUE(remaining.has_value()) << remaining.error().diagnostic;
    if (remaining->empty()) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  const auto remaining = server.clients();
  ASSERT_TRUE(remaining.has_value()) << remaining.error().diagnostic;
  EXPECT_TRUE(remaining->empty());
  // The session outlives the client that was looking at it.
  EXPECT_TRUE(server.is_alive());
}

TEST(Client, ASessionSendsEveryClientAway) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto control = server.control(fixture->session_name());
  ASSERT_TRUE(control.has_value()) << control.error().message;
  ASSERT_EQ(clients_once_attached(server).size(), 1U);

  auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  ASSERT_TRUE(sessions->front().detach_clients().has_value());

  for (const auto give_up =
           std::chrono::steady_clock::now() + libtmux::test::kHangGuard;
       std::chrono::steady_clock::now() < give_up;) {
    const auto remaining = server.clients();
    ASSERT_TRUE(remaining.has_value()) << remaining.error().diagnostic;
    if (remaining->empty()) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  const auto remaining = server.clients();
  ASSERT_TRUE(remaining.has_value()) << remaining.error().diagnostic;
  EXPECT_TRUE(remaining->empty());
}

TEST(Client, AttachingIsACommandLineRatherThanACall) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  const auto attach = sessions->front().attach_command();
  ASSERT_TRUE(attach.has_value()) << attach.error().diagnostic;
  const std::vector<std::string>& command = attach->argv();

  // Everything needed to reach this exact server, in exec order.
  ASSERT_GE(command.size(), 5U);
  EXPECT_EQ(command.front(), "tmux");
  EXPECT_EQ(command[1], "-S");
  std::error_code compared;
  EXPECT_TRUE(same_inode(command[2], fixture->socket_path(), compared));
  EXPECT_FALSE(compared) << compared.message();
  EXPECT_NE(command[2], fixture->socket_path().string())
      << "attach must use the incarnation-pinned alias";
  std::error_code inspected;
  const auto permissions =
      std::filesystem::status(std::filesystem::path{command[2]}.parent_path(),
                              inspected)
          .permissions();
  EXPECT_FALSE(inspected) << inspected.message();
  constexpr auto exposed =
      std::filesystem::perms::group_all | std::filesystem::perms::others_all;
  EXPECT_EQ(permissions & exposed, std::filesystem::perms::none);
  EXPECT_EQ(command[command.size() - 4], "-N")
      << "a handoff must not start a server in place of the one it was prepared for";
  EXPECT_EQ(command[command.size() - 3], "attach-session");
  EXPECT_EQ(command[command.size() - 2], "-t");
  EXPECT_EQ(command.back(), sessions->front().id().value());

  // Running it through the library is exactly what does not work, and it says
  // so rather than hanging.
  const auto refused = server.run({"attach-session", "-t", command.back()});
  ASSERT_FALSE(refused.has_value());
  EXPECT_NE(refused.error().diagnostic.find("terminal"), std::string::npos);
}

TEST(Client, AttachCommandOwnsItsPinnedRoute) {
  LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();

  std::optional<libtmux::AttachCommand> attach;
  std::optional<libtmux::AttachCommand> copy;
  std::filesystem::path alias;
  std::filesystem::path alias_directory;
  {
    const Server server = connect(*fixture);
    const auto sessions = server.sessions();
    ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
    auto prepared = sessions->front().attach_command();
    ASSERT_TRUE(prepared.has_value()) << prepared.error().diagnostic;
    copy.emplace(*prepared);
    attach.emplace(std::move(*prepared));
    EXPECT_TRUE(prepared->argv().empty());
    alias = attach->argv()[2];
    alias_directory = alias.parent_path();
  }

  ASSERT_TRUE(std::filesystem::exists(alias));
  const std::vector<std::string>& command = attach->argv();
  ASSERT_GE(command.size(), 5U);
  {
    const auto through_alias =
        libtmux::Connection::connect({.tmux_binary = command.front(),
                                      .socket_path = command[2],
                                      .session_name = command.back()});
    ASSERT_TRUE(through_alias.has_value()) << through_alias.error().message;
  }

  attach.reset();
  EXPECT_TRUE(std::filesystem::exists(alias));
  copy.reset();
  EXPECT_FALSE(std::filesystem::exists(alias));
  EXPECT_FALSE(std::filesystem::exists(alias_directory));
}

} // namespace
