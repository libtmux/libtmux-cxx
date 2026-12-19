#pragma once

// Turning one tmux command into entities.
//
// Both shapes are here because they fail differently. A listing that matches
// nothing is an empty list; a query about one named object that matches
// nothing is a missing object — and tmux does not distinguish them for us.

#include <array>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "libtmux/command.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/expected.hpp"
#include "libtmux/snapshot.hpp"

#include "backend.hpp"
#include "support_capabilities.hpp"
#include "support_commands.hpp"

LIBTMUX_NAMESPACE_BEGIN
namespace detail {

struct SessionRoute {
  std::string_view id;
  std::string_view name;
};

class SnapshotFactory final {
public:
  [[nodiscard]] static expected<std::shared_ptr<const Snapshot>, CommandFailure>
  take(std::shared_ptr<const Backend> backend, std::span<const std::string_view> fields,
       CommandRequest request, FormatArgument placement = FormatArgument::flag) {
    return Snapshot::take(std::move(backend), fields, std::move(request), placement);
  }

  [[nodiscard]] static expected<std::shared_ptr<const Snapshot>, CommandFailure>
  take_in_session(std::shared_ptr<const Backend> backend,
                  std::span<const std::string_view> fields, CommandRequest request,
                  FormatArgument placement, std::string_view session_id,
                  std::string_view session_name) {
    return Snapshot::take_in_session(std::move(backend), fields, std::move(request),
                                     placement, session_id, session_name);
  }

  [[nodiscard]] static expected<std::shared_ptr<const Snapshot>, CommandFailure>
  take_in_session(std::shared_ptr<const Backend> backend,
                  std::span<const std::string_view> fields, CommandRequest request,
                  FormatArgument placement, std::string_view session_id,
                  std::string_view session_name,
                  std::optional<std::chrono::milliseconds> timeout,
                  std::optional<std::size_t> output_limit) {
    return Snapshot::take_in_session(std::move(backend), fields, std::move(request),
                                     placement, session_id, session_name, timeout,
                                     output_limit);
  }

  [[nodiscard]] static expected<std::shared_ptr<const Snapshot>, CommandFailure>
  from_output(std::shared_ptr<const Backend> backend,
              std::span<const std::string_view> fields, std::string output) {
    return parsed(std::move(backend),
                  std::vector<std::string>{fields.begin(), fields.end()},
                  std::move(output));
  }

private:
  [[nodiscard]] static expected<std::shared_ptr<const Snapshot>, CommandFailure>
  parsed(std::shared_ptr<const Backend> backend, std::vector<std::string> fields,
         std::string output) {
    std::shared_ptr<Snapshot> snapshot{
        new Snapshot{std::move(backend), std::move(fields), std::move(output)}};
    if (!snapshot->parse()) {
      return unexpected(CommandFailure{
          .kind = FailureKind::refused,
          .delivery = DeliveryStatus::replied,
          .exit_code = 0,
          .diagnostic = "tmux output did not match the fields asked for"});
    }
    return std::shared_ptr<const Snapshot>{std::move(snapshot)};
  }
};

template <typename Entity>
[[nodiscard]] std::span<const std::string_view> entity_fields() {
#if defined(_WIN32)
  if constexpr (Entity::kNoun == std::string_view{"window"} ||
                Entity::kNoun == std::string_view{"pane"}) {
    static constexpr auto fields = [] {
      std::array<std::string_view, Entity::kFields.size() + 1U> result{};
      for (std::size_t index = 0; index < Entity::kFields.size(); ++index) {
        result[index] = Entity::kFields[index];
      }
      result.back() = Entity::kSessionNameField;
      return result;
    }();
    return fields;
  } else {
    return Entity::kFields;
  }
#else
  return Entity::kFields;
#endif
}

// The columns each entity reads as a number, named by the handles that filter
// on them, so a name cannot drift from the field it reads.
template <typename Entity>
[[nodiscard]] std::span<const std::string_view> number_fields() noexcept {
  if constexpr (std::same_as<Entity, Session>) {
    static constexpr std::array fields{session::client_count.field.name,
                                       session::window_count.field.name,
                                       session::created.field.name};
    return fields;
  } else if constexpr (std::same_as<Entity, Window>) {
    static constexpr std::array fields{
        window::index.field.name, window::pane_count.field.name,
        window::width.field.name, window::height.field.name,
        window::linked_sessions.field.name};
    return fields;
  } else if constexpr (std::same_as<Entity, Pane>) {
    static constexpr std::array fields{
        pane::index.field.name,      pane::pid.field.name,  pane::width.field.name,
        pane::height.field.name,     pane::left.field.name, pane::top.field.name,
        pane::exit_status.field.name};
    return fields;
  } else if constexpr (std::same_as<Entity, Client>) {
    static constexpr std::array fields{
        client::width.field.name, client::height.field.name, client::created.field.name,
        client::last_activity.field.name};
    return fields;
  } else if constexpr (std::same_as<Entity, Buffer>) {
    static constexpr std::array fields{buffer::size.field.name,
                                       buffer::created.field.name};
    return fields;
  } else {
    static_assert(std::same_as<Entity, Command>, "name this entity's number fields");
    return {};
  }
}

// A value tmux renders as a number reads as zero when it is empty, which within
// the supported range means tmux had nothing to say. One that is present but is
// not a number is not that: it is a transport answering something other than
// tmux's format, and reading it as zero would put a real-looking 0 where the
// answer was garbage. Refused where the rows become entities, once, rather than
// at every accessor.
template <typename Entity>
[[nodiscard]] std::optional<CommandFailure> malformed_number(const Snapshot& snapshot) {
  for (const std::string_view field : number_fields<Entity>()) {
    const std::size_t column = snapshot.index_of(field);
    for (const auto& row : snapshot.rows()) {
      if (column >= row.size() || row[column].empty()) {
        continue;
      }
      const std::string_view text = row[column];
      long long value = 0;
      const char* const end = text.data() + text.size();
      const auto [stopped, code] = std::from_chars(text.data(), end, value);
      if (code != std::errc{} || stopped != end) {
        return CommandFailure{
            .kind = FailureKind::refused,
            .delivery = DeliveryStatus::replied,
            .exit_code = 0,
            .diagnostic = std::string{"tmux answered "} + std::string{field} +
                          " as \"" + std::string{text} + "\", which is not a number"};
      }
    }
  }
  return std::nullopt;
}

inline void append_display_message_text(std::vector<std::string>& command,
                                        std::string text) {
  // psmux 3.3.7 treats display-message's `--` as message text.
#if defined(_WIN32)
  // Psmux quotes and reparses the message, collapsing every `\\`. Doubling
  // backslashes here makes that parser lossless, including before a quote.
  std::string escaped;
  escaped.reserve(text.size());
  for (const char byte : text) {
    if (byte == '\\') {
      escaped.push_back('\\');
    }
    escaped.push_back(byte);
  }
  text = std::move(escaped);
#else
  command.emplace_back("--");
#endif
  command.emplace_back(std::move(text));
}

// An entity read out of a recording has no server behind it. Reading and
// filtering still work; reaching tmux cannot.
[[nodiscard]] inline CommandFailure disconnected() {
  return CommandFailure{.kind = FailureKind::validation,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic =
                            "this snapshot has no connection to a tmux server"};
}

template <typename Entity>
[[nodiscard]] expected<std::vector<Entity>, CommandFailure>
list_entities(std::shared_ptr<const Backend> backend, std::vector<std::string> request,
              SessionRoute route = {},
              std::optional<ExecutionPolicy> call_policy = std::nullopt) {
  if (backend == nullptr) {
    return unexpected(disconnected());
  }
  auto snapshot =
      call_policy.has_value()
          ? SnapshotFactory::take_in_session(
                std::move(backend), entity_fields<Entity>(), std::move(request),
                FormatArgument::flag, route.id, route.name, call_policy->timeout,
                call_policy->output_limit)
          : SnapshotFactory::take_in_session(
                std::move(backend), entity_fields<Entity>(), std::move(request),
                FormatArgument::flag, route.id, route.name);
  if (!snapshot.has_value()) {
    return unexpected(snapshot.error());
  }
  if (auto malformed = malformed_number<Entity>(**snapshot); malformed.has_value()) {
    return unexpected(std::move(*malformed));
  }
  const std::size_t rows = (*snapshot)->rows().size();
  std::vector<Entity> entities;
  entities.reserve(rows);
  for (std::size_t row = 0; row < rows; ++row) {
    entities.emplace_back(*snapshot, row);
  }
  return entities;
}

// One object, named by `target`.
//
// `display-message` answers a question about an object tmux no longer has by
// printing empty fields and exiting zero, so the identity column is checked
// here rather than handing back an entity whose id is the empty string.
template <typename Entity>
[[nodiscard]] expected<Entity, CommandFailure>
one_entity(std::shared_ptr<const Backend> backend, CommandRequest request,
           FormatArgument placement, std::string_view target,
           std::string_view expected_identity = {}, SessionRoute route = {},
           std::optional<ExecutionPolicy> call_policy = std::nullopt) {
  if (backend == nullptr) {
    return unexpected(disconnected());
  }
  auto snapshot = call_policy.has_value()
                      ? SnapshotFactory::take_in_session(
                            std::move(backend), entity_fields<Entity>(),
                            std::move(request), placement, route.id, route.name,
                            call_policy->timeout, call_policy->output_limit)
                      : SnapshotFactory::take_in_session(
                            std::move(backend), entity_fields<Entity>(),
                            std::move(request), placement, route.id, route.name);
  if (!snapshot.has_value()) {
    return unexpected(snapshot.error());
  }
  if (auto malformed = malformed_number<Entity>(**snapshot); malformed.has_value()) {
    return unexpected(std::move(*malformed));
  }
  const auto& rows = (*snapshot)->rows();
  // tmux answers a question about an object it cannot resolve in two ways,
  // both with a zero exit status: empty fields, or — for a target that names
  // a container it can resolve, such as `$0:@dead` — the fields of whatever
  // that container currently holds. Checking the identity that came back
  // catches the second, which is the one that would otherwise hand a caller
  // a different object under the name it asked for.
  if (rows.size() != 1 || rows.front().front().empty() ||
      (!expected_identity.empty() && rows.front().front() != expected_identity)) {
    return unexpected(CommandFailure{.kind = FailureKind::missing,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "tmux has no " +
                                                   std::string{Entity::kNoun} + " " +
                                                   std::string{target}});
  }
  return Entity{*snapshot, 0};
}

// Append `-e NAME=VALUE` for each variable, refusing a name tmux would take
// and quietly do nothing with.
//
// tmux accepts a `-e` argument holding no `=` with a zero exit status and
// creates no variable, so a name carrying its own `=` -- or no name at all --
// has to be caught here. The value is unconstrained: an empty one sets the
// variable to empty, which is a thing a caller may mean.
[[nodiscard]] inline expected<void, CommandFailure>
append_environment(CommandRequest& command,
                   const std::vector<std::pair<std::string, std::string>>& variables) {
  for (const auto& [name, value] : variables) {
    if (name.empty() || name.find('=') != std::string::npos) {
      return unexpected(CommandFailure{
          .kind = FailureKind::validation,
          .delivery = DeliveryStatus::not_started,
          .exit_code = 0,
          .diagnostic = "an environment variable name cannot be empty or hold "
                        "an '=': tmux would accept it and set nothing"});
    }
    command.emplace_back("-e");
    std::string assignment;
    assignment.reserve(name.size() + 1U + value.size());
    assignment.append(name);
    assignment.push_back('=');
    assignment.append(value);
    command.push_back(CommandArgument::sensitive_range(std::move(assignment),
                                                       name.size() + 1U, value.size()));
  }
  return {};
}

// tmux ends an expansion with a newline of its own — exactly one, whatever
// the format ended with — so removing one is lossless.
[[nodiscard]] inline std::string without_trailing_newline(std::string text) {
  if (!text.empty() && text.back() == '\n') {
    text.pop_back();
  }
  return text;
}

// Expand a caller's format against one target.
//
// The trap `one_entity` guards is here too, and worse: the fields are the
// caller's, so there is no identity column in the answer to check. tmux
// resolves what it can, expands what it cannot to nothing, prints the
// literals in between and exits zero — so a dead target produces a
// well-formed answer that happens to be blank where the object used to be.
//
// Asking for the target's own id in front of the caller's format restores the
// column. An answer that does not open with it did not come from this object.
//
// Not a template: the only things an entity contributes are the name of its
// id field and the noun for the diagnostic, both of them string views. The
// body is compiled once and the three entity types share it.
// `expected_identity` is what the id field must answer, when that is not the
// target itself. A window linked into several sessions has to be addressed as
// `$id:@id` — a bare window id leaves tmux to pick which session supplies the
// session-relative half of the format context — but it still answers `@id`,
// so the target and the identity are two different strings and the guard needs
// to be told which one it is checking. Empty means the target itself is the
// expected identity.
[[nodiscard]] inline expected<std::string, CommandFailure>
expand_format(const std::shared_ptr<const Backend>& backend, std::string_view target,
              std::string_view identity_field, std::string_view noun,
              std::string_view format, std::string_view expected_identity = {},
              SessionRoute route = {}) {
  if (backend == nullptr) {
    return unexpected(disconnected());
  }
  const std::string_view identity =
      expected_identity.empty() ? target : expected_identity;
  std::string request;
#if defined(_WIN32)
  if (!route.id.empty()) {
    request = "#{session_id}";
    request += kFormatSeparator;
  }
#endif
  request += "#{";
  request += identity_field;
  request += "}";
  request += kFormatSeparator;
  request += format;
  std::vector<std::string> command{"display-message", "-p", "-t", std::string{target}};
  append_display_message_text(command, std::move(request));
  const ExecutionPolicy& policy = backend->policy();
  auto reply = route.id.empty() && route.name.empty()
                   ? backend->run(command, policy.timeout, policy.output_limit)
                   : backend->run_in_session(command, route.id, route.name,
                                             policy.timeout, policy.output_limit);
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  std::string answer = without_trailing_newline(std::move(*reply));
  std::string opening;
#if defined(_WIN32)
  if (!route.id.empty()) {
    opening = route.id;
    opening += kFormatSeparator;
  }
#endif
  opening += identity;
  opening += kFormatSeparator;
  if (!answer.starts_with(opening)) {
    return unexpected(CommandFailure{.kind = FailureKind::missing,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "tmux has no " + std::string{noun} +
                                                   " " + std::string{target}});
  }
  answer.erase(0, opening.size());
  return answer;
}

// The same call, naming the entity rather than its two constants, so a call
// site cannot pair one entity's id field with another's noun.
template <typename Entity>
[[nodiscard]] expected<std::string, CommandFailure>
expand_format(const std::shared_ptr<const Backend>& backend, std::string_view target,
              std::string_view format, std::string_view expected_identity = {},
              SessionRoute route = {}) {
  return expand_format(backend, target, Entity::kFields.front(), Entity::kNoun, format,
                       expected_identity, route);
}

// Every to-one link and every lookup by target is the same tmux question:
// describe the object at this target. `display-message` answers it in one
// command for any entity kind, and resolves a target the way tmux does — a
// session target names that session's active pane, and its window.
template <typename Entity>
[[nodiscard]] expected<Entity, CommandFailure>
describe(const std::shared_ptr<const Backend>& backend, std::string_view target,
         std::string_view expected_identity = {}, SessionRoute route = {},
         std::optional<ExecutionPolicy> call_policy = std::nullopt) {
  return one_entity<Entity>(backend,
                            {"display-message", "-p", "-t", std::string{target}},
                            FormatArgument::message, target, expected_identity, route,
                            std::move(call_policy));
}

// An operation that one release range cannot do safely is refused before it
// has an effect, naming the release it needs. The daemon is asked, so a client
// newer than the daemon does not qualify it.
[[nodiscard]] inline std::optional<CommandFailure>
refuse_before(const Backend& backend, const Version& needed, std::string_view operation,
              std::string_view needed_text) {
  const auto running = backend.version();
  if (!running.has_value()) {
    return running.error();
  }
  if (*running >= needed) {
    return std::nullopt;
  }
  return support::commands::older_daemon(operation, needed_text);
}

// tmux 3.7, and only 3.7, refuses a session or window name holding `:` or `.`.
// The refusal is checked here so it is a typed one before dispatch rather than
// an error from the middle of a command list.
[[nodiscard]] inline std::optional<CommandFailure>
refuse_name_on_exact_37(const Backend& backend, std::string_view name,
                        std::string_view what) {
  if (name.find_first_of(".:") == std::string_view::npos) {
    return std::nullopt;
  }
  const auto running = backend.version();
  if (!running.has_value()) {
    return running.error();
  }
  if (!support::capabilities::affects(
          support::capabilities::WorkaroundId::name_separators_rejected, *running)) {
    return std::nullopt;
  }
  return support::commands::separator_in_name(what);
}

} // namespace detail
LIBTMUX_NAMESPACE_END
