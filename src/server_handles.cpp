#include "libtmux/batch.hpp"
#include "libtmux/error.hpp"
#include "libtmux/format.hpp"
#include "libtmux/server.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "acquire.hpp"
#include "backend.hpp"
#include "deadline.hpp"
#include "environment.hpp"
#include "path.hpp"
#include "psmux.hpp"
#include "support_capabilities.hpp"
#include "support_commands.hpp"
#include "support_versions.hpp"

#include "server_internal.hpp"

LIBTMUX_NAMESPACE_BEGIN

using detail::server_internal::applied;
using detail::server_internal::refuses_feature;
using detail::server_internal::run_with_policy;
using detail::server_internal::show_options_table;
using detail::server_internal::unsupported_psmux_state;

expected<std::vector<Buffer>, CommandFailure> ServerBuffers::list() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  return detail::list_entities<Buffer>(backend_, {"list-buffers"});
}

expected<void, CommandFailure>
ServerBuffers::load(std::string_view name, const std::filesystem::path& from) const {
  if (name.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a buffer needs a name"});
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  return applied(run_with_policy(backend_, {"load-buffer", "-b", std::string{name},
                                            "--", libtmux_path::command_string(from)}));
}

expected<void, CommandFailure>
ServerBuffers::save(std::string_view name, const std::filesystem::path& to) const {
  if (name.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a buffer needs a name"});
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
#if defined(_WIN32)
  static_cast<void>(to);
  return unexpected(unsupported_psmux_state("buffer files"));
#else
  const auto refuse = [](std::string diagnostic) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(diagnostic)});
  };
  const auto spelling = libtmux_path::command_string(to);
  if (spelling.empty() || spelling == "-" || spelling.find('\0') != std::string::npos) {
    return refuse("a buffer destination needs a local file path");
  }
  std::error_code error;
  const auto destination = std::filesystem::absolute(to, error);
  if (error) {
    return refuse("could not resolve the buffer destination: " + error.message());
  }
  struct OpenFile final {
    int descriptor;
    ~OpenFile() {
      if (descriptor >= 0) {
        ::close(descriptor);
      }
    }
  };
  OpenFile file{
      ::open(destination.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)};
  const bool created = file.descriptor >= 0;
  if (file.descriptor < 0 && errno == EEXIST) {
    file.descriptor =
        ::open(destination.c_str(), O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  }
  if (file.descriptor < 0) {
    return refuse("could not open the buffer destination: " +
                  std::error_code{errno, std::generic_category()}.message());
  }
  const auto discard_created = [&] {
    struct stat held {};
    struct stat present {};
    if (created && ::fstat(file.descriptor, &held) == 0 &&
        ::lstat(destination.c_str(), &present) == 0 && held.st_dev == present.st_dev &&
        held.st_ino == present.st_ino) {
      ::unlink(destination.c_str());
    }
  };
  struct stat metadata {};
  if (::fstat(file.descriptor, &metadata) != 0) {
    const auto reason = std::error_code{errno, std::generic_category()}.message();
    discard_created();
    return refuse("could not inspect the buffer destination: " + reason);
  }
  if (!S_ISREG(metadata.st_mode)) {
    return refuse("the buffer destination is not a regular file");
  }
  const auto saved =
      applied(run_with_policy(backend_, {"save-buffer", "-b", std::string{name}, "--",
                                         escape_literal(destination.string())}));
  if (!saved.has_value() && (saved.error().delivery == DeliveryStatus::not_started ||
                             saved.error().delivery == DeliveryStatus::replied)) {
    discard_created();
  }
  return saved;
#endif
}

namespace {

// A key table has to survive being printed by `list-keys`, which prints the
// name unquoted with whitespace-separated columns around it.
//
// Only the table. An empty or unknown key is tmux's to refuse, and it does —
// `unknown key:` at a non-zero status, with nothing created — so a check
// here would only repeat it a round trip earlier.
expected<void, CommandFailure> usable_table(std::string_view table) {
  const auto refuse = [](std::string diagnostic) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::move(diagnostic)});
  };
  if (table.empty()) {
    return refuse("a key table name cannot be empty");
  }
  if (table.find_first_of(" \t\n\r\f\v") != std::string_view::npos) {
    return refuse("a key table name cannot contain whitespace: tmux lists it "
                  "unquoted, and the listing could not be read back");
  }
  return {};
}

template <typename Part>
expected<void, CommandFailure>
bind_key_impl(const std::shared_ptr<const detail::Backend>& backend,
              std::string_view table, std::string_view key,
              std::span<const Part> command, BindKeyOptions options) {
  if (const auto usable = usable_table(table); !usable.has_value()) {
    return unexpected(usable.error());
  }
  if (command.empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "a binding needs a command to run"});
  }
  if (refuses_feature(backend, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("key bindings"));
  }
  std::vector<std::string> argv{"bind-key"};
  argv.reserve(command.size() + 6U);
  if (options.repeatable) {
    argv.emplace_back("-r");
  }
  argv.emplace_back("-T");
  argv.emplace_back(table);
  argv.emplace_back("--");
  argv.emplace_back(key);
  for (const Part& part : command) {
    argv.emplace_back(part);
  }
  return applied(run_with_policy(backend, argv));
}

} // namespace

expected<void, CommandFailure>
ServerKeys::bind(std::string_view table, std::string_view key,
                 std::span<const std::string_view> command,
                 BindKeyOptions options) const {
  return bind_key_impl(backend_, table, key, command, options);
}

expected<void, CommandFailure> ServerKeys::bind(std::string_view table,
                                                std::string_view key,
                                                std::span<const std::string> command,
                                                BindKeyOptions options) const {
  return bind_key_impl(backend_, table, key, command, options);
}

expected<void, CommandFailure> ServerKeys::unbind(std::string_view table,
                                                  std::string_view key) const {
  if (const auto usable = usable_table(table); !usable.has_value()) {
    return unexpected(usable.error());
  }
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("key bindings"));
  }
  std::vector<std::string> argv{"unbind-key", "-T", std::string{table}};
  argv.emplace_back("--");
  argv.emplace_back(key);
  return applied(run_with_policy(backend_, argv));
}

expected<void, CommandFailure>
ServerOptions::source_file(const std::filesystem::path& file) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("configuration state"));
  }
  return applied(run_with_policy(
      backend_, {"source-file", "--", libtmux_path::command_string(file)}));
}

expected<void, CommandFailure>
ServerOptions::check_file(const std::filesystem::path& file) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(CommandFailure{
        .kind = FailureKind::unsupported,
        .delivery = DeliveryStatus::not_started,
        .exit_code = 0,
        .diagnostic =
            "psmux cannot check a source file without executing its commands"});
  }
  return applied(run_with_policy(
      backend_, {"source-file", "-n", "--", libtmux_path::command_string(file)}));
}

expected<void, CommandFailure> ServerBuffers::set(std::string_view name,
                                                  std::string_view data) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("buffers"));
  }
  std::vector<std::string> command{"set-buffer"};
  if (!name.empty()) {
    command.emplace_back("-b");
    command.emplace_back(name);
  }
  // `--` first: buffer text beginning with a dash is text, not a flag.
  command.emplace_back("--");
  command.emplace_back(data);
  return applied(run_with_policy(backend_, command));
}

expected<std::vector<OptionEntry>, CommandFailure>
ServerOptions::list(std::string_view target) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("session option context"));
  }
  return show_options_table(backend_, {"show-options", "-A"}, target);
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::server() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("server options"));
  }
  return show_options_table(backend_, {"show-options", "-s"}, {});
}

expected<void, CommandFailure> ServerOptions::set_server(std::string_view name,
                                                         std::string_view value) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("server options"));
  }
  CommandRequest command{"set-option", "-s", "--", std::string{name}};
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return applied(run_with_policy(backend_, command));
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::global() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global options"));
  }
  return show_options_table(backend_, {"show-options", "-g"}, {});
}

expected<void, CommandFailure> ServerOptions::set_global(std::string_view name,
                                                         std::string_view value) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global options"));
  }
  CommandRequest command{"set-option", "-g", "--", std::string{name}};
  command.push_back(CommandArgument::sensitive(std::string{value}));
  return applied(run_with_policy(backend_, command));
}

expected<std::vector<OptionEntry>, CommandFailure>
ServerOptions::hooks(std::string_view target) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("session hook context"));
  }
  return show_options_table(backend_, {"show-hooks"}, target);
}

expected<std::vector<OptionEntry>, CommandFailure> ServerOptions::global_hooks() const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global hooks"));
  }
  return show_options_table(backend_, {"show-hooks", "-g"}, {});
}

expected<void, CommandFailure>
ServerOptions::set_global_hook(std::string_view name, std::string_view command) const {
  if (refuses_feature(backend_, ServerFeature::server_state)) {
    return unexpected(unsupported_psmux_state("global hooks"));
  }
  CommandRequest request{"set-hook", "-g", "--", std::string{name}};
  request.push_back(CommandArgument::sensitive(std::string{command}));
  return applied(run_with_policy(backend_, request));
}

expected<std::vector<EnvironmentEntry>, CommandFailure>
ServerEnvironment::list() const {
  auto output = run_with_policy(backend_, {"show-environment", "-g"});
  if (!output.has_value()) {
    return unexpected(output.error());
  }
  std::vector<EnvironmentEntry> entries;
  std::size_t start = 0;
  while (start < output->size()) {
    const auto stop = output->find('\n', start);
    const std::string_view line{output->data() + start,
                                (stop == std::string::npos ? output->size() : stop) -
                                    start};
    start = stop == std::string::npos ? output->size() : stop + 1;
    if (line.empty()) {
      continue;
    }
    const auto equals = line.find('=');
    // Bound names may start with '-'; only entries without '=' are removed.
    if (line.front() == '-' && equals == std::string_view::npos) {
      entries.push_back(
          EnvironmentEntry{.name = std::string{line.substr(1)}, .value = std::nullopt});
      continue;
    }
    if (equals == std::string_view::npos) {
      // tmux prints no such line; keeping it as a bound name rather than
      // dropping it means an unexpected shape is visible instead of missing.
      entries.push_back(
          EnvironmentEntry{.name = std::string{line}, .value = std::string{}});
      continue;
    }
    entries.push_back(EnvironmentEntry{.name = std::string{line.substr(0, equals)},
                                       .value = std::string{line.substr(equals + 1)}});
  }
  return entries;
}

expected<void, CommandFailure> ServerEnvironment::set(std::string_view name,
                                                      std::string_view value) const {
  return applied(run_with_policy(backend_, {"set-environment", "-g", "--",
                                            std::string{name}, std::string{value}}));
}

expected<void, CommandFailure> ServerEnvironment::unset(std::string_view name) const {
  return applied(run_with_policy(
      backend_, {"set-environment", "-g", "-u", "--", std::string{name}}));
}

expected<void, CommandFailure> ServerEnvironment::remove(std::string_view name) const {
  return applied(run_with_policy(
      backend_, {"set-environment", "-g", "-r", "--", std::string{name}}));
}

expected<ServerSnapshot, CommandFailure> Server::snapshot() const {
  auto listed_sessions = sessions();
  if (!listed_sessions.has_value()) {
    return unexpected(listed_sessions.error());
  }
  auto listed_windows = windows();
  if (!listed_windows.has_value()) {
    return unexpected(listed_windows.error());
  }
  auto listed_panes = panes();
  if (!listed_panes.has_value()) {
    return unexpected(listed_panes.error());
  }
  return ServerSnapshot{std::move(*listed_sessions), std::move(*listed_windows),
                        std::move(*listed_panes)};
}

std::optional<Session> ServerSnapshot::session(const SessionId& id) const {
  for (const Session& entry : sessions_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Window> ServerSnapshot::window(const WindowId& id) const {
  for (const Window& entry : windows_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::pane(const PaneId& id) const {
  for (const Pane& entry : panes_) {
    if (entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::vector<Window> ServerSnapshot::windows_of(const Session& session) const {
  return windows_of(session.id());
}

std::vector<Window> ServerSnapshot::windows_of(const SessionId& session_id) const {
  std::vector<Window> result;
  for (const Window& entry : windows_) {
    if (entry.session_id() == session_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const Session& session) const {
  return panes_of(session.id());
}

std::vector<Pane> ServerSnapshot::panes_of(const SessionId& session_id) const {
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.session_id() == session_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const Window& window) const {
  const SessionId owner = window.session_id();
  const WindowId id = window.id();
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.session_id() == owner && entry.window_id() == id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::vector<Pane> ServerSnapshot::panes_of(const WindowId& window_id) const {
  std::vector<Pane> result;
  for (const Pane& entry : panes_) {
    if (entry.window_id() == window_id) {
      result.push_back(entry);
    }
  }
  return result;
}

std::optional<Session> ServerSnapshot::session_of(const Window& window) const {
  return session(window.session_id());
}

std::optional<Session> ServerSnapshot::session_of(const Pane& pane) const {
  return session(pane.session_id());
}

std::optional<Window> ServerSnapshot::window_of(const Pane& pane) const {
  const SessionId owner = pane.session_id();
  const WindowId id = pane.window_id();
  for (const Window& entry : windows_) {
    if (entry.session_id() == owner && entry.id() == id) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Window> ServerSnapshot::active_window_of(const Session& session) const {
  const SessionId owner = session.id();
  for (const Window& entry : windows_) {
    if (entry.session_id() == owner && entry.active()) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::active_pane_of(const Window& window) const {
  const SessionId owner = window.session_id();
  const WindowId id = window.id();
  for (const Pane& entry : panes_) {
    if (entry.session_id() == owner && entry.window_id() == id && entry.active()) {
      return entry;
    }
  }
  return std::nullopt;
}

std::optional<Pane> ServerSnapshot::active_pane_of(const Session& session) const {
  const auto active_window = active_window_of(session);
  if (!active_window.has_value()) {
    return std::nullopt;
  }
  return active_pane_of(*active_window);
}

LIBTMUX_NAMESPACE_END
