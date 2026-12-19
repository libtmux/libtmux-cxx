#include "entities_internal.hpp"
#include "libtmux/entities.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "libtmux/format.hpp"
#include "libtmux/keys.hpp"
#include "libtmux/options.hpp"
#include "libtmux/server.hpp"

#include "acquire.hpp"
#include "psmux.hpp"
#include "support_capabilities.hpp"

LIBTMUX_NAMESPACE_BEGIN

using detail::entities::after_selection_failure;
using detail::entities::crossed_servers;
using detail::entities::effect;
using detail::entities::from_different_servers;
using detail::entities::listed;
using detail::entities::named;
using detail::entities::rejected;
using detail::entities::scoped;
using detail::entities::session_route;
using detail::entities::session_target;
using detail::entities::window_command_target;
#if defined(_WIN32)
using detail::entities::unsupported;
#endif

// --- Pane ------------------------------------------------------------------

namespace {

std::string pane_target(const Pane& pane) {
#if defined(_WIN32)
  static_cast<void>(pane);
#endif
  return pane.id().str();
}

ExecutionPolicy
remaining_execution_policy(const ExecutionPolicy& policy,
                           std::chrono::steady_clock::time_point started) {
  ExecutionPolicy result = policy;
  if (!policy.timeout.has_value()) {
    return result;
  }
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - started);
  result.timeout = elapsed < *policy.timeout ? *policy.timeout - elapsed
                                             : std::chrono::milliseconds{0};
  return result;
}

bool is_canonical_tmux_id(std::string_view id, char prefix) {
  if (id.size() < 2U || id.front() != prefix || (id.size() > 2U && id[1] == '0')) {
    return false;
  }
  std::uint32_t value = 0U;
  for (const char byte : id.substr(1)) {
    if (byte < '0' || byte > '9') {
      return false;
    }
    const auto digit = static_cast<std::uint32_t>(byte - '0');
    if (value > (std::numeric_limits<std::uint32_t>::max() - digit) / 10U) {
      return false;
    }
    value = value * 10U + digit;
  }
  return true;
}

expected<std::string, CommandFailure> tmux_command_word(std::string_view value) {
  if (value.find('\0') != std::string_view::npos) {
    return unexpected(rejected("a window name cannot contain NUL"));
  }

  // if-shell reparses its branch as tmux syntax. Fixed-width octal keeps every
  // caller byte inside one word without relying on shell quoting.
  std::string quoted;
  quoted.reserve(value.size() * 4U + 2U);
  quoted.push_back('"');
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

constexpr auto kNamedBreakFields = [] {
  std::array<std::string_view, Window::kFields.size() + 2U> fields{};
  for (std::size_t index = 0U; index < Window::kFields.size(); ++index) {
    fields[index] = Window::kFields[index];
  }
  fields[Window::kFields.size()] = "version";
  fields[Window::kFields.size() + 1U] = "automatic-rename";
  return fields;
}();

struct NamedBreakReport {
  Window window;
  Version version;
  bool automatic_rename;
};

expected<NamedBreakReport, CommandFailure>
named_break_report(const std::shared_ptr<const detail::Backend>& backend,
                   std::string output, std::string_view source,
                   std::string_view expected_window = {},
                   std::string_view expected_session = {}) {
  auto snapshot = detail::SnapshotFactory::from_output(backend, kNamedBreakFields,
                                                       std::move(output));
  if (!snapshot.has_value()) {
    CommandFailure failure = snapshot.error();
    failure.diagnostic =
        "break-pane completed for pane " + std::string{source} +
        ", but its window report was malformed: " + std::move(failure.diagnostic);
    return unexpected(std::move(failure));
  }
  const auto& rows = (*snapshot)->rows();
  if (rows.empty() || rows.front().front().empty()) {
    return unexpected(
        CommandFailure{.kind = FailureKind::missing,
                       .delivery = DeliveryStatus::replied,
                       .exit_code = 0,
                       .diagnostic = "tmux has no window " + std::string{source}});
  }
  if (rows.size() != 1U) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane completed for pane " + std::string{source} +
                      ", but did not report one exact connected window row"});
  }

  Window window{*snapshot, 0U};
  if (!is_canonical_tmux_id(window.id().str(), '@') ||
      !is_canonical_tmux_id(window.session_id().str(), '$') ||
      (!expected_window.empty() && window.id().str() != expected_window) ||
      (!expected_session.empty() && window.session_id().str() != expected_session)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane completed for pane " + std::string{source} +
                      ", but did not report the exact connected window"});
  }

  const std::string_view reported_version = rows.front()[Window::kFields.size()];
  const auto version = parse_version("tmux " + std::string{reported_version});
  const std::string_view automatic_rename = rows.front()[Window::kFields.size() + 1U];
  if (!version.has_value() || (automatic_rename != "0" && automatic_rename != "1")) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane completed for pane " + std::string{source} +
                      ", but its version or automatic-rename report was invalid"});
  }
  return NamedBreakReport{.window = std::move(window),
                          .version = *version,
                          .automatic_rename = automatic_rename == "1"};
}

// A format that is true on exactly the releases the workaround affects, or on
// every other release when `affected` is false.
std::string on_release_of(support::capabilities::WorkaroundId id, bool affected) {
  const auto releases = support::capabilities::workaround(id).releases;
  std::string condition;
  for (std::size_t index = releases.size(); index > 0U; --index) {
    const std::string term = std::string{"#{"} + (affected ? "==" : "!=") +
                             ":#{version}," + std::string{releases[index - 1U].text} +
                             "}";
    if (condition.empty()) {
      condition = term;
    } else {
      std::string next{"#{"};
      next += affected ? "||" : "&&";
      next += ':';
      next += term;
      next += ',';
      next += condition;
      next += '}';
      condition = std::move(next);
    }
  }
  return condition;
}

std::string named_repair_guard(std::string_view window_id,
                               std::string_view session_id) {
  const auto differs = [](std::string_view field, std::string_view value) {
    return "#{!=:#{" + std::string{field} + "}," + std::string{value} + "}";
  };
  std::array terms{
      on_release_of(support::capabilities::WorkaroundId::break_pane_misnames_windows,
                    false),
      differs("window_id", window_id),
      differs("session_id", session_id),
      differs("after-rename-window", ""),
      differs("window-renamed", ""),
      differs("after-display-message", ""),
  };
  std::string condition = std::move(terms.back());
  for (std::size_t index = terms.size() - 1U; index > 0U; --index) {
    condition = "#{||:" + terms[index - 1U] + ',' + std::move(condition) + '}';
  }
  return condition;
}

std::string trim_line_end_spaces(std::string_view text) {
  std::string trimmed;
  trimmed.reserve(text.size());
  std::size_t line_begin = 0U;
  while (line_begin < text.size()) {
    const std::size_t newline = text.find('\n', line_begin);
    std::size_t line_end = newline == std::string_view::npos ? text.size() : newline;
    while (line_end > line_begin && text[line_end - 1U] == ' ') {
      --line_end;
    }
    trimmed.append(text, line_begin, line_end - line_begin);
    if (newline == std::string_view::npos) {
      break;
    }
    trimmed.push_back('\n');
    line_begin = newline + 1U;
  }
  return trimmed;
}

} // namespace

expected<Window, CommandFailure> Pane::window() const {
#if defined(_WIN32)
  auto current_window = expand("#{window_id}");
  if (!current_window.has_value()) {
    return unexpected(current_window.error());
  }
  auto all = detail::list_entities<Window>(backend(), {"list-windows", "-t", ":"},
                                           session_route(*this));
  if (!all.has_value()) {
    return unexpected(all.error());
  }
  for (Window& window : *all) {
    if (window.id().str() == *current_window) {
      return std::move(window);
    }
  }
  return unexpected(
      CommandFailure{.kind = FailureKind::missing,
                     .delivery = DeliveryStatus::replied,
                     .exit_code = 0,
                     .diagnostic = "tmux has no window " + *std::move(current_window)});
#else
  return detail::describe<Window>(backend(), pane_target(*this), {},
                                  session_route(*this));
#endif
}

expected<Session, CommandFailure> Pane::session() const {
#if defined(_WIN32)
  auto current = refresh();
  if (!current.has_value()) {
    return unexpected(current.error());
  }
  return detail::describe<Session>(
      current->backend(), ":",
      detail::EntityFieldAccess::read(*current, Pane::Field::session_id),
      session_route(*current));
#else
  return detail::describe<Session>(backend(), pane_target(*this), {},
                                   session_route(*this));
#endif
}

expected<void, CommandFailure> Pane::send_text(std::string_view text) const {
  const auto arguments = literal_arguments(text);
  if (!arguments.has_value()) {
    return unexpected(rejected("text to send is empty"));
  }
  if (auto refusal =
          refused(ServerFeature::pane_io,
                  "psmux can send text to the active pane for a stale target")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"send-keys", "-t", pane_target(*this)};
  command.insert(command.end(), arguments->begin(), arguments->end());
  return effect(run(command));
}

expected<void, CommandFailure> Pane::send_line(std::string_view text) const {
  if (auto refusal =
          refused(ServerFeature::pane_io,
                  "psmux can send text to the active pane for a stale target")) {
    return unexpected(std::move(*refusal));
  }
  const std::string target = pane_target(*this);
  CommandBatch batch;
  if (!text.empty()) {
    const auto arguments = literal_arguments(text);
    std::vector<std::string> literal{"send-keys", "-t", target};
    literal.insert(literal.end(), arguments->begin(), arguments->end());
    static_cast<void>(batch.add(std::move(literal)));
  }
  static_cast<void>(batch.add({"send-keys", "-t", target, "Enter"}));
  return effect(run(batch.request()));
}

expected<void, CommandFailure> Pane::send_key(std::string_view key) const {
  // tmux accepts an unknown key name silently, so a typo would arrive as
  // input that never happened. Reject it here, where the caller can be told.
  if (!is_key_name(key)) {
    return unexpected(rejected("unknown key name: " + std::string{key}));
  }
  if (auto refusal =
          refused(ServerFeature::pane_io,
                  "psmux can send a key to the active pane for a stale target")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"send-keys", "-t", pane_target(*this), std::string{key}}));
}

expected<Pane, CommandFailure> Pane::split(SplitOptions options) const {
  if (options.percentage.has_value() &&
      (*options.percentage < 1 || *options.percentage > 100)) {
    return unexpected(rejected("a percentage of the window is between 1 and 100"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target split-window")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest command{"split-window", "-t", pane_target(*this), "-P"};
  if (!options.focus) {
    command.emplace_back("-d");
  }
  command.emplace_back(options.horizontal ? "-h" : "-v");
  if (options.before) {
    command.emplace_back("-b");
  }
  if (options.full_size) {
    command.emplace_back("-f");
  }
  if (options.percentage.has_value()) {
    command.emplace_back("-l");
    command.push_back(std::to_string(*options.percentage) + "%");
  }
  if (options.start_directory.has_value() && !options.start_directory->empty()) {
    command.emplace_back("-c");
    command.push_back(escape_literal(*options.start_directory));
  }
  if (const auto env = detail::append_environment(command, options.environment);
      !env.has_value()) {
    return unexpected(env.error());
  }
  if (options.shell_command.has_value() && !options.shell_command->empty()) {
    command.emplace_back("--");
    command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
  }
  return detail::one_entity<Pane>(
      backend(), std::move(command), detail::FormatArgument::flag,
      detail::EntityFieldAccess::read(*this, Pane::Field::id), {},
      session_route(*this));
}

expected<std::string, CommandFailure> Pane::capture() const {
  return capture(CaptureOptions{});
}

expected<std::string, CommandFailure> Pane::capture(CaptureOptions options) const {
  if (auto refusal = refused(ServerFeature::pane_io,
                             "psmux can capture the active pane for a stale target")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"capture-pane", "-p", "-t", pane_target(*this)};
  if (options.whole_history) {
    // tmux spells the top of the scrollback as a bare dash.
    command.emplace_back("-S");
    command.emplace_back("-");
  } else if (options.start_line.has_value()) {
    command.emplace_back("-S");
    command.push_back(std::to_string(*options.start_line));
  }
  if (options.end_line.has_value()) {
    command.emplace_back("-E");
    command.push_back(std::to_string(*options.end_line));
  }
  if (options.join_wrapped) {
    command.emplace_back("-J");
  }
  if (options.with_escape_sequences) {
    command.emplace_back("-e");
  }
  if (options.keep_trailing_spaces) {
    command.emplace_back("-N");
  }
  auto captured = run(command, options.output_limit);
  if (!captured.has_value() || !options.join_wrapped || options.keep_trailing_spaces) {
    return captured;
  }
  // tmux 3.3a still makes -J retain cell padding even without -N.
  return trim_line_end_spaces(*captured);
}

expected<void, CommandFailure> Pane::set_width(long long width) const {
  if (width <= 0) {
    return unexpected(rejected("a pane cannot be resized to nothing"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target resize-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run({"resize-pane", "-t", pane_target(*this), "-x", std::to_string(width)}));
}

expected<void, CommandFailure> Pane::set_height(long long height) const {
  if (height <= 0) {
    return unexpected(rejected("a pane cannot be resized to nothing"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target resize-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run({"resize-pane", "-t", pane_target(*this), "-y", std::to_string(height)}));
}

expected<void, CommandFailure> Pane::toggle_zoom() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target resize-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"resize-pane", "-Z", "-t", pane_target(*this)}));
}

expected<void, CommandFailure> Pane::swap_with(const Pane& other) const {
  if (from_different_servers(*this, other)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target swap-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run({"swap-pane", "-d", "-s", pane_target(*this), "-t", pane_target(other)}));
}

namespace {

// break-pane names its source and destination itself rather than letting
// tmux resolve them, so all three ids have to be the stable numeric form.
[[nodiscard]] std::optional<CommandFailure> unstable_break_target(const Pane& pane) {
  if (!is_canonical_tmux_id(pane_target(pane), '%')) {
    return rejected("break-pane requires a stable numeric pane id");
  }
  if (!is_canonical_tmux_id(pane.session_id().str(), '$')) {
    return rejected("break-pane requires a stable numeric session id");
  }
  if (!is_canonical_tmux_id(pane.window_id().str(), '@')) {
    return rejected("break-pane requires a stable numeric window id");
  }
  return std::nullopt;
}

// Without a name tmux chooses the destination session, so the break is
// guarded by a check that the window still has more than one pane.
[[nodiscard]] expected<Window, CommandFailure> break_out_unnamed(
    const Pane& pane, const std::shared_ptr<const detail::Backend>& executor,
    const ExecutionPolicy& policy, std::chrono::steady_clock::time_point started) {
  const std::string target = pane_target(pane);
  const std::string owner{pane.session_id().str()};
  const std::string home{pane.window_id().str()};
  if (!is_canonical_tmux_id(target, '%')) {
    return unexpected(rejected("break-pane requires a stable numeric pane id"));
  }
  if (!is_canonical_tmux_id(owner, '$')) {
    return unexpected(rejected("break-pane requires a stable numeric session id"));
  }
  if (!is_canonical_tmux_id(home, '@')) {
    return unexpected(rejected("break-pane requires a stable numeric window id"));
  }

  // A one-pane window is already broken out. Report it in place rather than
  // letting tmux choose an unrelated destination session. Raw tmux 3.7 also
  // needs -n for a multi-pane break; both decisions stay server-side.
  const std::string native = "break-pane -d -s " + target + " -t " + owner +
                             ": -P -F '" + detail::format_request(Window::kFields) +
                             "'";
  const std::string current = "display-message -p -t " + owner + ":" + home + " '" +
                              detail::format_request(Window::kFields) + "'";
  const std::string guarded =
      "if-shell -F -t " + target + " '" +
      on_release_of(support::capabilities::WorkaroundId::break_pane_misnames_windows,
                    true) +
      "' { " + native + " -n libtmux } { " + native + " }";
  const std::vector<std::string> command{
      "if-shell", "-F", "-t", target, "#{==:#{window_panes},1}", current, guarded};
  const auto break_policy = remaining_execution_policy(policy, started);
  auto moved = executor->run(command, break_policy.timeout, break_policy.output_limit);
  if (!moved.has_value()) {
    return unexpected(moved.error());
  }

  auto snapshot = detail::SnapshotFactory::from_output(executor, Window::kFields,
                                                       *std::move(moved));
  if (!snapshot.has_value()) {
    CommandFailure failure = snapshot.error();
    failure.diagnostic =
        "break-pane completed for pane " + target +
        ", but its window row was malformed: " + std::move(failure.diagnostic);
    return unexpected(std::move(failure));
  }
  const auto& rows = (*snapshot)->rows();
  if (rows.empty() || rows.front().front().empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::missing,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "tmux has no window " + target});
  }
  if (rows.size() != 1U) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane completed for pane " + target +
                      ", but did not report one exact connected window row"});
  }
  Window created{*snapshot, 0U};
  if (!is_canonical_tmux_id(created.id().str(), '@') ||
      !is_canonical_tmux_id(created.session_id().str(), '$') ||
      created.session_id().str() != owner) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane completed for pane " + target +
                      ", but did not report one exact connected window row"});
  }
  return created;
}

// A named break needs the name twice, because break-pane does not expand
// formats in it and rename-window does, and raw tmux 3.7 needs its result
// repaired afterwards.
[[nodiscard]] expected<Window, CommandFailure>
break_out_named(const Pane& pane, std::string_view name,
                const std::shared_ptr<const detail::Backend>& executor,
                const ExecutionPolicy& policy,
                std::chrono::steady_clock::time_point started) {
  const std::string target = pane_target(pane);
  const std::string owner{pane.session_id().str()};
  const std::string home{pane.window_id().str()};
  if (!is_canonical_tmux_id(target, '%')) {
    return unexpected(rejected("break-pane requires a stable numeric pane id"));
  }
  if (!is_canonical_tmux_id(owner, '$')) {
    return unexpected(rejected("break-pane requires a stable numeric session id"));
  }
  if (!is_canonical_tmux_id(home, '@')) {
    return unexpected(rejected("break-pane requires a stable numeric window id"));
  }
  auto break_name = tmux_command_word(name);
  if (!break_name.has_value()) {
    return unexpected(break_name.error());
  }
  // rename-window expands formats in its name; break-pane -n does not.
  auto rename_name = tmux_command_word(escape_literal(name));
  if (!rename_name.has_value()) {
    return unexpected(rename_name.error());
  }

  const std::string fields = detail::format_request(kNamedBreakFields);
  const std::string source_window = owner + ":" + home;
  const std::string report_command =
      "display-message -p -t " + source_window + " '" + fields + "'";
  const std::string retained = "rename-window -t " + source_window + " -- " +
                               *rename_name + " ; " + report_command;
  const std::string native = "break-pane -d -s " + target + " -t " + owner +
                             ": -P -n " + *break_name + " -F '" + fields + "'";
  const std::vector<std::string> command{
      "if-shell", "-F", "-t", target, "#{==:#{window_panes},1}", retained, native};
  const auto break_policy = remaining_execution_policy(policy, started);
  auto broken = executor->run(command, break_policy.timeout, break_policy.output_limit);
  if (!broken.has_value()) {
    return unexpected(broken.error());
  }
  auto created =
      named_break_report(executor, *std::move(broken), pane.id().str(), {}, owner);
  if (!created.has_value()) {
    return unexpected(created.error());
  }

  const bool raw_tmux_37 = support::capabilities::affects(
      support::capabilities::WorkaroundId::break_pane_misnames_windows,
      created->version);
  const bool retained_window = created->window.id().str() == pane.window_id().str();
  if (!raw_tmux_37 || (retained_window && !created->automatic_rename)) {
    return std::move(created->window);
  }

  const std::string created_window{created->window.id().str()};
  const std::string created_session{created->window.session_id().str()};
  const std::string repair_target = window_command_target(created->window);
  CommandBatch repair;
  static_cast<void>(
      repair.add({"if-shell", "-F", "-t", repair_target,
                  named_repair_guard(created_window, created_session), "{"}));
  static_cast<void>(
      repair.add({"rename-window", "-t", repair_target, "--", escape_literal(name)}));
  std::vector<std::string> final_report{"display-message", "-p", "-t", repair_target};
  detail::append_display_message_text(final_report,
                                      detail::format_request(kNamedBreakFields));
  static_cast<void>(repair.add(std::move(final_report)));

  const auto repair_policy = remaining_execution_policy(policy, started);
  auto repaired =
      executor->run_batch(repair, repair_policy.timeout, repair_policy.output_limit);
  if (!repaired.has_value()) {
    CommandFailure failure = repaired.error();
    if (failure.delivery == DeliveryStatus::not_started) {
      // The repair did not start, but break-pane itself already replied and
      // moved the pane. Retrying the whole operation is therefore unsafe.
      failure.delivery = DeliveryStatus::replied;
    }
    failure.diagnostic =
        "break-pane moved pane " + pane.id().str() + " into window " + created_window +
        ", but its raw tmux 3.7 name repair failed: " + std::move(failure.diagnostic);
    return unexpected(std::move(failure));
  }

  auto final = named_break_report(executor, *std::move(repaired), pane.id().str(),
                                  created_window, created_session);
  if (!final.has_value()) {
    return unexpected(final.error());
  }
  if (!support::capabilities::affects(
          support::capabilities::WorkaroundId::break_pane_misnames_windows,
          final->version) ||
      final->automatic_rename) {
    return unexpected(CommandFailure{
        .kind = FailureKind::refused,
        .delivery = DeliveryStatus::replied,
        .exit_code = 0,
        .diagnostic = "break-pane moved pane " + pane.id().str() + " into window " +
                      created_window +
                      ", but its raw tmux 3.7 name repair was not durable"});
  }
  return std::move(final->window);
}

} // namespace

expected<Window, CommandFailure> Pane::break_out(std::string_view name) const {
  if (backend() == nullptr) {
    return unexpected(detail::disconnected());
  }
  if (auto refusal = refused(ServerFeature::window_creation,
                             "psmux cannot report the window created by break-pane")) {
    return unexpected(std::move(*refusal));
  }
  if (auto unstable = unstable_break_target(*this)) {
    return unexpected(std::move(*unstable));
  }
  if (auto invalid = detail::refuse_name_on_exact_37(*backend(), name, "window")) {
    return unexpected(std::move(*invalid));
  }
  const auto started = std::chrono::steady_clock::now();
  const ExecutionPolicy policy = backend()->policy();
  return name.empty() ? break_out_unnamed(*this, backend(), policy, started)
                      : break_out_named(*this, name, backend(), policy, started);
}

expected<void, CommandFailure> Pane::join(const Window& target) const {
  if (from_different_servers(*this, target)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target join-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run(
      {"join-pane", "-s", pane_target(*this), "-t", window_command_target(target)}));
}

expected<void, CommandFailure> Pane::enter_copy_mode() const {
  if (auto refusal =
          refused(ServerFeature::pane_io, "psmux cannot safely target copy-mode")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"copy-mode", "-t", pane_target(*this)}));
}

expected<void, CommandFailure> Pane::leave_mode() const {
  if (auto refusal = refused(ServerFeature::pane_io,
                             "psmux cannot safely leave mode on a targeted pane")) {
    return unexpected(std::move(*refusal));
  }
  // `-X cancel` is how a mode is left: there is no leave-mode command, and
  // the key that would do it depends on the caller's bindings.
  return effect(run({"send-keys", "-t", pane_target(*this), "-X", "cancel"}));
}

expected<void, CommandFailure> Pane::pipe_to(std::string_view command) const {
  if (command.empty()) {
    // An empty command is how tmux spells "stop", and a caller who reached
    // for pipe_to did not mean to stop. Say so rather than doing the
    // opposite of what was asked.
    return unexpected(rejected("a pipe needs a command; use stop_piping"));
  }
  if (auto refusal =
          refused(ServerFeature::pane_io, "psmux cannot safely target pipe-pane")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest argv{"pipe-pane", "-t", pane_target(*this)};
  argv.emplace_back("--");
  argv.push_back(CommandArgument::sensitive(std::string{command}));
  return effect(run(argv));
}

expected<void, CommandFailure> Pane::stop_piping() const {
  if (auto refusal =
          refused(ServerFeature::pane_io, "psmux cannot safely target pipe-pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"pipe-pane", "-t", pane_target(*this)}));
}

expected<void, CommandFailure> Pane::set_title(std::string_view title) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target a pane title")) {
    return unexpected(std::move(*refusal));
  }
  // No `--` here, though a title beginning with a dash is data: `-T`
  // consumes the next argument whatever it looks like, and adding the guard
  // makes tmux read the separator as the value and the title as a target —
  // "can't find pane: itled". The guard belongs on positional arguments,
  // like the text of set-buffer, not on the value of a flag.
  return effect(
      run({"select-pane", "-t", pane_target(*this), "-T", escape_literal(title)}));
}

expected<void, CommandFailure> Pane::respawn(RespawnOptions options) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux respawn-pane can terminate the session server")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"respawn-pane", "-t", pane_target(*this)};
  if (options.replace_running) {
    command.emplace_back("-k");
  }
  if (options.start_directory.has_value() && !options.start_directory->empty()) {
    command.emplace_back("-c");
    command.push_back(escape_literal(*options.start_directory));
  }
  return effect(run(command));
}

expected<void, CommandFailure> Pane::clear_history() const {
  if (auto refusal =
          refused(ServerFeature::pane_io, "psmux cannot safely target clear-history")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"clear-history", "-t", pane_target(*this)}));
}

expected<void, CommandFailure> Pane::select() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically select a captured pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"select-pane", "-t", pane_target(*this)}));
}

expected<void, CommandFailure> Pane::show_message(std::string_view text) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target a pane message")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"display-message", "-t", pane_target(*this)};
  detail::append_display_message_text(command, std::string{text});
  return effect(run(command));
}

expected<std::string, CommandFailure> Pane::expand(std::string_view format) const {
  return detail::expand_format<Pane>(
      backend(), pane_target(*this), format,
      detail::EntityFieldAccess::read(*this, Pane::Field::id), session_route(*this));
}

expected<void, CommandFailure> Pane::kill() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically kill a captured pane")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"kill-pane", "-t", pane_target(*this)}));
}

expected<Pane, CommandFailure> Pane::refresh() const {
  return detail::describe<Pane>(backend(), pane_target(*this),
                                detail::EntityFieldAccess::read(*this, Pane::Field::id),
                                session_route(*this));
}

expected<std::vector<OptionEntry>, CommandFailure> Pane::options() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not implement pane options")) {
    return unexpected(std::move(*refusal));
  }
  return listed(run(scoped("show-options", "-p", pane_target(*this), {"-A"})));
}

expected<OptionEntry, CommandFailure> Pane::option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not implement pane options")) {
    return unexpected(std::move(*refusal));
  }
  return named(
      run(scoped("show-options", "-p", pane_target(*this), {"-A", "--", name})), name);
}

expected<void, CommandFailure> Pane::set_option(std::string_view name,
                                                std::string_view value) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not implement pane options")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest command = scoped("set-option", "-p", pane_target(*this), {"--", name});
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return effect(run(command));
}

expected<void, CommandFailure> Pane::unset_option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not implement pane options")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run(scoped("set-option", "-p", pane_target(*this), {"-u", "--", name})));
}

expected<void, CommandFailure> Pane::paste(const Buffer& buffer,
                                           PasteOptions options) const {
  if (from_different_servers(*this, buffer)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux buffers are separate in each session")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"paste-buffer", "-t", pane_target(*this), "-b",
                                   std::string{buffer.name()}};
  if (options.consume) {
    command.emplace_back("-d");
  }
  if (options.bracketed) {
    command.emplace_back("-p");
  }
  return effect(run(command));
}

LIBTMUX_NAMESPACE_END
