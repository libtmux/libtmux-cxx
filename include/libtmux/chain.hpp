#pragma once

// Compose several tmux commands as one fail-fast group.
//
// Each step validates its arguments as it is added, stopping at the first
// validation failure so a later valid step cannot mask it.

#include <concepts>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "libtmux/abi.hpp"
#include "libtmux/batch.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/format.hpp"
#include "libtmux/keys.hpp"
#include "libtmux/target.hpp"

LIBTMUX_NAMESPACE_BEGIN

/// Several commands built up and sent as one fail-fast tmux invocation.
class Chain {
public:
  Chain& new_session(std::string_view name, bool detached = true) {
    const auto target = session_target(name);
    if (!target.has_value()) {
      return fail("session name cannot address itself");
    }
    CommandRequest command{"new-session", "-s", escape_literal(*target)};
    if (detached) {
      command.emplace_back("-d");
    }
    return add(std::move(command));
  }

  Chain& new_session(NewSessionOptions options) {
    if (!options.name.has_value() || options.name->empty()) {
      return fail("session name is empty");
    }
    const auto target = session_target(*options.name);
    if (!target.has_value()) {
      return fail("session name cannot address itself");
    }
    CommandRequest command{"new-session", "-d", "-s", escape_literal(*target)};
    if (options.first_window_name.has_value() && !options.first_window_name->empty()) {
      command.emplace_back("-n");
      command.push_back(escape_literal(*options.first_window_name));
    }
    if (options.start_directory.has_value() && !options.start_directory->empty()) {
      command.emplace_back("-c");
      command.push_back(escape_literal(*options.start_directory));
    }
    if (options.width.has_value()) {
      command.emplace_back("-x");
      command.push_back(std::to_string(*options.width));
    }
    if (options.height.has_value()) {
      command.emplace_back("-y");
      command.push_back(std::to_string(*options.height));
    }
    if (!append_environment(command, options.environment)) {
      return *this;
    }
    if (options.shell_command.has_value() && !options.shell_command->empty()) {
      command.emplace_back("--");
      command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
    }
    return add(std::move(command));
  }

  template <std::convertible_to<std::string_view> Name>
  Chain& new_window(std::string_view session, Name&& name) {
    const std::string_view window_name{name};
    const auto target = session_target(session);
    if (!target.has_value()) {
      return fail("session name cannot address itself");
    }
    if (!path_component(window_name).has_value()) {
      return fail("window name cannot address itself");
    }
    return add(CommandRequest{"new-window", "-t", *target, "-n",
                              escape_literal(window_name), "-d"});
  }

  template <std::convertible_to<std::string_view> Name>
  Chain& new_window(const SessionId& session, Name&& name) {
    if (!valid_typed_id(session.value(), '$')) {
      return fail("invalid SessionId: " + session.str());
    }
    return new_window(session.value(), std::string_view{name});
  }

  Chain& new_window(std::string_view session, NewWindowOptions options) {
    const auto base = session_target(session);
    if (!base.has_value()) {
      return fail("session name cannot address itself");
    }
    if (!options.name.has_value() || options.name->empty()) {
      return fail("window name is empty");
    }
    const std::string_view name = *options.name;
    if (!path_component(name).has_value()) {
      return fail("window name cannot address itself");
    }
    std::string target = *base;
    if (options.index.has_value()) {
      target += ":" + std::to_string(*options.index);
    }
    CommandRequest command{"new-window", "-t", std::move(target), "-n",
                           escape_literal(name)};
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
    if (!append_environment(command, options.environment)) {
      return *this;
    }
    if (options.shell_command.has_value() && !options.shell_command->empty()) {
      command.emplace_back("--");
      command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
    }
    return add(std::move(command));
  }

  Chain& new_window(const SessionId& session, NewWindowOptions options) {
    if (!valid_typed_id(session.value(), '$')) {
      return fail("invalid SessionId: " + session.str());
    }
    return new_window(session.value(), std::move(options));
  }

  template <std::convertible_to<std::string_view> WindowName>
  Chain& split_window(std::string_view session, WindowName&& window) {
    const auto target = window_target(session, std::string_view{window});
    if (!target.has_value()) {
      return fail("window target cannot be addressed");
    }
    return add(CommandRequest{"split-window", "-t", *target, "-d"});
  }

  Chain& split_window(std::string_view target, SplitOptions options = {}) {
    if (!valid_target(target)) {
      return fail("invalid target");
    }
    if (options.percentage.has_value() &&
        (*options.percentage < 1 || *options.percentage > 100)) {
      return fail("a percentage of the window is between 1 and 100");
    }
    CommandRequest command{"split-window", "-t", std::string{target}};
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
    if (!append_environment(command, options.environment)) {
      return *this;
    }
    if (options.shell_command.has_value() && !options.shell_command->empty()) {
      command.emplace_back("--");
      command.push_back(CommandArgument::sensitive(std::move(*options.shell_command)));
    }
    return add(std::move(command));
  }

  Chain& split_window(const WindowId& window, SplitOptions options = {}) {
    if (!valid_typed_id(window.value(), '@')) {
      return fail("invalid WindowId: " + window.str());
    }
    return split_window(window.value(), std::move(options));
  }

  Chain& split_window(const PaneId& pane, SplitOptions options = {}) {
    if (!valid_typed_id(pane.value(), '%')) {
      return fail("invalid PaneId: " + pane.str());
    }
    return split_window(pane.value(), std::move(options));
  }

  /// Literal text, never interpreted as key names or formats.
  Chain& send_text(std::string_view target, std::string_view text) {
    if (!valid_target(target)) {
      return fail("invalid target");
    }
    const auto arguments = literal_arguments(text);
    if (!arguments.has_value()) {
      return fail("text to send is empty");
    }
    CommandRequest command{"send-keys", "-t", std::string{target}};
    for (const std::string& argument : *arguments) {
      command.emplace_back(argument);
    }
    return add(std::move(command));
  }

  Chain& send_text(const PaneId& pane, std::string_view text) {
    if (!valid_typed_id(pane.value(), '%')) {
      return fail("invalid PaneId: " + pane.str());
    }
    return send_text(pane.value(), text);
  }

  Chain& send_key(std::string_view target, std::string_view key) {
    if (!valid_target(target)) {
      return fail("invalid target");
    }
    if (!is_key_name(key)) {
      return fail("unknown key name: " + std::string{key});
    }
    return add(
        CommandRequest{"send-keys", "-t", std::string{target}, std::string{key}});
  }

  Chain& send_key(const PaneId& pane, std::string_view key) {
    if (!valid_typed_id(pane.value(), '%')) {
      return fail("invalid PaneId: " + pane.str());
    }
    return send_key(pane.value(), key);
  }

  /// Literal text (when non-empty) followed by `Enter`, matching
  /// `Pane::send_line`.
  Chain& send_line(std::string_view target, std::string_view line) {
    if (!valid_target(target)) {
      return fail("invalid target");
    }
    if (!line.empty()) {
      const auto arguments = literal_arguments(line);
      if (!arguments.has_value()) {
        return fail("invalid literal text");
      }
      CommandRequest literal{"send-keys", "-t", std::string{target}};
      for (const std::string& argument : *arguments) {
        literal.emplace_back(argument);
      }
      add(std::move(literal));
    }
    return add(CommandRequest{"send-keys", "-t", std::string{target}, "Enter"});
  }

  Chain& send_line(const PaneId& pane, std::string_view line) {
    if (!valid_typed_id(pane.value(), '%')) {
      return fail("invalid PaneId: " + pane.str());
    }
    return send_line(pane.value(), line);
  }

  /// Escape hatch for a command the typed steps do not cover.
  Chain& command(std::vector<std::string> argv) {
    return add(CommandRequest{std::move(argv)});
  }

  [[nodiscard]] bool valid() const noexcept { return error_.empty(); }
  [[nodiscard]] const std::string& error() const noexcept { return error_; }
  [[nodiscard]] const CommandBatch& batch() const noexcept { return batch_; }

private:
  [[nodiscard]] static bool valid_target(std::string_view target) noexcept {
    if (target.empty()) {
      return false;
    }
    bool saw_non_space = false;
    for (const char byte : target) {
      const auto value = static_cast<unsigned char>(byte);
      if (value < 0x20U || value == 0x7FU) {
        return false;
      }
      if (byte != ' ') {
        saw_non_space = true;
      }
    }
    return saw_non_space;
  }

  [[nodiscard]] static bool valid_typed_id(std::string_view value,
                                           char prefix) noexcept {
    return detail::is_typed_id(value, prefix);
  }

  bool append_environment(
      CommandRequest& command,
      const std::vector<std::pair<std::string, std::string>>& variables) {
    for (const auto& [name, value] : variables) {
      if (name.empty() || name.find('=') != std::string::npos) {
        fail("an environment variable name cannot be empty or hold an '='");
        return false;
      }
      command.emplace_back("-e");
      std::string assignment;
      assignment.reserve(name.size() + 1U + value.size());
      assignment.append(name);
      assignment.push_back('=');
      assignment.append(value);
      command.push_back(CommandArgument::sensitive_range(
          std::move(assignment), name.size() + 1U, value.size()));
    }
    return true;
  }

  Chain& add(CommandRequest command) {
    if (error_.empty() && !batch_.add(std::move(command))) {
      error_ = "empty command";
    }
    return *this;
  }

  Chain& fail(std::string reason) {
    if (error_.empty()) {
      error_ = std::move(reason);
    }
    return *this;
  }

  CommandBatch batch_;
  std::string error_;
};

LIBTMUX_NAMESPACE_END
