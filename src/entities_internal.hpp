#pragma once

#include "acquire.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/options.hpp"
#include "psmux.hpp"
#include "support_capabilities.hpp"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

struct AttachCommand::State {
  State(std::vector<std::string> command,
        std::shared_ptr<const detail::SocketAlias> route_lifetime)
      : argv(std::move(command)), route(std::move(route_lifetime)) {}

  std::vector<std::string> argv;
  std::shared_ptr<const detail::SocketAlias> route;
};

namespace detail::entities {

// tmux numbers ids per server, so `$0`, `@0`, and `%0` exist on unrelated
// sockets; running a cross-server command reports success against the wrong
// object, and nothing downstream can detect it. Unidentified recording values
// are not on a different server and fall through to `run`.
template <typename Left, typename Right>
[[nodiscard]] inline bool from_different_servers(const Left& left,
                                                 const Right& right) noexcept {
  const std::string_view mine = left.connection_identity();
  const std::string_view theirs = right.connection_identity();
  return !mine.empty() && !theirs.empty() && mine != theirs;
}

[[nodiscard]] inline CommandFailure crossed_servers() {
  return CommandFailure{.kind = FailureKind::validation,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic =
                            "the two values name objects on different tmux servers"};
}

[[nodiscard]] inline expected<void, CommandFailure>
effect(expected<std::string, CommandFailure> reply) {
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  return {};
}

[[nodiscard]] inline CommandFailure rejected(std::string diagnostic) {
  return CommandFailure{.kind = FailureKind::validation,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = std::move(diagnostic)};
}

#if defined(_WIN32)
[[nodiscard]] inline CommandFailure unsupported(std::string diagnostic) {
  return CommandFailure{.kind = FailureKind::unsupported,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = std::move(diagnostic)};
}
#endif

[[nodiscard]] inline expected<std::vector<OptionEntry>, CommandFailure>
listed(expected<std::string, CommandFailure> reply) {
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  return parse_options(*reply);
}

// tmux answers a known unset option with an empty listing and exit 0, whereas
// an unknown name is refused.
[[nodiscard]] inline expected<OptionEntry, CommandFailure>
named(expected<std::string, CommandFailure> reply, std::string_view name) {
  auto entries = listed(std::move(reply));
  if (!entries.has_value()) {
    return unexpected(entries.error());
  }
  if (entries->empty()) {
    return unexpected(
        CommandFailure{.kind = FailureKind::missing,
                       .delivery = DeliveryStatus::replied,
                       .exit_code = 0,
                       .diagnostic = "no value set for option " + std::string{name}});
  }
  OptionEntry entry = std::move(entries->front());
  // A user option ending in `*` prints identically to the inheritance marker.
  if (entry.inherited && entry.name != name && entry.name + "*" == name) {
    entry.name = std::string{name};
    entry.inherited = false;
  }
  return entry;
}

[[nodiscard]] inline std::vector<std::string>
scoped(std::string_view verb, std::string_view scope, std::string_view target,
       std::initializer_list<std::string_view> rest) {
  std::vector<std::string> command{std::string{verb}};
  if (!scope.empty()) {
    command.emplace_back(scope);
  }
  command.emplace_back("-t");
  command.emplace_back(target);
  for (const std::string_view argument : rest) {
    command.emplace_back(argument);
  }
  return command;
}

[[nodiscard]] inline std::string session_target(const Session& session) {
#if defined(_WIN32)
  static_cast<void>(session);
  return ":";
#else
  return session.id().str();
#endif
}

[[nodiscard]] inline std::string window_command_target(const Window& window) {
#if defined(_WIN32)
  return window.id().str();
#else
  auto result = window.checked_target();
  return result.has_value() ? *std::move(result) : std::string{};
#endif
}

[[nodiscard]] inline detail::SessionRoute session_route(const Session& session) {
  return {.id = detail::EntityFieldAccess::read(session, Session::Field::id),
          .name = session.name()};
}

[[nodiscard]] inline detail::SessionRoute session_route(const Window& window) {
  return {.id = detail::EntityFieldAccess::read(window, Window::Field::session_id),
          .name = window.session_name()};
}

[[nodiscard]] inline detail::SessionRoute session_route(const Pane& pane) {
  return {.id = detail::EntityFieldAccess::read(pane, Pane::Field::session_id),
          .name = pane.session_name()};
}

// Each selects then reads the active object; promote a pre-dispatch read
// failure so callers do not blindly retry the completed mutation.
[[nodiscard]] inline CommandFailure after_selection_failure(CommandFailure failure,
                                                            std::string_view action) {
  if (failure.delivery == DeliveryStatus::not_started) {
    failure.delivery = DeliveryStatus::replied;
  }
  failure.diagnostic = std::string{action} +
                       " changed the selection, but reading it back failed: " +
                       std::move(failure.diagnostic);
  return failure;
}

} // namespace detail::entities
LIBTMUX_NAMESPACE_END
