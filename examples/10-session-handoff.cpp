#include <format>
#include <iostream>
#include <string>
#include <string_view>

#include <libtmux/libtmux.hpp>
#include <libtmux/testing/scoped_server.hpp>

namespace {

using libtmux::Server;
using libtmux::test::ScopedTmuxServer;
using libtmux::test::SocketNamespace;

constexpr std::string_view marker_name = "@build_handoff";

struct Handoff {
  std::string id;
  std::string token;
};

libtmux::expected<libtmux::Session, std::string> resume(const Server& server,
                                                        const Handoff& handoff) {
  const auto session = server.session(handoff.id);
  if (!session) {
    return libtmux::unexpected(libtmux::to_string(session.error()));
  }
  const auto marker = session->option(marker_name);
  if (!marker) {
    return libtmux::unexpected(libtmux::to_string(marker.error()));
  }
  if (marker->inherited || marker->value != handoff.token) {
    return libtmux::unexpected(std::string{"no matching local handoff token"});
  }
  return *session;
}

int fail(std::string_view message) {
  std::cerr << message << '\n';
  return 1;
}

int fail(const libtmux::CommandFailure& failure) {
  return fail(libtmux::to_string(failure));
}

int check_other_server(const Handoff& handoff, std::string_view name);

int run(const Server& server) {
  if (const auto workshop =
          server.new_session({.name = "workshop", .shell_command = "exec cat"});
      !workshop) {
    return fail(workshop.error());
  }
  const auto selected = server.session("=work:");
  if (!selected) {
    return fail(selected.error());
  }
  if (selected->name() != "work") {
    return fail("exact lookup did not select work");
  }

  // SessionId borrows from the snapshot. Copy its spelling for the handoff.
  const Handoff handoff{std::string{selected->id().value()}, "run-42"};
  if (const auto marked = selected->set_option(marker_name, handoff.token); !marked) {
    return fail(marked.error());
  }
  if (const auto renamed = selected->rename("build"); !renamed) {
    return fail(renamed.error());
  }
  const auto old_name = server.session("=work:");
  if (old_name || old_name.error().kind != libtmux::FailureKind::missing) {
    return fail("exact lookup of the old name must be missing");
  }

  const auto current = resume(server, handoff);
  if (!current) {
    return fail(current.error());
  }
  if (selected->name() != "work" || current->name() != "build") {
    return fail("the old snapshot and the new lookup must show different names");
  }
  if (const int status = check_other_server(handoff, current->name()); status != 0) {
    return status;
  }
  std::cout << std::format("work became build on {}; a second {} was refused\n",
                           handoff.id, handoff.id);
  return 0;
}

int check_other_server(const Handoff& handoff, std::string_view name) {
  const auto other = ScopedTmuxServer::start(
      {.session_name = std::string{name},
       .socket_namespace = SocketNamespace::consumer("handoff")});
  if (!other) {
    return fail(other.error());
  }
  const auto second = Server::at_socket_path(other->socket_path());
  if (!second) {
    return fail(second.error());
  }
  const auto collision = second->session(handoff.id);
  if (!collision || collision->name() != name) {
    return fail("the other server must have the same session ID and name");
  }
  if (resume(*second, handoff)) {
    return fail("accepted a session with a missing handoff token");
  }

  if (const auto inherited = second->set_global_option(marker_name, handoff.token);
      !inherited) {
    return fail(inherited.error());
  }
  if (resume(*second, handoff)) {
    return fail("accepted an inherited handoff token");
  }

  if (const auto wrong = collision->set_option(marker_name, "run-43"); !wrong) {
    return fail(wrong.error());
  }
  if (resume(*second, handoff)) {
    return fail("accepted a session with a different handoff token");
  }
  return 0;
}

} // namespace

int main() {
  const auto original = ScopedTmuxServer::start(
      {.session_name = "work",
       .socket_namespace = SocketNamespace::consumer("handoff")});
  if (!original) {
    return fail(original.error());
  }
  const auto server = Server::at_socket_path(original->socket_path());
  if (!server) {
    return fail(server.error());
  }
  return run(*server);
}
