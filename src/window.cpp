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

// --- Window ----------------------------------------------------------------

expected<std::string, CommandFailure> Window::checked_target() const {
  if (auto refusal =
          refused(ServerFeature::reusable_window_target,
                  "psmux cannot bind a reusable target to a captured window safely")) {
    return unexpected(std::move(*refusal));
  }
  // A window read out of a recording may carry no session; a bare id is then
  // the only thing there is to say.
  if (session_id().empty()) {
    return id().str();
  }
  return session_id().str() + ":" + id().str();
}

expected<Session, CommandFailure> Window::session() const {
#if defined(_WIN32)
  auto current = refresh();
  if (!current.has_value()) {
    return unexpected(current.error());
  }
  return detail::describe<Session>(
      current->backend(), ":",
      detail::EntityFieldAccess::read(*current, Window::Field::session_id),
      session_route(*current));
#else
  return detail::describe<Session>(backend(), window_command_target(*this), {},
                                   session_route(*this));
#endif
}

expected<std::vector<Pane>, CommandFailure> Window::panes() const {
#if defined(_WIN32)
  auto all = detail::list_entities<Pane>(backend(), {"list-panes", "-s", "-t", ":"},
                                         session_route(*this));
  if (!all.has_value()) {
    return unexpected(all.error());
  }
  std::vector<Pane> owned;
  for (Pane& pane : *all) {
    if (pane.window_id() == id()) {
      owned.push_back(std::move(pane));
    }
  }
  if (owned.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::missing,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "tmux has no window " + id().str()});
  }
  return owned;
#else
  return detail::list_entities<Pane>(backend(),
                                     {"list-panes", "-t", window_command_target(*this)},
                                     session_route(*this));
#endif
}

expected<Pane, CommandFailure> Window::active_pane() const {
#if defined(_WIN32)
  auto owned = panes();
  if (!owned.has_value()) {
    return unexpected(owned.error());
  }
  for (Pane& pane : *owned) {
    if (pane.active()) {
      return std::move(pane);
    }
  }
  return unexpected(
      CommandFailure{.kind = FailureKind::missing,
                     .delivery = DeliveryStatus::replied,
                     .exit_code = 0,
                     .diagnostic = "tmux has no active pane in " + id().str()});
#else
  return detail::describe<Pane>(backend(), window_command_target(*this), {},
                                session_route(*this));
#endif
}

expected<Pane, CommandFailure> Window::split() const { return split(SplitOptions{}); }

expected<Pane, CommandFailure> Window::split(SplitOptions options) const {
  if (options.percentage.has_value() &&
      (*options.percentage < 1 || *options.percentage > 100)) {
    return unexpected(rejected("a percentage of the window is between 1 and 100"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target split-window")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest command{"split-window", "-t", window_command_target(*this), "-P"};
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
    // `-l 25%` rather than `-p 25`. They mean the same thing and tmux has
    // accepted the former since 3.1, while 3.4 answers a split carrying `-p`
    // with "size missing": the flag is still there, but its handler reads the
    // absent `-l` argument instead. 3.5 reads `-p` again. Spelling it the way
    // every supported tmux understands costs nothing.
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
      detail::EntityFieldAccess::read(*this, Window::Field::id), {},
      session_route(*this));
}

expected<void, CommandFailure> Window::rename(std::string_view name) const {
  if (name.empty()) {
    return unexpected(rejected("window name is empty"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target rename-window")) {
    return unexpected(std::move(*refusal));
  }
  if (backend() != nullptr) {
    if (auto invalid = detail::refuse_name_on_exact_37(*backend(), name, "window")) {
      return unexpected(std::move(*invalid));
    }
  }
  std::vector<std::string> command{"rename-window", "-t", window_command_target(*this)};
  command.emplace_back("--");
  command.push_back(escape_literal(name));
  return effect(run(command));
}

expected<void, CommandFailure> Window::select() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely select a window by stable id")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"select-window", "-t", window_command_target(*this)}));
}

// Both carry the session, like every other window operation here.
//
// A bare window id is not wrong so much as under-specified: a window linked
// into several sessions has several homes, and tmux picks one of them to
// supply the session-relative half of the format context. `#{session_name}`
// expanded against a bare id answers about whichever session tmux chose, which
// is the answer to a question nobody asked.
expected<void, CommandFailure> Window::show_message(std::string_view text) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target a window message")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"display-message", "-t",
                                   window_command_target(*this)};
  detail::append_display_message_text(command, std::string{text});
  return effect(run(command));
}

expected<std::string, CommandFailure> Window::expand(std::string_view format) const {
  return detail::expand_format<Window>(
      backend(), window_command_target(*this), format,
      detail::EntityFieldAccess::read(*this, Window::Field::id), session_route(*this));
}

expected<void, CommandFailure> Window::kill() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux can kill the active window for a stale target")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"kill-window", "-t", window_command_target(*this)}));
}

expected<void, CommandFailure> Window::select_layout(std::string_view layout) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target select-layout")) {
    return unexpected(std::move(*refusal));
  }
  if (!backend())
    return unexpected(detail::disconnected());
  const std::array requests{LayoutRequest{layout}};
  if (auto checked = detail::validate_layouts(*backend(), requests); !checked)
    return unexpected(std::move(checked.error().cause));
  return effect(run({"select-layout", "-t", window_command_target(*this), "--",
                     std::string{layout}}));
}

expected<void, CommandFailure> Window::resize(long long width, long long height) const {
  if (width <= 0 || height <= 0) {
    return unexpected(rejected("a window cannot be resized to nothing"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux treats resize-window as a no-op")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"resize-window", "-t", window_command_target(*this), "-x",
                     std::to_string(width), "-y", std::to_string(height)}));
}

expected<void, CommandFailure> Window::next_layout() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target next-layout")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"next-layout", "-t", window_command_target(*this)}));
}

expected<void, CommandFailure> Window::previous_layout() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target previous-layout")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"previous-layout", "-t", window_command_target(*this)}));
}

expected<void, CommandFailure> Window::rotate() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target rotate-window")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"rotate-window", "-t", window_command_target(*this)}));
}

expected<Pane, CommandFailure> Window::select_last_pane() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target the last pane")) {
    return unexpected(std::move(*refusal));
  }
  const auto moved = run({"select-pane", "-l", "-t", window_command_target(*this)});
  if (!moved.has_value()) {
    return unexpected(moved.error());
  }
  auto pane = active_pane();
  if (!pane.has_value()) {
    return unexpected(after_selection_failure(std::move(pane.error()), "select-pane"));
  }
  return pane;
}

expected<void, CommandFailure> Window::link_to(const Session& target) const {
  if (from_different_servers(*this, target)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot link a window between sessions")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"link-window", "-s", window_command_target(*this), "-t",
                     session_target(target) + ":"}));
}

expected<void, CommandFailure> Window::unlink() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux unlink-window destroys the active window")) {
    return unexpected(std::move(*refusal));
  }
  // The qualified target, because a window shown in several sessions has
  // several links and a bare id does not say which one to remove.
  return effect(run({"unlink-window", "-t", window_command_target(*this)}));
}

expected<void, CommandFailure> Window::swap_with(const Window& other) const {
  if (from_different_servers(*this, other)) {
    return unexpected(crossed_servers());
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target swap-window")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"swap-window", "-s", window_command_target(*this), "-t",
                     window_command_target(other)}));
}

expected<void, CommandFailure> Window::move_to(long long index) const {
  if (index < 0) {
    return unexpected(rejected("a window index cannot be negative"));
  }
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely target move-window")) {
    return unexpected(std::move(*refusal));
  }
  // Both ends carry this window's session. A bare index would land in
  // whichever session tmux considers current, and a bare window id is worse:
  // a window linked into several sessions has several homes, and tmux picks
  // one of them, so the move lands in the wrong place and unlinks the window
  // from a session the caller never mentioned.
  //
  // `-d` because move-window otherwise selects what it moved, taking the
  // user's focus somewhere they did not ask to go.
  const std::string source = window_command_target(*this);
  const std::string owner = session_id().str();
  const std::string target = owner + ":" + std::to_string(index);
  return effect(run({"move-window", "-d", "-s", source, "-t", target}));
}

expected<Window, CommandFailure> Window::refresh() const {
  return detail::describe<Window>(
      backend(), window_command_target(*this),
      detail::EntityFieldAccess::read(*this, Window::Field::id), session_route(*this));
}

expected<std::vector<OptionEntry>, CommandFailure> Window::options() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not provide window-scoped options")) {
    return unexpected(std::move(*refusal));
  }
  return listed(
      run(scoped("show-options", "-w", window_command_target(*this), {"-A"})));
}

expected<OptionEntry, CommandFailure> Window::option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not provide window-scoped options")) {
    return unexpected(std::move(*refusal));
  }
  return named(run(scoped("show-options", "-w", window_command_target(*this),
                          {"-A", "--", name})),
               name);
}

expected<void, CommandFailure> Window::set_option(std::string_view name,
                                                  std::string_view value) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not provide window-scoped options")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest command =
      scoped("set-option", "-w", window_command_target(*this), {"--", name});
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return effect(run(command));
}

expected<void, CommandFailure> Window::unset_option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux does not provide window-scoped options")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run(
      scoped("set-option", "-w", window_command_target(*this), {"-u", "--", name})));
}

LIBTMUX_NAMESPACE_END
