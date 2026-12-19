#include "libtmux/entities.hpp"
#include "entities_internal.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <ostream>

#include "libtmux/format.hpp"
#include "libtmux/keys.hpp"
#include "libtmux/options.hpp"
#include "libtmux/server.hpp"

#include "acquire.hpp"
#include "psmux.hpp"
#include "support_capabilities.hpp"

LIBTMUX_NAMESPACE_BEGIN

// Out of line, and instantiated for the three ids only: printing needs the
// whole of `<ostream>`, and the header that declares these is included by
// nearly everything.
template <typename Kind>
std::ostream& operator<<(std::ostream& stream, const EntityId<Kind>& id) {
  return stream << id.value();
}

template std::ostream& operator<< <SessionIdKind>(std::ostream&, const SessionId&);
template std::ostream& operator<< <WindowIdKind>(std::ostream&, const WindowId&);
template std::ostream& operator<< <PaneIdKind>(std::ostream&, const PaneId&);

AttachCommand::AttachCommand(std::shared_ptr<const State> state) noexcept
    : state_{std::move(state)} {}
AttachCommand::AttachCommand(const AttachCommand&) noexcept = default;
AttachCommand::AttachCommand(AttachCommand&&) noexcept = default;
AttachCommand& AttachCommand::operator=(const AttachCommand&) noexcept = default;
AttachCommand& AttachCommand::operator=(AttachCommand&&) noexcept = default;
AttachCommand::~AttachCommand() = default;

const std::vector<std::string>& AttachCommand::argv() const& noexcept {
  static const std::vector<std::string> empty;
  return state_ == nullptr ? empty : state_->argv;
}

expected<std::string, CommandFailure>
detail::Row::run(const CommandRequest& command,
                 std::optional<std::size_t> output_limit) const {
  if (backend() == nullptr) {
    return unexpected(detail::disconnected());
  }
  // Every typed method arrives here, and every one of them used to pass no
  // deadline at all: `window.rename(...)` against a tmux that stopped
  // answering held the calling thread for the life of the process.
  const ExecutionPolicy& policy = backend()->policy();
#if defined(_WIN32)
  const std::size_t session_id = snapshot_->index_of("session_id");
  const std::size_t session_name = snapshot_->index_of("session_name");
  if (session_id < snapshot_->rows()[row_].size()) {
    if (snapshot_->rows()[row_][session_id].empty()) {
      return unexpected(
          CommandFailure{.kind = FailureKind::validation,
                         .delivery = DeliveryStatus::not_started,
                         .exit_code = 0,
                         .diagnostic = "psmux entity has no stable session id"});
    }
    const std::string_view name = session_name < snapshot_->rows()[row_].size()
                                      ? snapshot_->rows()[row_][session_name]
                                      : std::string_view{};
    return backend()->run_in_session(
        command, snapshot_->rows()[row_][session_id], name, policy.timeout,
        output_limit.has_value() ? output_limit : policy.output_limit);
  }
#endif
  return backend()->run(command, policy.timeout,
                        output_limit.has_value() ? output_limit : policy.output_limit);
}

using detail::entities::crossed_servers;
using detail::entities::effect;
using detail::entities::from_different_servers;
using detail::entities::session_target;

std::optional<CommandFailure> detail::Row::refused(ServerFeature feature,
                                                   std::string_view why) const {
  const auto& executor = backend();
  if (executor == nullptr || !executor->capabilities().refuses(feature)) {
    return std::nullopt;
  }
  return CommandFailure{.kind = FailureKind::unsupported,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = std::string{why}};
}

std::string_view detail::Row::connection_identity() const& noexcept {
  const auto& connection = backend();
  return connection == nullptr ? std::string_view{} : connection->identity();
}

bool detail::Row::same_connection(const Row& other) const noexcept {
  return detail::same_server(backend().get(), other.backend().get());
}

bool detail::Row::ids_scoped_by_session() const noexcept {
  const auto& connection = backend();
  return connection != nullptr &&
         connection->capabilities().implementation == ServerImplementation::psmux;
}

expected<Server, CommandFailure> detail::Row::server() const {
  if (backend() == nullptr) {
    return unexpected(detail::disconnected());
  }
  return detail::server_over(backend());
}

// --- Buffer & Client -----------------------------------------------------

expected<std::string, CommandFailure> Buffer::contents() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux buffers are separate in each session")) {
    return unexpected(std::move(*refusal));
  }
  return run({"show-buffer", "-b", std::string{name()}});
}

expected<void, CommandFailure> Buffer::remove() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux buffers are separate in each session")) {
    return unexpected(std::move(*refusal));
  }
  // Before 3.4 a missing explicit name makes delete-buffer act on the top
  // buffer, which may be somebody else's, and checking first is not atomic.
  if (backend() != nullptr) {
    const auto& named = support::capabilities::capability(
        support::capabilities::CapabilityId::buffer_delete_named);
    if (auto early =
            detail::refuse_before(*backend(), named.since.version,
                                  "deleting a named buffer", named.since.text)) {
      return unexpected(std::move(*early));
    }
  }
  return effect(run({"delete-buffer", "-b", std::string{name()}}));
}

expected<Session, CommandFailure> Client::session() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux client handles are not session-routed")) {
    return unexpected(std::move(*refusal));
  }
  // A client is targeted by name with -c, and the session it is looking at is
  // the one a format query in its context reports.
  return detail::one_entity<Session>(
      backend(), {"display-message", "-p", "-c", std::string{name()}},
      detail::FormatArgument::message, name());
}

expected<void, CommandFailure> Client::switch_to(const Session& session) const {
  if (from_different_servers(*this, session)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux client handles are not session-routed")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run({"switch-client", "-c", std::string{name()}, "-t", session_target(session)}));
}

expected<void, CommandFailure> Client::detach() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux client handles are not session-routed")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"detach-client", "-t", std::string{name()}}));
}

expected<void, CommandFailure> Client::refresh() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux client handles are not session-routed")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"refresh-client", "-t", std::string{name()}}));
}

// --- Printing and hashing --------------------------------------------------

// One renderer per entity, so the streamed and the returned text cannot drift.
std::string to_string(const Session& session) {
  std::string text{"Session("};
  text += session.id().str();
  text += ' ';
  text += session.name();
  text += ')';
  return text;
}

std::string to_string(const Window& window) {
  std::string text{"Window("};
  text += window.id().str();
  text += ' ';
  text += std::to_string(window.index());
  text += ':';
  text += window.name();
  text += ')';
  return text;
}

std::string to_string(const Pane& pane) {
  std::string text{"Pane("};
  text += pane.id().str();
  text += ' ';
  text += pane.command();
  text += ')';
  return text;
}

std::string to_string(const Client& client) {
  std::string text{"Client("};
  text += client.name();
  text += ' ';
  text += client.session_name();
  text += ')';
  return text;
}

std::ostream& operator<<(std::ostream& stream, const Session& session) {
  return stream << to_string(session);
}

std::ostream& operator<<(std::ostream& stream, const Window& window) {
  return stream << to_string(window);
}

std::ostream& operator<<(std::ostream& stream, const Pane& pane) {
  return stream << to_string(pane);
}

std::ostream& operator<<(std::ostream& stream, const Client& client) {
  return stream << to_string(client);
}

LIBTMUX_NAMESPACE_END

namespace {

std::size_t hash_mix(std::size_t left, std::size_t right) noexcept {
  return left ^ (right + 0x9e3779b9U + (left << 6U) + (left >> 2U));
}

// Hash the identity fields equality compares, in their comparison order.
template <typename Entity>
std::size_t hash_identity(std::string_view connection,
                          std::string_view identity) noexcept {
  const std::size_t left = std::hash<std::string_view>{}(connection);
  const std::size_t right = std::hash<std::string_view>{}(identity);
  // The mix libstdc++ and libc++ both use for pairs.
  return hash_mix(left, right);
}

} // namespace

std::size_t
std::hash<libtmux::Session>::operator()(const libtmux::Session& value) const noexcept {
  return hash_identity<libtmux::Session>(
      value.connection_identity(),
      libtmux::detail::EntityFieldAccess::read(value, libtmux::Session::Field::id));
}

std::size_t
std::hash<libtmux::Window>::operator()(const libtmux::Window& value) const noexcept {
#if defined(_WIN32)
  return hash_mix(
      hash_identity<libtmux::Window>(value.connection_identity(),
                                     libtmux::detail::EntityFieldAccess::read(
                                         value, libtmux::Window::Field::session_id)),
      std::hash<std::string_view>{}(
          libtmux::detail::EntityFieldAccess::read(value, libtmux::Window::Field::id)));
#else
  return hash_identity<libtmux::Window>(
      value.connection_identity(),
      libtmux::detail::EntityFieldAccess::read(value, libtmux::Window::Field::id));
#endif
}

std::size_t
std::hash<libtmux::Pane>::operator()(const libtmux::Pane& value) const noexcept {
#if defined(_WIN32)
  return hash_mix(
      hash_identity<libtmux::Pane>(value.connection_identity(),
                                   libtmux::detail::EntityFieldAccess::read(
                                       value, libtmux::Pane::Field::session_id)),
      std::hash<std::string_view>{}(
          libtmux::detail::EntityFieldAccess::read(value, libtmux::Pane::Field::id)));
#else
  return hash_identity<libtmux::Pane>(
      value.connection_identity(),
      libtmux::detail::EntityFieldAccess::read(value, libtmux::Pane::Field::id));
#endif
}

std::size_t
std::hash<libtmux::Client>::operator()(const libtmux::Client& value) const noexcept {
  return hash_identity<libtmux::Client>(value.connection_identity(), value.name());
}
