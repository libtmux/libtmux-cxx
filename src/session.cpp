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
#if defined(_WIN32)
using detail::entities::unsupported;
#endif

// --- Session ---------------------------------------------------------------

expected<std::vector<Window>, CommandFailure> Session::windows() const {
  return detail::list_entities<Window>(
      backend(), {"list-windows", "-t", session_target(*this)}, session_route(*this));
}

expected<std::vector<Pane>, CommandFailure> Session::panes() const {
  return detail::list_entities<Pane>(backend(),
                                     {"list-panes", "-s", "-t", session_target(*this)},
                                     session_route(*this));
}

expected<Window, CommandFailure> Session::active_window() const {
  return detail::describe<Window>(backend(), session_target(*this), {},
                                  session_route(*this));
}

expected<Pane, CommandFailure> Session::active_pane() const {
  return detail::describe<Pane>(backend(), session_target(*this), {},
                                session_route(*this));
}

namespace {

expected<Window, CommandFailure> moved(const Session& session,
                                       expected<std::string, CommandFailure> ran,
                                       std::string_view action) {
  if (!ran.has_value()) {
    return unexpected(ran.error());
  }
  auto window = session.active_window();
  if (!window.has_value()) {
    return unexpected(after_selection_failure(std::move(window.error()), action));
  }
  return window;
}

} // namespace

expected<Window, CommandFailure> Session::select_next_window() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically target session navigation")) {
    return unexpected(std::move(*refusal));
  }
  return moved(*this, run({"next-window", "-t", session_target(*this)}), "next-window");
}

expected<Window, CommandFailure> Session::select_previous_window() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically target session navigation")) {
    return unexpected(std::move(*refusal));
  }
  return moved(*this, run({"previous-window", "-t", session_target(*this)}),
               "previous-window");
}

expected<Window, CommandFailure> Session::select_last_window() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically target session navigation")) {
    return unexpected(std::move(*refusal));
  }
  return moved(*this, run({"last-window", "-t", session_target(*this)}), "last-window");
}

expected<Window, CommandFailure> Session::new_window(std::string_view name) const {
  return new_window(NewWindowOptions{.name = std::string{name}});
}

expected<Window, CommandFailure> Session::new_window(NewWindowOptions options) const {
  if (!options.name.has_value() || options.name->empty()) {
    return unexpected(rejected("window name is empty"));
  }
  if (auto refusal =
          refused(ServerFeature::window_creation,
                  "psmux can report a failed new-window as an existing window")) {
    return unexpected(std::move(*refusal));
  }
  const std::string_view window_name = *options.name;
  if (backend() != nullptr) {
    if (auto invalid =
            detail::refuse_name_on_exact_37(*backend(), window_name, "window")) {
      return unexpected(std::move(*invalid));
    }
  }
  std::string target = session_target(*this);
  if (options.index.has_value()) {
    target += ":" + std::to_string(*options.index);
  }
  CommandRequest command{"new-window", "-t", std::move(target),
                         "-P",         "-n", escape_literal(window_name)};
  if (!options.focus) {
    command.emplace_back("-d");
  }
  if (options.after_current) {
    command.emplace_back("-a");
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
    // Positional, so it goes last and after `--`: a command beginning with a
    // dash is data here, not a flag of new-window.
    command.emplace_back("--");
    command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
  }
  return detail::one_entity<Window>(backend(), std::move(command),
                                    detail::FormatArgument::flag, window_name, {},
                                    session_route(*this));
}

expected<void, CommandFailure> Session::rename(std::string_view name) const {
  if (name.empty()) {
    return unexpected(rejected("session name is empty"));
  }
#if defined(_WIN32)
  if (auto invalid = libtmux_psmux::invalid_session_name(name); invalid.has_value()) {
    return unexpected(rejected(std::move(*invalid)));
  }
  return unexpected(unsupported(
      "psmux cannot atomically prevent rename-session from replacing a session"));
#else
  if (backend() != nullptr) {
    if (auto invalid = detail::refuse_name_on_exact_37(*backend(), name, "session")) {
      return unexpected(std::move(*invalid));
    }
  }
  std::vector<std::string> command{"rename-session", "-t", session_target(*this)};
  command.emplace_back("--");
  command.push_back(escape_literal(name));
  return effect(run(command));
#endif
}

expected<void, CommandFailure> Session::kill() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot atomically kill a captured session")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"kill-session", "-t", session_target(*this)}));
}

expected<Session, CommandFailure> Session::refresh() const {
  return detail::describe<Session>(
      backend(), session_target(*this),
      detail::EntityFieldAccess::read(*this, Session::Field::id), session_route(*this));
}

expected<std::vector<OptionEntry>, CommandFailure> Session::options() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically read session options")) {
    return unexpected(std::move(*refusal));
  }
  return listed(run(scoped("show-options", {}, session_target(*this), {"-A"})));
}

expected<OptionEntry, CommandFailure> Session::option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically read a session option")) {
    return unexpected(std::move(*refusal));
  }
  return named(
      run(scoped("show-options", {}, session_target(*this), {"-A", "--", name})), name);
}

expected<void, CommandFailure> Session::set_option(std::string_view name,
                                                   std::string_view value) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically set a session option")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest command =
      scoped("set-option", {}, session_target(*this), {"--", name});
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return effect(run(command));
}

expected<void, CommandFailure> Session::unset_option(std::string_view name) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically unset a session option")) {
    return unexpected(std::move(*refusal));
  }
  return effect(
      run(scoped("set-option", {}, session_target(*this), {"-u", "--", name})));
}

expected<std::string, CommandFailure> Session::expand(std::string_view format) const {
  return detail::expand_format<Session>(
      backend(), session_target(*this), format,
      detail::EntityFieldAccess::read(*this, Session::Field::id), session_route(*this));
}

expected<void, CommandFailure> Session::show_message(std::string_view text) const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely preserve a session message")) {
    return unexpected(std::move(*refusal));
  }
  std::vector<std::string> command{"display-message", "-t", session_target(*this)};
  detail::append_display_message_text(command, std::string{text});
  return effect(run(command));
}

expected<AttachCommand, CommandFailure> Session::attach_command() const {
  if (backend() == nullptr) {
    return unexpected(detail::disconnected());
  }
  auto prepared = backend()->prepare_attach(
      detail::EntityFieldAccess::read(*this, Session::Field::id));
  if (!prepared.has_value()) {
    return unexpected(std::move(prepared.error()));
  }
  auto state = std::make_shared<const AttachCommand::State>(std::move(prepared->argv),
                                                            std::move(prepared->route));
  return AttachCommand{std::move(state)};
}

expected<void, CommandFailure> Session::detach_clients() const {
  if (auto refusal = refused(ServerFeature::captured_mutation,
                             "psmux cannot safely route detach-client")) {
    return unexpected(std::move(*refusal));
  }
  return effect(run({"detach-client", "-s", session_target(*this)}));
}

expected<std::vector<OptionEntry>, CommandFailure> Session::hooks() const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically read session hooks")) {
    return unexpected(std::move(*refusal));
  }
  auto hooks = listed(run({"show-hooks", "-t", session_target(*this)}));
  return hooks;
}

expected<void, CommandFailure> Session::set_hook(std::string_view name,
                                                 std::string_view command) const {
  if (auto refusal = refused(ServerFeature::server_state,
                             "psmux cannot atomically set a session hook")) {
    return unexpected(std::move(*refusal));
  }
  CommandRequest request{"set-hook", "-t", session_target(*this), "--",
                         std::string{name}};
  request.push_back(CommandArgument::sensitive(std::string{command}));
  return effect(run(request));
}

LIBTMUX_NAMESPACE_END
