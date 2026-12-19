#include "environment_value.hpp"
#include "libtmux_consumers/mcp.hpp"
#include "row_fields.hpp"
#include "tool_support.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "libtmux/capture.hpp"
#include "libtmux/format.hpp"
#include "libtmux/keys.hpp"
#include "libtmux/server.hpp"
#include "libtmux/snapshot.hpp"
#include "libtmux/version.hpp"
#include "pane_echo.hpp"
#include "pane_input.hpp"
#include "support_capabilities.hpp"
#include "wait_for_text.hpp"

#if !defined(_WIN32)
#include <unistd.h>
#endif

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace libtmux::mcp {
namespace {

using namespace std::chrono_literals;

struct Field {
  Parameter parameter;
  std::set<Sink> sinks;
};

void append_json_string(std::string_view value, std::string& output) {
  constexpr std::string_view hex = "0123456789abcdef";
  output.push_back('"');
  for (const char byte : value) {
    const auto character = static_cast<unsigned char>(byte);
    switch (character) {
    case '"':
      output += "\\\"";
      break;
    case '\\':
      output += "\\\\";
      break;
    case '\b':
      output += "\\b";
      break;
    case '\f':
      output += "\\f";
      break;
    case '\n':
      output += "\\n";
      break;
    case '\r':
      output += "\\r";
      break;
    case '\t':
      output += "\\t";
      break;
    default:
      if (character < 0x20U) {
        output += "\\u00";
        output.push_back(hex[character >> 4U]);
        output.push_back(hex[character & 0x0FU]);
      } else {
        output.push_back(static_cast<char>(character));
      }
    }
  }
  output.push_back('"');
}

void append_json(const StructuredValue& value, std::string& output) {
  std::visit(
      [&](const auto& item) {
        using Item = std::decay_t<decltype(item)>;
        if constexpr (std::same_as<Item, std::nullptr_t>) {
          output += "null";
        } else if constexpr (std::same_as<Item, bool>) {
          output += item ? "true" : "false";
        } else if constexpr (std::same_as<Item, std::int64_t>) {
          std::array<char, 32> digits{};
          const auto converted =
              std::to_chars(digits.data(), digits.data() + digits.size(), item);
          output.append(digits.data(), converted.ptr);
        } else if constexpr (std::same_as<Item, std::string>) {
          append_json_string(item, output);
        } else if constexpr (std::same_as<Item, StructuredValue::Array>) {
          output.push_back('[');
          bool first = true;
          for (const StructuredValue& nested : item) {
            if (!first) {
              output.push_back(',');
            }
            first = false;
            append_json(nested, output);
          }
          output.push_back(']');
        } else {
          output.push_back('{');
          bool first = true;
          for (const auto& [key, nested] : item) {
            if (!first) {
              output.push_back(',');
            }
            first = false;
            append_json_string(key, output);
            output.push_back(':');
            append_json(nested, output);
          }
          output.push_back('}');
        }
      },
      value.value);
}

[[nodiscard]] std::string serialize_json(const StructuredValue& value) {
  std::string output;
  append_json(value, output);
  return output;
}

[[nodiscard]] StructuredValue nested_result(const ToolOutput& answer) {
  StructuredValue structured{answer.structured};
  const std::string text = serialize_json(structured);
  return StructuredValue::Object{
      {"content", StructuredValue::Array{StructuredValue::Object{{"text", text},
                                                                 {"type", "text"}}}},
      {"isError", false},
      {"structuredContent", std::move(structured)},
  };
}

[[nodiscard]] StructuredValue nested_error(std::string_view message) {
  return StructuredValue::Object{
      {"content", StructuredValue::Array{StructuredValue::Object{{"text", message},
                                                                 {"type", "text"}}}},
      {"isError", true},
  };
}

[[nodiscard]] Field
field(std::string name, std::string description, InputSink type, bool required = true,
      ArgumentType argument_type = ArgumentType::string,
      std::optional<long long> minimum = {}, std::optional<long long> maximum = {},
      std::optional<std::size_t> maximum_length = {},
      NestedAuthority nested = NestedAuthority::none,
      InputControl control = InputControl::none,
      std::vector<std::string> allowed_values = {}, bool allow_empty = false,
      std::optional<StructuredValue> default_value = {}) {
  std::set<Sink> sinks{Sink{type, nested, control}};
  if (type == InputSink::tmux_format && control == InputControl::double_hash_once) {
    sinks.insert(
        Sink{InputSink::tmux_state, NestedAuthority::none, InputControl::none});
  } else if (type == InputSink::tmux_format &&
             control == InputControl::validated_variable_name) {
    sinks.insert(
        Sink{InputSink::tmux_lookup, NestedAuthority::none, InputControl::none});
  }
  return Field{.parameter = {.name = std::move(name),
                             .description = std::move(description),
                             .type = argument_type,
                             .required = required,
                             .minimum = minimum,
                             .maximum = maximum,
                             .maximum_length = maximum_length,
                             .allowed_values = std::move(allowed_values),
                             .allow_empty = allow_empty,
                             .default_value = std::move(default_value)},
               .sinks = std::move(sinks)};
}

[[nodiscard]] Field send_key_operations_field() {
  return Field{
      .parameter = {.name = "operations",
                    .description = "One to sixty-four ordered pane-input operations.",
                    .type = ArgumentType::send_key_operations,
                    .required = true,
                    .minimum = std::nullopt,
                    .maximum = std::nullopt,
                    .maximum_length = std::nullopt,
                    .allowed_values = {}},
      .sinks = {Sink{InputSink::tmux_lookup, NestedAuthority::none},
                Sink{InputSink::pane_input, NestedAuthority::unrestricted}},
  };
}

[[nodiscard]] ToolDefinition
make_tool(std::string name, std::string title, Toolset toolset, ProcessReach reach,
          std::set<Effect> effects, std::set<OutputClass> outputs, bool secrets,
          bool untrusted, ToolAnnotations annotations, std::vector<Field> fields,
          OutputShape output_shape, Handler handler, std::string_view description,
          bool amplifies_future_input = false,
          std::set<std::string, std::less<>> nested_tools = {}) {
  ToolDefinition tool{.name = std::move(name),
                      .title = std::move(title),
                      .description = {},
                      .toolset = toolset,
                      .authority = {.process_reach = reach,
                                    .effects = std::move(effects),
                                    .output_classes = std::move(outputs),
                                    .may_expose_secrets = secrets,
                                    .may_return_untrusted_content = untrusted,
                                    .amplifies_future_input = amplifies_future_input,
                                    .input_sinks = {},
                                    .nested_tools = std::move(nested_tools)},
                      .annotations = annotations,
                      .schema = {.input = {}, .output = output_shape},
                      .handler = std::move(handler)};
  // The tool's own sentence leads, so a client showing only the first
  // sentence shows what is unique about this tool; the shared authority
  // disclosure follows rather than opens.
  tool.description = std::string{description};
  const std::string_view opener =
      detail::controlled_opener(tool.toolset, tool.authority.process_reach,
                                tool.authority.output_classes, tool.authority.effects);
  if (!tool.description.empty()) {
    tool.description.push_back(' ');
  }
  tool.description.append(opener);
  for (Field& item : fields) {
    tool.authority.input_sinks.emplace(item.parameter.name, std::move(item.sinks));
    tool.schema.input.push_back(std::move(item.parameter));
  }
  return tool;
}

[[nodiscard]] const std::string& required(const FlatArguments& arguments,
                                          std::string_view name) {
  return arguments.find(name)->second;
}

[[nodiscard]] std::string optional(const FlatArguments& arguments,
                                   std::string_view name) {
  const auto found = arguments.find(name);
  return found == arguments.end() ? std::string{} : found->second;
}

[[nodiscard]] long long integer(const FlatArguments& arguments, std::string_view name,
                                long long fallback = 0) {
  const auto found = arguments.find(name);
  if (found == arguments.end()) {
    return fallback;
  }
  long long value = fallback;
  static_cast<void>(std::from_chars(
      found->second.data(), found->second.data() + found->second.size(), value));
  return value;
}

[[nodiscard]] bool boolean(const FlatArguments& arguments, std::string_view name,
                           bool fallback = false) {
  const auto found = arguments.find(name);
  return found == arguments.end() ? fallback : found->second == "true";
}

[[nodiscard]] ToolResult failure(const CommandFailure& error) {
  return libtmux::unexpected(detail::tmux_error(error));
}

[[nodiscard]] ToolResult changed(std::string_view key, std::string_view id) {
  return detail::output({{std::string{key}, id}, {"changed", StructuredValue{true}}});
}

[[nodiscard]] StructuredValue::Array
pane_target_ids(const std::vector<std::string>& pane_ids) {
  StructuredValue::Array targets;
  targets.reserve(pane_ids.size());
  for (const std::string& pane_id : pane_ids) {
    targets.emplace_back(pane_id);
  }
  return targets;
}

[[nodiscard]] std::string shell_command_nonce() {
  constexpr std::string_view digits{"0123456789abcdef"};
  std::random_device entropy;
  std::string nonce;
  nonce.reserve(32U);
  for (std::size_t index = 0; index < 16U; ++index) {
    const auto value = entropy();
    nonce += digits[(value >> 4U) & 0x0fU];
    nonce += digits[value & 0x0fU];
  }
  return nonce;
}

[[nodiscard]] libtmux::expected<std::string, ToolError>
private_paste_buffer_name(const Server& server) {
  const auto buffers = server.buffers().list();
  if (!buffers.has_value()) {
    return libtmux::unexpected(detail::tmux_error(buffers.error()));
  }
  static std::atomic_uint64_t sequence{0U};
  for (std::size_t attempt = 0U; attempt < 32U; ++attempt) {
    const std::string name =
        "libtmux-mcp-paste-" + shell_command_nonce() + "-" + std::to_string(++sequence);
    if (std::ranges::none_of(
            *buffers, [&](const Buffer& buffer) { return buffer.name() == name; })) {
      return name;
    }
  }
  return libtmux::unexpected(
      ToolError{false, "could not allocate a private paste buffer name"});
}

[[nodiscard]] std::optional<ToolError>
remove_private_paste_buffer(const Server& server, std::string_view name) {
  const auto removed = server.run({"delete-buffer", "-b", std::string{name}});
  const auto buffers = server.buffers().list();
  if (buffers.has_value() && std::ranges::none_of(*buffers, [&](const Buffer& buffer) {
        return buffer.name() == name;
      })) {
    return std::nullopt;
  }
  std::string message{"temporary paste buffer cleanup could not be confirmed"};
  if (!removed.has_value()) {
    message += ": " + removed.error().diagnostic;
  }
  if (!buffers.has_value()) {
    message += "; verification failed: " + buffers.error().diagnostic;
  } else {
    message += "; the private buffer remains present";
  }
  return ToolError{false, std::move(message)};
}

[[nodiscard]] ToolError with_paste_cleanup_error(ToolError primary,
                                                 const ToolError& cleanup) {
  primary.caller_error = false;
  primary.message += "; " + cleanup.message;
  return primary;
}

[[nodiscard]] libtmux::expected<std::string, ToolError> resolve_tmux_executable() {
#if defined(_WIN32)
  return libtmux::unexpected(
      ToolError{false, "run_shell_command requires a POSIX tmux endpoint"});
#else
  std::string search_path;
  if (const char* const configured = std::getenv("PATH"); configured != nullptr) {
    search_path = configured;
  } else {
    const std::size_t size = ::confstr(_CS_PATH, nullptr, 0U);
    if (size == 0U) {
      return libtmux::unexpected(
          ToolError{false, "the POSIX executable search path is unavailable"});
    }
    std::string fallback(size, '\0');
    const std::size_t written = ::confstr(_CS_PATH, fallback.data(), fallback.size());
    if (written == 0U || written > fallback.size()) {
      return libtmux::unexpected(
          ToolError{false, "the POSIX executable search path is unavailable"});
    }
    fallback.resize(written - 1U);
    search_path = std::move(fallback);
  }
  std::error_code error;
  const std::filesystem::path current = std::filesystem::current_path(error);
  if (error) {
    return libtmux::unexpected(
        ToolError{false, "the current executable search directory is unavailable"});
  }
  return detail::resolve_executable(search_path, current);
#endif
}

[[nodiscard]] StructuredValue option_value(const OptionEntry& option) {
  StructuredValue::Object result{
      {"inherited", option.inherited}, {"name", option.name}, {"value", option.value}};
  if (option.index.has_value()) {
    result.emplace("index", static_cast<long long>(*option.index));
  }
  return result;
}

[[nodiscard]] std::vector<std::string_view> lines(std::string_view value) {
  std::vector<std::string_view> result;
  std::size_t offset = 0;
  while (offset <= value.size()) {
    const std::size_t end = value.find('\n', offset);
    const std::string_view line = value.substr(
        offset, end == std::string_view::npos ? std::string_view::npos : end - offset);
    if (!line.empty()) {
      result.push_back(line);
    }
    if (end == std::string_view::npos) {
      break;
    }
    offset = end + 1U;
  }
  return result;
}

[[nodiscard]] bool valid_variable(std::string_view name) {
  return !name.empty() && std::ranges::all_of(name, [](char value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '_';
  });
}

[[nodiscard]] ToolResult list_sessions_impl(const Server& server) {
  const auto sessions = server.sessions();
  if (!sessions.has_value()) {
    if (sessions.error().kind == FailureKind::missing) {
      return detail::output({{"sessions", StructuredValue::Array{}}});
    }
    return failure(sessions.error());
  }
  StructuredValue::Array rows;
  for (const Session& session : *sessions) {
    rows.push_back(detail::session_value(server, session));
  }
  return detail::output({{"sessions", StructuredValue{std::move(rows)}}});
}

[[nodiscard]] ToolResult list_panes_impl(const Server& server) {
  const auto panes = server.panes();
  if (!panes.has_value()) {
    if (panes.error().kind == FailureKind::missing) {
      return detail::output({{"panes", StructuredValue::Array{}}});
    }
    return failure(panes.error());
  }
  StructuredValue::Array rows;
  for (const Pane& pane : *panes) {
    rows.push_back(detail::pane_value(pane));
  }
  return detail::output({{"panes", StructuredValue{std::move(rows)}}});
}

// A bare or "="-prefixed name is a tmux target, which tmux resolves by
// prefix when no session carries it exactly -- "alpha" can silently answer
// "alphabet". Every tool here documents "one session by stable ID or name",
// so list and compare names exactly instead of handing tmux a target string
// it may resolve to a different session. An id already names one session
// unambiguously and needs none of this.
[[nodiscard]] expected<Session, CommandFailure>
resolve_session(const Server& server, std::string_view target) {
  if (is_session_id(target)) {
    return server.session(target);
  }
  const auto sessions = server.sessions();
  if (!sessions.has_value()) {
    return unexpected(sessions.error());
  }
  for (const Session& session : *sessions) {
    if (session.name() == target) {
      return session;
    }
  }
  return unexpected(
      CommandFailure{.kind = FailureKind::missing,
                     .delivery = DeliveryStatus::replied,
                     .exit_code = 0,
                     .diagnostic = "tmux has no session " + std::string{target}});
}

[[nodiscard]] std::vector<ToolDefinition> definitions() {
  std::vector<ToolDefinition> tools;
  tools.reserve(45U);
  const std::set<std::string, std::less<>> read_batch_tools{
      "list_sessions",      "list_windows",     "list_panes",
      "get_server_info",    "get_session_info", "get_window_info",
      "get_pane_info",      "capture_pane",     "capture_since",
      "snapshot_pane",      "search_panes",     "find_pane_by_position",
      "get_tmux_variables", "show_option",      "show_environment",
      "show_hooks"};
  const auto add = [&tools](ToolDefinition tool) { tools.push_back(std::move(tool)); };

  add(make_tool(
      "list_sessions", "List tmux sessions", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata}, false, false,
      kConservativeAnnotations, {}, OutputShape::sessions,
      [](const Server& server, const Arguments&, const CallContext&) {
        return list_sessions_impl(server);
      },
      "List session IDs, names, paths, window counts, and client counts. "
      "attached is true when client_count is positive."));

  add(make_tool(
      "list_windows", "List tmux windows", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata}, false, false,
      kConservativeAnnotations,
      {field("session", "Stable session ID or name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::windows,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto session = resolve_session(server, required(arguments, "session"));
        if (!session.has_value()) {
          return failure(session.error());
        }
        const auto windows = session->windows();
        if (!windows.has_value()) {
          return failure(windows.error());
        }
        StructuredValue::Array rows;
        for (const Window& window : *windows) {
          rows.push_back(detail::window_value(window));
        }
        return detail::output({{"windows", StructuredValue{std::move(rows)}}});
      },
      "List windows through an exact owning session."));

  add(make_tool(
      "list_panes", "List tmux panes", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata}, false, false,
      kConservativeAnnotations, {}, OutputShape::panes,
      [](const Server& server, const Arguments&, const CallContext&) {
        return list_panes_impl(server);
      },
      "List every pane with stable pane, window, and session IDs."));

  const auto inspect_metadata = [&](std::string name, std::string title,
                                    std::vector<Field> fields, OutputShape shape,
                                    Handler handler, std::string_view description) {
    add(make_tool(std::move(name), std::move(title), Toolset::inspect,
                  ProcessReach::none, {Effect::observe}, {OutputClass::tmux_metadata},
                  false, false, kConservativeAnnotations, std::move(fields), shape,
                  std::move(handler), description));
  };
  const auto inspect_terminal =
      [&](std::string name, std::string title, std::vector<Field> fields,
          OutputShape shape, Handler handler, std::string_view description,
          std::set<OutputClass> outputs = {OutputClass::tmux_metadata,
                                           OutputClass::terminal_content}) {
        add(make_tool(std::move(name), std::move(title), Toolset::inspect,
                      ProcessReach::none, {Effect::observe}, std::move(outputs), true,
                      true, kConservativeAnnotations, std::move(fields), shape,
                      std::move(handler), description));
      };

  // The tool table keeps views of its descriptions, so this one outlives it.
  static const std::string server_info_description =
      "Report liveness, tmux version, and the resolved socket when running. A "
      "daemon older than " +
      std::string{libtmux::kMinimumSupportedText} +
      " is refused: upgrade tmux and restart the server, or stay on the previous "
      "libtmux release.";
  inspect_metadata(
      "get_server_info", "Get tmux server information", {}, OutputShape::object,
      [](const Server& server, const Arguments&, const CallContext&) -> ToolResult {
        const auto alive = server.check_alive();
        // A daemon libtmux refuses is not a stopped one, and reporting it as
        // stopped would invite starting a server on top of it.
        if (!alive.has_value() && alive.error().kind == FailureKind::unsupported) {
          return libtmux::unexpected(detail::tmux_error(alive.error()));
        }
        const bool running = alive.has_value();
        StructuredValue::Object result{{"running", running}};
        // tmux's own `-V` spelling, not a reconstruction from the parsed
        // Version: the parsed form cannot round-trip a letter revision
        // (`3.7c`) back from its ordinal, and a psmux build's third numeric
        // component occupies the same field a tmux revision letter does.
        const auto version = server.run({"-V"});
        if (version.has_value()) {
          std::string text = *version;
          while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
            text.pop_back();
          }
          constexpr std::string_view prefix = "tmux ";
          if (text.starts_with(prefix)) {
            text.erase(0, prefix.size());
          }
          result.emplace("version", std::move(text));
        }
        if (running) {
          // The configured path, not `#{socket_path}`: tmux escapes a
          // non-printable byte in the path it stores, and would report a path
          // that names no file.
          if (const std::string_view socket = server.socket_path(); !socket.empty()) {
            result.emplace("socket_path", std::string{socket});
          }
        }
        return detail::output(std::move(result));
      },
      server_info_description);

  inspect_metadata(
      "get_session_info", "Get tmux session information",
      {field("session", "Stable session ID or name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto session = resolve_session(server, required(arguments, "session"));
        return session.has_value()
                   ? detail::output(
                         {{"session", detail::session_value(server, *session)}})
                   : failure(session.error());
      },
      "Return one session by stable ID or name, with the same client_count "
      "and attached fields as list_sessions.");

  inspect_metadata(
      "get_window_info", "Get tmux window information",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        return window.has_value()
                   ? detail::output({{"window", detail::window_value(*window)}})
                   : failure(window.error());
      },
      "Return one window by stable ID.");

  inspect_metadata(
      "get_pane_info", "Get tmux pane information",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        return pane.has_value() ? detail::output({{"pane", detail::pane_value(*pane)}})
                                : failure(pane.error());
      },
      "Return one pane by stable ID.");

  inspect_terminal(
      "capture_pane", "Capture a tmux pane",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("history", "Capture retained history as well as the visible pane.",
             InputSink::none, false, ArgumentType::boolean, {}, {}, {},
             NestedAuthority::none, InputControl::none, {}, false,
             StructuredValue{false})},
      OutputShape::pane_text,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        CaptureOptions options;
        options.whole_history = boolean(arguments, "history");
        const auto captured = pane->capture(options);
        return captured.has_value() ? detail::output({{"pane_id", pane->id().str()},
                                                      {"text", *captured}})
                                    : failure(captured.error());
      },
      "Return visible text, or retained history when requested.");

  inspect_terminal(
      "capture_since", "Capture new pane output",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("cursor", "Previously returned byte cursor.", InputSink::none, false,
             ArgumentType::integer, 0, {}, {}, NestedAuthority::none,
             InputControl::none, {}, false, StructuredValue{0})},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        CaptureOptions options;
        options.whole_history = true;
        const auto captured = pane->capture(options);
        if (!captured.has_value()) {
          return failure(captured.error());
        }
        std::size_t cursor = static_cast<std::size_t>(integer(arguments, "cursor"));
        if (cursor > captured->size()) {
          cursor = 0U;
        }
        return detail::output({{"cursor", static_cast<long long>(captured->size())},
                               {"pane_id", pane->id().str()},
                               {"text", captured->substr(cursor)}});
      },
      "Return bytes after a bounded client cursor and a replacement cursor.");

  inspect_terminal("snapshot_pane", "Snapshot a tmux pane",
                   {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
                          ArgumentType::string, {}, {}, detail::kTargetCharacters)},
                   OutputShape::object,
                   [](const Server& server, const Arguments& arguments,
                      const CallContext&) -> ToolResult {
                     const auto pane = server.pane(required(arguments, "paneId"));
                     if (!pane.has_value()) {
                       return failure(pane.error());
                     }
                     const auto captured = pane->capture();
                     return captured.has_value()
                                ? detail::output({{"pane", detail::pane_value(*pane)},
                                                  {"text", *captured}})
                                : failure(captured.error());
                   },
                   "Return pane metadata and visible terminal content from one call.",
                   {OutputClass::tmux_metadata, OutputClass::terminal_content});

  inspect_terminal(
      "search_panes", "Search tmux panes",
      {field("pattern", "Bounded regular expression.", InputSink::regex, true,
             ArgumentType::string, {}, {}, 256U)},
      OutputShape::matches,
      [](const Server& server, const Arguments& arguments,
         const CallContext& context) -> ToolResult {
        const auto pattern =
            detail::BoundedRegex::compile(required(arguments, "pattern"));
        if (!pattern.has_value()) {
          return libtmux::unexpected(ToolError{true, pattern.error()});
        }
        const auto panes = server.panes();
        if (!panes.has_value()) {
          return failure(panes.error());
        }
        StructuredValue::Array matches;
        std::size_t remaining_work = detail::kRegexWorkUnits;
        for (const Pane& pane : *panes) {
          if (context.cancelled()) {
            return libtmux::unexpected(detail::cancelled());
          }
          const auto captured = pane.capture();
          if (!captured.has_value()) {
            return failure(captured.error());
          }
          for (const std::string_view line : libtmux::capture_lines(*captured)) {
            const auto matched = pattern->search(line, remaining_work);
            if (!matched.has_value()) {
              return libtmux::unexpected(ToolError{false, matched.error()});
            }
            if (*matched) {
              if (matches.size() == detail::kSearchMatchLimit) {
                return libtmux::unexpected(
                    ToolError{false, "search match limit exceeded"});
              }
              matches.push_back(StructuredValue::Object{{"line", line},
                                                        {"pane_id", pane.id().str()}});
            }
          }
        }
        return detail::output({{"matches", StructuredValue{std::move(matches)}}});
      },
      "Search captured lines using a length-limited expression.");

  inspect_metadata(
      "find_pane_by_position", "Find a pane by position",
      {field("row", "Zero-based terminal row.", InputSink::none, true,
             ArgumentType::integer, 0),
       field("column", "Zero-based terminal column.", InputSink::none, true,
             ArgumentType::integer, 0),
       field("windowId", "Optional stable window ID.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto reply = server.run({"list-panes", "-a", "-F",
                                       "#{pane_id}\t#{window_id}\t#{pane_left}\t"
                                       "#{pane_top}\t#{pane_width}\t#{pane_height}"});
        if (!reply.has_value()) {
          return failure(reply.error());
        }
        const long long row = integer(arguments, "row");
        const long long column = integer(arguments, "column");
        const std::string window = optional(arguments, "windowId");
        for (const std::string_view line : lines(*reply)) {
          std::vector<std::string_view> parts;
          std::size_t offset = 0U;
          while (offset <= line.size()) {
            const auto end = line.find('\t', offset);
            parts.push_back(line.substr(offset, end == std::string_view::npos
                                                    ? std::string_view::npos
                                                    : end - offset));
            if (end == std::string_view::npos) {
              break;
            }
            offset = end + 1U;
          }
          if (parts.size() != 6U || (!window.empty() && parts[1] != window)) {
            continue;
          }
          const auto number = [](std::string_view text) {
            long long result = 0;
            static_cast<void>(
                std::from_chars(text.data(), text.data() + text.size(), result));
            return result;
          };
          const long long left = number(parts[2]);
          const long long top = number(parts[3]);
          const long long width = number(parts[4]);
          const long long height = number(parts[5]);
          if (column >= left && column < left + width && row >= top &&
              row < top + height) {
            return detail::output({{"pane_id", parts[0]}, {"window_id", parts[1]}});
          }
        }
        return libtmux::unexpected(ToolError{true, "no pane contains that position"});
      },
      "Resolve coordinates using fixed tmux layout fields.");

  add(make_tool(
      "wait_for_text", "Wait for pane text", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata, OutputClass::terminal_content},
      true, true, kConservativeAnnotations,
      {field("target", "Pane ID or pane target.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("text", "Literal text to wait for.", InputSink::none, true,
             ArgumentType::string, {}, {}, detail::kSearchCharacters),
       field("timeout_ms", "Bounded wait in milliseconds.", InputSink::none, false,
             ArgumentType::integer, 1, 60000, {}, NestedAuthority::none,
             InputControl::none, {}, false, StructuredValue{10000})},
      OutputShape::wait, detail::wait_for_text,
      "Discount this server's pending input and recent submitted echoes; "
      "unmodelled keys stop tracking the current line. Wait for a new "
      "shell's prompt before typing. `matched_at_entry` reports visible "
      "text at entry; a mode ending in -unconfirmed identifies input "
      "that was still unconfirmed at the deadline."));

  add(make_tool(
      "get_tmux_variables", "Get tmux variables", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata, OutputClass::configured_command},
      false, true, kConservativeAnnotations,
      {field("names", "One to thirty-two validated tmux variable names.",
             InputSink::tmux_format, true, ArgumentType::string_array, 1, 32, 128U,
             NestedAuthority::controlled, InputControl::validated_variable_name),
       field("paneId", "Optional pane context.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto& names = arguments.string_arrays.at("names");
        if (names.empty() || !std::ranges::all_of(names, valid_variable)) {
          return libtmux::unexpected(
              ToolError{true, "names must contain valid tmux variable names"});
        }
        std::string format;
        for (const std::string& name : names) {
          if (!format.empty()) {
            format.push_back('\t');
          }
          format += libtmux::variable(name);
        }
        libtmux::expected<std::string, CommandFailure> expanded = server.expand(format);
        if (const std::string pane_id = optional(arguments, "paneId");
            !pane_id.empty()) {
          const auto pane = server.pane(pane_id);
          if (!pane.has_value()) {
            return failure(pane.error());
          }
          expanded = pane->expand(format);
        }
        if (!expanded.has_value()) {
          return failure(expanded.error());
        }
        StructuredValue::Object values;
        std::size_t offset = 0U;
        for (const std::string& name : names) {
          const auto end = expanded->find('\t', offset);
          values.emplace(name, expanded->substr(offset, end == std::string::npos
                                                            ? std::string::npos
                                                            : end - offset));
          offset = end == std::string::npos ? expanded->size() : end + 1U;
        }
        return detail::output({{"values", StructuredValue{std::move(values)}}});
      },
      "Expand only validated variable identifiers, never a caller format."));

  add(make_tool(
      "show_option", "Show a tmux option", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::tmux_metadata, OutputClass::configured_command},
      false, true, kConservativeAnnotations,
      {field("name", "Exact option name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, 256U),
       field("target", "Optional session, window, or pane target.",
             InputSink::tmux_lookup, false, ArgumentType::string, {}, {},
             detail::kTargetCharacters)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto options = server.options().list(optional(arguments, "target"));
        if (!options.has_value()) {
          return failure(options.error());
        }
        const auto found = std::ranges::find(*options, required(arguments, "name"),
                                             &OptionEntry::name);
        return found == options->end()
                   ? ToolResult{libtmux::unexpected(
                         ToolError{true, "tmux option is not set"})}
                   : ToolResult{detail::output({{"option", option_value(*found)}})};
      },
      "Read one exact option without accepting an option value."));

  add(make_tool(
      "show_environment", "Show the tmux environment", Toolset::inspect,
      ProcessReach::none, {Effect::observe}, {OutputClass::process_environment}, true,
      false, kConservativeAnnotations,
      {field("session", "Optional session target.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("name", "Optional exact environment name.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, 256U)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        CommandRequest request{"show-environment"};
        if (const std::string session = optional(arguments, "session");
            !session.empty()) {
          request.emplace_back("-t");
          request.emplace_back(session);
        } else {
          request.emplace_back("-g");
        }
        if (const std::string name = optional(arguments, "name"); !name.empty()) {
          request.emplace_back(name);
        }
        const auto reply = server.run(request);
        if (!reply.has_value()) {
          return failure(reply.error());
        }
        StructuredValue::Object values;
        for (const std::string_view line : lines(*reply)) {
          const auto equal = line.find('=');
          if (equal == std::string_view::npos) {
            values.emplace(std::string{line}, StructuredValue{});
          } else {
            values.emplace(std::string{line.substr(0, equal)}, line.substr(equal + 1U));
          }
        }
        return detail::output({{"environment", StructuredValue{std::move(values)}}});
      },
      "Read global or session environment values."));

  add(make_tool(
      "show_hooks", "Show tmux hooks", Toolset::inspect, ProcessReach::none,
      {Effect::observe}, {OutputClass::configured_command}, false, true,
      kConservativeAnnotations,
      {field("target", "Optional tmux target.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("name", "Optional exact hook name.", InputSink::tmux_lookup, false,
             ArgumentType::string, {}, {}, 256U)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto hooks = server.options().hooks(optional(arguments, "target"));
        if (!hooks.has_value()) {
          return failure(hooks.error());
        }
        const std::string wanted = optional(arguments, "name");
        StructuredValue::Array rows;
        for (const OptionEntry& hook : *hooks) {
          if (wanted.empty() || hook.name == wanted) {
            rows.push_back(option_value(hook));
          }
        }
        return detail::output({{"hooks", StructuredValue{std::move(rows)}}});
      },
      "Read configured hooks, optionally filtered by exact name."));

  add(make_tool(
      "call_read_tools_batch", "Call read tools as a batch", Toolset::inspect,
      ProcessReach::none, {Effect::observe},
      {OutputClass::tmux_metadata, OutputClass::terminal_content,
       OutputClass::process_environment, OutputClass::configured_command},
      true, true, kConservativeAnnotations,
      {field("operations", "One to sixteen typed inspect-tool operations.",
             InputSink::nested_tool, true, ArgumentType::read_calls, {}, {}, {},
             NestedAuthority::controlled),
       field("onError", "Stop after the first failed operation or continue.",
             InputSink::none, false, ArgumentType::string, {}, {}, {},
             NestedAuthority::none, InputControl::none, {"continue", "stop"}, false,
             StructuredValue{"stop"})},
      OutputShape::object,
      [](const Server&, const Arguments& arguments,
         const CallContext& context) -> ToolResult {
        if (!context.call_tool || !context.can_call_read_tool) {
          return libtmux::unexpected(
              ToolError{false, "nested tool dispatch is unavailable"});
        }
        if (arguments.read_calls.empty() || arguments.read_calls.size() > 16U) {
          return libtmux::unexpected(ToolError{
              true, "operations must contain between one and sixteen operations"});
        }
        std::string on_error = optional(arguments, "onError");
        if (on_error.empty()) {
          on_error = "stop";
        }
        if (on_error != "stop" && on_error != "continue") {
          return libtmux::unexpected(
              ToolError{true, "onError must be stop or continue"});
        }
        StructuredValue::Array results;
        std::size_t succeeded = 0U;
        std::size_t failed = 0U;
        std::optional<std::size_t> stopped_at;
        for (std::size_t index = 0U; index < arguments.read_calls.size(); ++index) {
          const ReadToolCall& call = arguments.read_calls[index];
          if (!context.can_call_read_tool(call.tool)) {
            ++failed;
            const std::string message = "tool is not batch eligible: " + call.tool;
            results.push_back(
                StructuredValue::Object{{"error", message},
                                        {"index", static_cast<long long>(index)},
                                        {"result", nested_error(message)},
                                        {"resultTruncated", false},
                                        {"success", false},
                                        {"tool", call.tool}});
            if (on_error == "stop") {
              stopped_at = index;
              break;
            }
            continue;
          }
          ToolResult result = context.call_tool(call.tool, Arguments{call.arguments});
          if (!result.has_value()) {
            ++failed;
            results.push_back(StructuredValue::Object{
                {"error", result.error().message},
                {"index", static_cast<long long>(index)},
                {"result", nested_error(result.error().message)},
                {"resultTruncated", false},
                {"success", false},
                {"tool", call.tool}});
            if (on_error == "stop") {
              stopped_at = index;
              break;
            }
            continue;
          }
          ++succeeded;
          results.push_back(
              StructuredValue::Object{{"error", StructuredValue{}},
                                      {"index", static_cast<long long>(index)},
                                      {"result", nested_result(*result)},
                                      {"resultTruncated", false},
                                      {"success", true},
                                      {"tool", call.tool}});
        }
        return detail::output(
            {{"failed", static_cast<long long>(failed)},
             {"onError", on_error},
             {"results", StructuredValue{std::move(results)}},
             {"stoppedAt", stopped_at.has_value()
                               ? StructuredValue{static_cast<long long>(*stopped_at)}
                               : StructuredValue{}},
             {"succeeded", static_cast<long long>(succeeded)},
             {"truncated", false},
             {"truncatedBytes", 0}},
            detail::kReadBatchResponseBytes);
      },
      "Run up to sixteen declared inspect operations serially under this one call; "
      "inner operations receive no separate approval.",
      false, read_batch_tools));
  const auto manage = [&](std::string name, std::string title,
                          std::vector<Field> fields, Handler handler,
                          std::string_view description) {
    const bool state_only = name == "wait_for_channel" || name == "signal_channel" ||
                            name == "set_mouse_enabled" || name == "set_history_limit";
    add(make_tool(std::move(name), std::move(title), Toolset::manage,
                  ProcessReach::none,
                  state_only ? std::set{Effect::change}
                             : std::set{Effect::observe, Effect::change},
                  {OutputClass::tmux_metadata}, false, false, kConservativeAnnotations,
                  std::move(fields), OutputShape::object, std::move(handler),
                  std::move(description)));
  };

  manage(
      "rename_session", "Rename a tmux session",
      {field("session", "Stable session ID or name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("name", "Literal replacement session name.", InputSink::tmux_format, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters,
             NestedAuthority::controlled, InputControl::double_hash_once)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto session = resolve_session(server, required(arguments, "session"));
        if (!session.has_value()) {
          return failure(session.error());
        }
        const auto answer = session->rename(required(arguments, "name"));
        return answer.has_value() ? changed("session_id", session->id().str())
                                  : failure(answer.error());
      },
      "Replace one session name.");

  manage(
      "rename_window", "Rename a tmux window",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("name", "Literal replacement window name.", InputSink::tmux_format, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters,
             NestedAuthority::controlled, InputControl::double_hash_once)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const auto answer = window->rename(required(arguments, "name"));
        return answer.has_value() ? changed("window_id", window->id().str())
                                  : failure(answer.error());
      },
      "Replace one window name.");

  manage(
      "select_window", "Select a tmux window",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const auto answer = window->select();
        return answer.has_value() ? changed("window_id", window->id().str())
                                  : failure(answer.error());
      },
      "Make one window active.");

  manage(
      "select_pane", "Select a tmux pane",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const auto answer = pane->select();
        return answer.has_value() ? changed("pane_id", pane->id().str())
                                  : failure(answer.error());
      },
      "Make one pane active.");

  // The tool table keeps views of its descriptions, so this one outlives it.
  static const std::string select_layout_description =
      "Replace the pane layout of one window. Names and mirrored layouts follow "
      "the selected daemon version. Saved layouts accept v1 checksums and v2 JSON; "
      "v2 requires tmux " +
      std::string{libtmux::support::capabilities::capability(
                      libtmux::support::capabilities::CapabilityId::layout_json)
                      .since.text} +
      " or newer.";

  manage(
      "select_layout", "Select a tmux layout",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("layout", "Built-in name, unambiguous abbreviation or saved tmux layout.",
             InputSink::tmux_state, true, ArgumentType::string, {}, {}, 4096U)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto& layout = required(arguments, "layout");
        if (auto checked = validate_layout(layout); !checked)
          return failure(checked.error());
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const auto answer = window->select_layout(layout);
        return answer.has_value() ? changed("window_id", window->id().str())
                                  : failure(answer.error());
      },
      select_layout_description);

  manage(
      "resize_window", "Resize a tmux window",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("width", "Positive window width.", InputSink::tmux_state, true,
             ArgumentType::integer, 1, 100000),
       field("height", "Positive window height.", InputSink::tmux_state, true,
             ArgumentType::integer, 1, 100000)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const auto answer =
            window->resize(integer(arguments, "width"), integer(arguments, "height"));
        return answer.has_value() ? changed("window_id", window->id().str())
                                  : failure(answer.error());
      },
      "Replace one window's dimensions.");

  manage(
      "resize_pane", "Resize a tmux pane",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("width", "Optional positive pane width.", InputSink::tmux_state, false,
             ArgumentType::integer, 1, 100000),
       field("height", "Optional positive pane height.", InputSink::tmux_state, false,
             ArgumentType::integer, 1, 100000)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        if (!arguments.contains("width") && !arguments.contains("height")) {
          return libtmux::unexpected(
              ToolError{true, "resize_pane requires width or height"});
        }
        if (arguments.contains("width")) {
          const auto answer = pane->set_width(integer(arguments, "width"));
          if (!answer.has_value()) {
            return failure(answer.error());
          }
        }
        if (arguments.contains("height")) {
          const auto answer = pane->set_height(integer(arguments, "height"));
          if (!answer.has_value()) {
            return failure(answer.error());
          }
        }
        return changed("pane_id", pane->id().str());
      },
      "Replace one or both pane dimensions.");

  manage(
      "move_window", "Move a tmux window",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("index", "Non-negative destination index.", InputSink::tmux_state, true,
             ArgumentType::integer, 0, 100000)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const auto answer = window->move_to(integer(arguments, "index"));
        return answer.has_value() ? changed("window_id", window->id().str())
                                  : failure(answer.error());
      },
      "Move a window to an exact index in its owning session.");

  manage(
      "swap_pane", "Swap two tmux panes",
      {field("sourcePaneId", "Stable source pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("targetPaneId", "Stable target pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto source = server.pane(required(arguments, "sourcePaneId"));
        if (!source.has_value()) {
          return failure(source.error());
        }
        const auto target = server.pane(required(arguments, "targetPaneId"));
        if (!target.has_value()) {
          return failure(target.error());
        }
        const auto answer = source->swap_with(*target);
        return answer.has_value() ? changed("pane_id", source->id().str())
                                  : failure(answer.error());
      },
      "Exchange two pane positions without changing their IDs.");

  manage(
      "set_pane_title", "Set a tmux pane title",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("title", "Literal replacement pane title.", InputSink::tmux_format, true,
             ArgumentType::string, {}, {}, 4096U, NestedAuthority::controlled,
             InputControl::double_hash_once)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const auto answer = pane->set_title(required(arguments, "title"));
        return answer.has_value() ? changed("pane_id", pane->id().str())
                                  : failure(answer.error());
      },
      "Replace one pane title.");

  manage(
      "wait_for_channel", "Wait for a tmux channel",
      {field("channel", "Bounded channel name.", InputSink::tmux_state, true,
             ArgumentType::string, {}, {}, 256U),
       field("timeoutMs", "Optional bounded wait in milliseconds.", InputSink::none,
             false, ArgumentType::integer, 1, 60000)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        std::optional<std::chrono::milliseconds> timeout;
        if (arguments.contains("timeoutMs")) {
          timeout = std::chrono::milliseconds{integer(arguments, "timeoutMs")};
        }
        const auto answer = server.wait_for(required(arguments, "channel"), timeout);
        return answer.has_value()
                   ? detail::output({{"channel", required(arguments, "channel")},
                                     {"signalled", true}})
                   : failure(answer.error());
      },
      "Wait for a named server-side channel with an optional deadline.");

  manage(
      "signal_channel", "Signal a tmux channel",
      {field("channel", "Bounded channel name.", InputSink::tmux_state, true,
             ArgumentType::string, {}, {}, 256U)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto answer = server.signal(required(arguments, "channel"));
        return answer.has_value()
                   ? detail::output({{"channel", required(arguments, "channel")},
                                     {"signalled", true}})
                   : failure(answer.error());
      },
      "Release or latch one named server-side channel.");

  manage(
      "set_mouse_enabled", "Set tmux mouse handling",
      {field("enabled", "Whether mouse handling is enabled.", InputSink::tmux_state,
             true, ArgumentType::boolean)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const bool enabled = boolean(arguments, "enabled");
        const auto answer =
            server.options().set_global("mouse", enabled ? "on" : "off");
        return answer.has_value() ? detail::output({{"enabled", enabled}})
                                  : failure(answer.error());
      },
      "Replace the global mouse option with a typed boolean.");

  manage(
      "set_history_limit", "Set tmux history limit",
      {field("session", "Stable session ID or name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("limit", "Retained history line limit.", InputSink::tmux_state, true,
             ArgumentType::integer, 0, 10000000)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto session = resolve_session(server, required(arguments, "session"));
        if (!session.has_value()) {
          return failure(session.error());
        }
        const auto answer = session->set_option(
            "history-limit", std::to_string(integer(arguments, "limit")));
        return answer.has_value()
                   ? detail::output({{"limit", integer(arguments, "limit")},
                                     {"session_id", session->id().str()}})
                   : failure(answer.error());
      },
      "Replace retained-history bounds with a non-negative integer.");
  add(make_tool(
      "create_session", "Create a tmux session", Toolset::execute,
      ProcessReach::configured_process, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, false, kConservativeAnnotations,
      {field("height", "Optional detached height.", InputSink::tmux_state, false,
             ArgumentType::integer, 1, 100000),
       field("name", "Optional literal unique session name.", InputSink::tmux_format,
             false, ArgumentType::string, {}, {}, detail::kTargetCharacters,
             NestedAuthority::controlled, InputControl::double_hash_once),
       field("startDirectory", "Literal pane start directory.", InputSink::tmux_format,
             false, ArgumentType::string, {}, {}, 4096U, NestedAuthority::controlled,
             InputControl::double_hash_once),
       field("width", "Optional detached width.", InputSink::tmux_state, false,
             ArgumentType::integer, 1, 100000),
       field("windowName", "Optional literal first window name.",
             InputSink::tmux_format, false, ArgumentType::string, {}, {},
             detail::kTargetCharacters, NestedAuthority::controlled,
             InputControl::double_hash_once)},
      OutputShape::session_id,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        static std::atomic_uint64_t sequence{0U};
        NewSessionOptions options;
        options.name = optional(arguments, "name");
        if (!options.name.has_value() || options.name->empty()) {
          options.name = "libtmux-mcp-" + std::to_string(++sequence);
        }
        options.first_window_name = optional(arguments, "windowName");
        options.start_directory = optional(arguments, "startDirectory");
        if (arguments.contains("width")) {
          options.width = integer(arguments, "width");
        }
        if (arguments.contains("height")) {
          options.height = integer(arguments, "height");
        }
        const auto session = server.new_session(std::move(options));
        return session.has_value()
                   ? detail::output({{"name", session->name()},
                                     {"session_id", session->id().str()}})
                   : failure(session.error());
      },
      "Create a detached session; names and path data are literalized before tmux "
      "expansion."));

  add(make_tool(
      "create_window", "Create a tmux window", Toolset::execute,
      ProcessReach::configured_process, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, false, kConservativeAnnotations,
      {field("name", "Optional literal window name.", InputSink::tmux_format, false,
             ArgumentType::string, {}, {}, detail::kTargetCharacters,
             NestedAuthority::controlled, InputControl::double_hash_once),
       field("session", "Stable owning session ID or name.", InputSink::tmux_lookup,
             true, ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("startDirectory", "Literal pane start directory.", InputSink::tmux_format,
             false, ArgumentType::string, {}, {}, 4096U, NestedAuthority::controlled,
             InputControl::double_hash_once)},
      OutputShape::window_id,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        static std::atomic_uint64_t sequence{0U};
        const auto session = resolve_session(server, required(arguments, "session"));
        if (!session.has_value()) {
          return failure(session.error());
        }
        NewWindowOptions options;
        options.name = optional(arguments, "name");
        if (!options.name.has_value() || options.name->empty()) {
          options.name = "libtmux-mcp-" + std::to_string(++sequence);
        }
        options.start_directory = optional(arguments, "startDirectory");
        const auto window = session->new_window(std::move(options));
        return window.has_value()
                   ? detail::output({{"session_id", window->session_id().str()},
                                     {"window_id", window->id().str()}})
                   : failure(window.error());
      },
      "Create a detached window; name and path data are literalized before tmux "
      "expansion."));

  add(make_tool(
      "split_window", "Split a tmux window", Toolset::execute,
      ProcessReach::configured_process, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, false, kConservativeAnnotations,
      {field("direction", "vertical or horizontal.", InputSink::tmux_state, false,
             ArgumentType::string, {}, {}, 16U),
       field("paneId", "Stable pane to split.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("startDirectory", "Literal pane start directory.", InputSink::tmux_format,
             false, ArgumentType::string, {}, {}, 4096U, NestedAuthority::controlled,
             InputControl::double_hash_once)},
      OutputShape::pane_id,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const std::string direction = optional(arguments, "direction");
        if (!direction.empty() && direction != "vertical" &&
            direction != "horizontal") {
          return libtmux::unexpected(
              ToolError{true, "direction must be vertical or horizontal"});
        }
        SplitOptions options;
        options.horizontal = direction == "horizontal";
        options.start_directory = optional(arguments, "startDirectory");
        const auto created = pane->split(std::move(options));
        if (!created.has_value()) {
          return failure(created.error());
        }
        return detail::output({{"pane_id", created->id().str()}});
      },
      "Create a configured-process pane; path data is literalized before tmux "
      "expansion."));

  add(make_tool(
      "respawn_pane", "Respawn a tmux pane", Toolset::execute,
      ProcessReach::configured_process,
      {Effect::observe, Effect::change, Effect::delete_}, {OutputClass::tmux_metadata},
      false, false, kConservativeAnnotations,
      {field("force", "Permit replacing a running pane process.", InputSink::none,
             false, ArgumentType::boolean, {}, {}, {}, NestedAuthority::none,
             InputControl::none, {}, false, StructuredValue{false}),
       field("killFirst", "Kill a running pane process before respawn.",
             InputSink::none, false, ArgumentType::boolean, {}, {}, {},
             NestedAuthority::none, InputControl::none, {}, false,
             StructuredValue{false}),
       field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("startDirectory", "Literal replacement start directory.",
             InputSink::tmux_format, false, ArgumentType::string, {}, {}, 4096U,
             NestedAuthority::controlled, InputControl::double_hash_once)},
      OutputShape::pane_id,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        RespawnOptions options;
        options.replace_running =
            boolean(arguments, "force") || boolean(arguments, "killFirst");
        options.start_directory = optional(arguments, "startDirectory");
        const auto answer = pane->respawn(std::move(options));
        return answer.has_value() ? changed("pane_id", pane->id().str())
                                  : failure(answer.error());
      },
      "Restart only the pane's configured process; no caller command is accepted."));

  add(make_tool(
      "run_shell_command", "Run a shell command in a tmux pane", Toolset::execute,
      ProcessReach::pane_command, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata, OutputClass::terminal_content}, true, true,
      kConservativeAnnotations,
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("command", "Shell command sent to the pane.", InputSink::shell_command,
             true, ArgumentType::string, {}, {}, 1024U * 1024U,
             NestedAuthority::unrestricted),
       field("timeoutMs", "Completion timeout in milliseconds.", InputSink::none, false,
             ArgumentType::integer, 1, 60000, {}, NestedAuthority::none,
             InputControl::none, {}, false, StructuredValue{30000})},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext& context) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const auto tmux_executable = resolve_tmux_executable();
        if (!tmux_executable.has_value()) {
          return libtmux::unexpected(tmux_executable.error());
        }
        const auto initial = detail::await_shell_start(
            server, pane->id().str(), *tmux_executable, context,
            std::chrono::milliseconds{integer(arguments, "timeoutMs", 30000)});
        if (!initial.has_value()) {
          return libtmux::unexpected(initial.error());
        }
        const auto payload = detail::shell_command_payload(
            required(arguments, "command"), *tmux_executable, initial->endpoint_path,
            initial->foreground_command, shell_command_nonce);
        if (!payload.has_value()) {
          return libtmux::unexpected(payload.error());
        }
        auto reserved = detail::reserve_pane_input(
            *initial, detail::PaneInputReservationKind::run, "run_shell_command");
        if (!reserved.has_value()) {
          return libtmux::unexpected(reserved.error());
        }
        detail::PaneInputLease lease = std::move(*reserved);
        Chain dispatch;
        dispatch.send_text(pane->id().str(), payload->text);
        if (!dispatch.valid()) {
          return libtmux::unexpected(ToolError{true, dispatch.error()});
        }
        const auto final = detail::preflight_pane_input(
            server, pane->id().str(), detail::PaneInputScope::singular_posix_shell);
        if (!final.has_value()) {
          return libtmux::unexpected(final.error());
        }
        if (context.cancelled()) {
          return libtmux::unexpected(detail::cancelled());
        }
        if (!detail::same_shell_input_route(*initial, *final) ||
            !lease.covers(final->endpoint_path, final->server_pid,
                          final->server_start_time, final->configured_pane_ids)) {
          return libtmux::unexpected(
              detail::changed_pane_input_route("run_shell_command"));
        }
        // Recorded before dispatch, rolled back if the framed script never
        // reaches tmux (`pane_echo.hpp`); kept discounted on any less certain
        // outcome, matching `retain_run_until_proven_complete` below.
        auto edit =
            detail::note_literal_write(detail::pane_server_identity(server, *final),
                                       pane->id().str(), payload->text, false);
        const auto sent = server.run_chain(dispatch);
        if (!sent.has_value()) {
          if (sent.error().delivery != DeliveryStatus::not_started) {
            edit.commit();
            detail::retain_run_until_proven_complete(std::move(lease), server, *pane,
                                                     payload->marker, *initial);
          }
          return failure(sent.error());
        }
        edit.commit();
        detail::prune_dead_pane_echoes(server, *final);
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds{integer(arguments, "timeoutMs", 30000)};
        while (std::chrono::steady_clock::now() < deadline) {
          if (context.cancelled()) {
            detail::retain_run_until_proven_complete(std::move(lease), server, *pane,
                                                     payload->marker, *initial);
            return libtmux::unexpected(detail::cancelled());
          }
          CaptureOptions options;
          options.whole_history = true;
          options.join_wrapped = true;
          const auto captured = pane->capture(options);
          if (!captured.has_value()) {
            detail::retain_run_until_proven_complete(std::move(lease), server, *pane,
                                                     payload->marker, *initial);
            return failure(captured.error());
          }
          const auto completed =
              detail::shell_command_completion(*captured, payload->marker);
          if (completed.has_value()) {
            return detail::output(
                {{"exit_code", completed->exit_code},
                 {"pane_id", pane->id().str()},
                 {"text",
                  captured->substr(completed->text_begin,
                                   completed->record_begin - completed->text_begin)}});
          }
          std::this_thread::sleep_for(20ms);
        }
        detail::retain_run_until_proven_complete(std::move(lease), server, *pane,
                                                 payload->marker, *initial);
        return libtmux::unexpected(ToolError{false, "shell command timed out"});
      },
      "Require one live configured pane, outside human-owned mode and running a "
      "supported POSIX foreground shell. A blank pane still reporting tmux gets "
      "up to 500 ms to start its shell, capped by timeoutMs, before any input. "
      "Then send one command and return output "
      "after its private completion boundary. The library's literal-command checks "
      "do not read a command nested in a string tmux parses itself, such as an "
      "if-shell body."));

  add(make_tool(
      "send_keys", "Send keys to a tmux pane", Toolset::execute,
      ProcessReach::pane_input, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, true, kConservativeAnnotations,
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("keys", "One tmux key name.", InputSink::pane_input, true,
             ArgumentType::string, {}, {}, 256U, NestedAuthority::unrestricted)},
      OutputShape::pane_targets,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        Chain dispatch;
        dispatch.send_key(pane->id().str(), required(arguments, "keys"));
        if (!dispatch.valid()) {
          return libtmux::unexpected(ToolError{true, dispatch.error()});
        }
        const auto preflight = detail::preflight_pane_input(
            server, pane->id().str(), detail::PaneInputScope::effective_cohort);
        if (!preflight.has_value()) {
          return libtmux::unexpected(preflight.error());
        }
        auto reserved = detail::reserve_pane_input(
            *preflight, detail::PaneInputReservationKind::input, "send_keys");
        if (!reserved.has_value()) {
          return libtmux::unexpected(reserved.error());
        }
        detail::PaneInputLease lease = std::move(*reserved);
        const auto final = detail::preflight_pane_input(
            server, pane->id().str(), detail::PaneInputScope::effective_cohort);
        if (!final.has_value()) {
          return libtmux::unexpected(final.error());
        }
        if (!detail::same_pane_input_route(*preflight, *final) ||
            !lease.covers(final->endpoint_path, final->server_pid,
                          final->server_start_time, final->configured_pane_ids)) {
          return libtmux::unexpected(detail::changed_pane_input_route("send_keys"));
        }
        // tmux's own synchronize-panes fans this one dispatch out to every
        // configured pane, so each of them echoes it and each needs its own
        // discounted record - recorded before dispatch, rolled back if it
        // never reaches tmux (`pane_echo.hpp`).
        const auto identity = detail::pane_server_identity(server, *final);
        std::vector<detail::PaneEchoEdit> edits;
        edits.reserve(final->configured_pane_ids.size());
        for (const std::string& target_pane_id : final->configured_pane_ids) {
          edits.push_back(detail::note_key_dispatch(
              identity, target_pane_id, required(arguments, "keys"), false));
        }
        const auto answer = server.run_chain(dispatch);
        if (!answer.has_value()) {
          if (answer.error().delivery != DeliveryStatus::not_started) {
            for (detail::PaneEchoEdit& edit : edits) {
              edit.commit();
            }
          }
          return failure(answer.error());
        }
        for (detail::PaneEchoEdit& edit : edits) {
          edit.commit();
        }
        detail::prune_dead_pane_echoes(server, *final);
        return detail::output(
            {{"pane_id", pane->id().str()},
             {"target_pane_ids",
              StructuredValue{pane_target_ids(preflight->configured_pane_ids)}}});
      },
      "Require every configured synchronized pane to be live and outside "
      "human-owned mode, then send one validated tmux key name. The library's "
      "literal-command checks do not read a command nested in a string tmux parses "
      "itself, such as an if-shell body."));

  add(make_tool(
      "send_keys_batch", "Send a key sequence to a tmux pane", Toolset::execute,
      ProcessReach::pane_input, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, true, kConservativeAnnotations,
      {field("onError", "Stop after the first failed operation or continue.",
             InputSink::none, false, ArgumentType::string, {}, {}, {},
             NestedAuthority::none, InputControl::none, {"continue", "stop"}, false,
             StructuredValue{"stop"}),
       send_key_operations_field()},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext& context) -> ToolResult {
        if (arguments.send_key_operations.empty() ||
            arguments.send_key_operations.size() > 64U) {
          return libtmux::unexpected(ToolError{
              true, "operations must contain between one and sixty-four operations"});
        }
        std::string on_error = optional(arguments, "onError");
        if (on_error.empty()) {
          on_error = "stop";
        }
        if (on_error != "stop" && on_error != "continue") {
          return libtmux::unexpected(
              ToolError{true, "onError must be stop or continue"});
        }
        StructuredValue::Array failures;
        StructuredValue::Array targets;
        std::size_t completed = 0U;
        for (std::size_t index = 0U; index < arguments.send_key_operations.size();
             ++index) {
          if (context.cancelled()) {
            return libtmux::unexpected(detail::cancelled());
          }
          const FlatArguments& operation = arguments.send_key_operations[index];
          std::string error;
          const auto pane = server.pane(required(operation, "paneId"));
          StructuredValue::Array resolved;
          if (!pane.has_value()) {
            error = pane.error().diagnostic;
          } else {
            Chain dispatch;
            if (boolean(operation, "literal")) {
              dispatch.send_text(pane->id().str(), required(operation, "keys"));
            } else {
              dispatch.send_key(pane->id().str(), required(operation, "keys"));
            }
            if (boolean(operation, "enter")) {
              dispatch.send_key(pane->id().str(), "Enter");
            }
            if (!dispatch.valid()) {
              error = dispatch.error();
            } else {
              const auto preflight = detail::preflight_pane_input(
                  server, pane->id().str(), detail::PaneInputScope::effective_cohort);
              if (!preflight.has_value()) {
                error = preflight.error().message;
              } else {
                auto reserved = detail::reserve_pane_input(
                    *preflight, detail::PaneInputReservationKind::input,
                    "send_keys_batch");
                if (!reserved.has_value()) {
                  error = reserved.error().message;
                } else {
                  detail::PaneInputLease lease = std::move(*reserved);
                  const auto final = detail::preflight_pane_input(
                      server, pane->id().str(),
                      detail::PaneInputScope::effective_cohort);
                  if (!final.has_value()) {
                    error = final.error().message;
                  } else if (!detail::same_pane_input_route(*preflight, *final) ||
                             !lease.covers(final->endpoint_path, final->server_pid,
                                           final->server_start_time,
                                           final->configured_pane_ids)) {
                    error = detail::changed_pane_input_route("send_keys_batch").message;
                  } else {
                    const auto identity = detail::pane_server_identity(server, *final);
                    const bool literal = boolean(operation, "literal");
                    const bool enter = boolean(operation, "enter");
                    const std::string& keys = required(operation, "keys");
                    // Recorded before dispatch, for every configured pane
                    // synchronize-panes fans this out to, and rolled back if
                    // it never reaches tmux (`pane_echo.hpp`).
                    std::vector<detail::PaneEchoEdit> edits;
                    edits.reserve(final->configured_pane_ids.size());
                    for (const std::string& target_pane_id :
                         final->configured_pane_ids) {
                      edits.push_back(
                          literal ? detail::note_literal_write(identity, target_pane_id,
                                                               keys, enter)
                                  : detail::note_key_dispatch(identity, target_pane_id,
                                                              keys, enter));
                    }
                    const auto sent = server.run_chain(dispatch);
                    if (!sent.has_value()) {
                      error = sent.error().diagnostic;
                      if (sent.error().delivery != DeliveryStatus::not_started) {
                        for (detail::PaneEchoEdit& edit : edits) {
                          edit.commit();
                        }
                      }
                    } else {
                      for (detail::PaneEchoEdit& edit : edits) {
                        edit.commit();
                      }
                      resolved = pane_target_ids(final->configured_pane_ids);
                      detail::prune_dead_pane_echoes(server, *final);
                    }
                  }
                }
              }
            }
          }
          if (!error.empty()) {
            failures.push_back(StructuredValue::Object{
                {"index", static_cast<long long>(index)}, {"reason", error}});
            if (on_error == "stop") {
              break;
            }
            continue;
          }
          ++completed;
          targets.push_back(StructuredValue::Object{
              {"index", static_cast<long long>(index)},
              {"resolvedPaneIds", StructuredValue{std::move(resolved)}}});
        }
        return detail::output({{"completed", static_cast<long long>(completed)},
                               {"failures", StructuredValue{std::move(failures)}},
                               {"targets", StructuredValue{std::move(targets)}}});
      },
      "Preflight each row's configured synchronized pane cohort independently, "
      "requiring every pane to be live and outside human-owned mode before its text "
      "or key and optional Enter."));

  add(make_tool(
      "paste_text", "Paste text into a tmux pane", Toolset::execute,
      ProcessReach::pane_input, {Effect::observe, Effect::change},
      {OutputClass::tmux_metadata}, false, true, kConservativeAnnotations,
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("text", "Literal text to paste.", InputSink::pane_input, true,
             ArgumentType::string, {}, {}, 1024U * 1024U, NestedAuthority::unrestricted,
             InputControl::none, {}, true),
       field("enter", "Append Enter to the same private paste buffer.",
             InputSink::pane_input, false, ArgumentType::boolean, {}, {}, {},
             NestedAuthority::unrestricted, InputControl::none, {}, false,
             StructuredValue{false})},
      OutputShape::pane_id,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const auto initial = detail::preflight_pane_input(
            server, pane->id().str(), detail::PaneInputScope::target_only);
        if (!initial.has_value()) {
          return libtmux::unexpected(initial.error());
        }
        auto reserved = detail::reserve_pane_input(
            *initial, detail::PaneInputReservationKind::input, "paste_text");
        if (!reserved.has_value()) {
          return libtmux::unexpected(reserved.error());
        }
        detail::PaneInputLease lease = std::move(*reserved);
        const std::string typed_text = required(arguments, "text");
        std::string payload = typed_text;
        if (boolean(arguments, "enter")) {
          payload.push_back('\n');
        }
        if (payload.empty()) {
          return detail::output(
              {{"pane_id", pane->id().str()}, {"changed", StructuredValue{false}}});
        }
        // The private buffer is removed by name, which before tmux 3.4 can
        // remove an unrelated buffer, so staging is refused before it exists.
        const auto running = server.tmux_version();
        if (!running.has_value()) {
          return libtmux::unexpected(detail::tmux_error(running.error()));
        }
        const auto& named = libtmux::support::capabilities::capability(
            libtmux::support::capabilities::CapabilityId::buffer_delete_named);
        if (*running < named.since.version) {
          return libtmux::unexpected(ToolError{
              false, "paste_text stages a private buffer and removes it by name, which "
                     "needs tmux " +
                         std::string{named.since.text} + " or newer"});
        }
        const auto name = private_paste_buffer_name(server);
        if (!name.has_value()) {
          return libtmux::unexpected(name.error());
        }
        const auto fail_after_cleanup = [&](ToolError primary) -> ToolResult {
          const auto cleanup = remove_private_paste_buffer(server, *name);
          return libtmux::unexpected(
              cleanup.has_value()
                  ? with_paste_cleanup_error(std::move(primary), *cleanup)
                  : std::move(primary));
        };
        const auto staged = server.buffers().set(*name, payload);
        if (!staged.has_value()) {
          return fail_after_cleanup(detail::tmux_error(staged.error()));
        }
        const auto buffers = server.buffers().list();
        if (!buffers.has_value()) {
          return fail_after_cleanup(detail::tmux_error(buffers.error()));
        }
        const auto buffer = std::ranges::find(*buffers, *name, libtmux::buffer::name);
        if (buffer == buffers->end()) {
          return fail_after_cleanup(
              ToolError{false, "temporary paste buffer disappeared"});
        }
        const auto final = detail::preflight_pane_input(
            server, pane->id().str(), detail::PaneInputScope::target_only);
        if (!final.has_value()) {
          return fail_after_cleanup(final.error());
        }
        if (!detail::same_pane_input_route(*initial, *final) ||
            !lease.covers(final->endpoint_path, final->server_pid,
                          final->server_start_time, final->configured_pane_ids)) {
          return fail_after_cleanup(detail::changed_pane_input_route("paste_text"));
        }
        // Recorded before dispatch, rolled back if the paste never reaches
        // tmux (`pane_echo.hpp`).
        auto edit = detail::note_literal_write(
            detail::pane_server_identity(server, *final), pane->id().str(), typed_text,
            boolean(arguments, "enter"));
        const auto answer = pane->paste(*buffer, {.consume = true});
        if (!answer.has_value()) {
          if (answer.error().delivery != DeliveryStatus::not_started) {
            edit.commit();
          }
          return fail_after_cleanup(detail::tmux_error(answer.error()));
        }
        edit.commit();
        const auto cleanup = remove_private_paste_buffer(server, *name);
        if (cleanup.has_value()) {
          return libtmux::unexpected(
              ToolError{false, "paste completed; " + cleanup->message});
        }
        detail::prune_dead_pane_echoes(server, *final);
        return changed("pane_id", pane->id().str());
      },
      "Require the target pane to be live and outside human-owned mode, then stage "
      "a private target-only buffer, optionally append Enter, paste it once, and "
      "verify cleanup. Empty text without Enter is a guarded buffer-free no-op."));

  add(make_tool(
      "set_synchronize_panes", "Set synchronized pane input", Toolset::execute,
      ProcessReach::none, {Effect::change}, {OutputClass::tmux_metadata}, false, false,
      kConservativeAnnotations,
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters),
       field("enabled", "Whether later pane input is duplicated.",
             InputSink::tmux_state, true, ArgumentType::boolean)},
      OutputShape::object,
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const bool enabled = boolean(arguments, "enabled");
        const auto answer =
            window->set_option("synchronize-panes", enabled ? "on" : "off");
        return answer.has_value() ? detail::output({{"enabled", enabled},
                                                    {"window_id", window->id().str()}})
                                  : failure(answer.error());
      },
      "Set the inherited window synchronize-panes default; pane-level overrides "
      "determine effective synchronized input membership.",
      true));
  const auto teardown = [&](std::string name, std::string title,
                            std::vector<Field> fields, Handler handler,
                            std::string_view description) {
    const bool observes = name != "clear_pane_scrollback";
    add(make_tool(std::move(name), std::move(title), Toolset::teardown,
                  ProcessReach::none,
                  observes ? std::set{Effect::observe, Effect::delete_}
                           : std::set{Effect::delete_},
                  {OutputClass::tmux_metadata}, false, false, kConservativeAnnotations,
                  std::move(fields), OutputShape::object, std::move(handler),
                  std::move(description)));
  };

  teardown(
      "clear_pane_scrollback", "Clear tmux pane scrollback",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const auto answer = pane->clear_history();
        return answer.has_value() ? changed("pane_id", pane->id().str())
                                  : failure(answer.error());
      },
      "Irreversibly discard retained scrollback for one pane.");

  teardown(
      "kill_pane", "Kill a tmux pane",
      {field("paneId", "Stable pane ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto pane = server.pane(required(arguments, "paneId"));
        if (!pane.has_value()) {
          return failure(pane.error());
        }
        const std::string id{pane->id().str()};
        const auto answer = pane->kill();
        return answer.has_value() ? detail::output({{"pane_id", id}, {"deleted", true}})
                                  : failure(answer.error());
      },
      "Delete one pane and its running process.");

  teardown(
      "kill_window", "Kill a tmux window",
      {field("windowId", "Stable window ID.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto window = server.window(required(arguments, "windowId"));
        if (!window.has_value()) {
          return failure(window.error());
        }
        const std::string id{window->id().str()};
        const auto answer = window->kill();
        return answer.has_value()
                   ? detail::output({{"window_id", id}, {"deleted", true}})
                   : failure(answer.error());
      },
      "Delete one window and every pane it owns.");

  teardown(
      "kill_session", "Kill a tmux session",
      {field("session", "Stable session ID or name.", InputSink::tmux_lookup, true,
             ArgumentType::string, {}, {}, detail::kTargetCharacters)},
      [](const Server& server, const Arguments& arguments,
         const CallContext&) -> ToolResult {
        const auto session = resolve_session(server, required(arguments, "session"));
        if (!session.has_value()) {
          return failure(session.error());
        }
        const std::string id{session->id().str()};
        const auto answer = session->kill();
        return answer.has_value()
                   ? detail::output({{"session_id", id}, {"deleted", true}})
                   : failure(answer.error());
      },
      "Delete one session and every window it owns.");
  return tools;
}

} // namespace

libtmux::expected<ToolRegistry, std::string> default_tools() {
  return default_tools(ToolSelection::all());
}

libtmux::expected<ToolRegistry, std::string>
default_tools(const ToolSelection& selection) {
  return ToolRegistry::create(definitions(), selection);
}

} // namespace libtmux::mcp
