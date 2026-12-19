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

namespace libtmux::mcp::detail {

const std::string* argument(const Arguments& arguments, std::string_view name) {
  const auto found = arguments.find(name);
  return found == arguments.end() ? nullptr : &found->second;
}

ToolOutput output(StructuredValue::Object structured,
                  std::optional<std::size_t> maximum_response_bytes) {
  return ToolOutput{.structured = std::move(structured),
                    .maximum_response_bytes = maximum_response_bytes};
}

ToolError tmux_error(const CommandFailure& error) {
  return ToolError{error.kind == FailureKind::validation, libtmux::to_string(error)};
}

namespace {

[[nodiscard]] std::string shell_quote(std::string_view value) {
  std::string quoted;
  quoted.reserve(value.size() + 2U);
  quoted.push_back('\'');
  for (const char character : value) {
    if (character == '\'') {
      quoted += "'\\''";
    } else {
      quoted.push_back(character);
    }
  }
  quoted.push_back('\'');
  return quoted;
}

[[nodiscard]] std::string display_writer(std::string_view tmux_executable,
                                         std::string_view socket_path,
                                         std::string_view message) {
  return shell_quote(tmux_executable) + " -N -S " + shell_quote(socket_path) +
         " display-message -p " + std::string{message};
}

[[nodiscard]] std::string_view shell_name(std::string_view command) {
  const std::size_t slash = command.rfind('/');
  std::string_view basename =
      command.substr(slash == std::string_view::npos ? 0U : slash + 1U);
  if (!basename.empty() && basename.front() == '-') {
    basename.remove_prefix(1U);
  }
  return basename;
}

[[nodiscard]] bool contains_control_byte(std::string_view value) {
  return std::ranges::any_of(value, [](const char character) {
    const auto byte = static_cast<unsigned char>(character);
    return byte <= 0x1FU || byte == 0x7FU;
  });
}

[[nodiscard]] std::string inherited_trap_capture(std::string_view current_shell,
                                                 std::string_view nonce,
                                                 std::string_view declarations,
                                                 std::string_view capture_status,
                                                 std::string_view inherited_flags) {
  const std::string_view name = shell_name(current_shell);
  if (name != "bash" && name != "zsh") {
    return std::string{declarations} + "=; " + std::string{capture_status} + "=0";
  }

  const std::string file = "__libtmux_mcp_trap_file_" + std::string{nonce};
  const std::string read_owned = "__libtmux_mcp_trap_read_owned_" + std::string{nonce};
  const std::string write_owned =
      "__libtmux_mcp_trap_write_owned_" + std::string{nonce};
  const std::string prefix = "/tmp/libtmux-mcp-traps-" + std::string{nonce};
  const std::string declarations_name{declarations};
  const std::string capture_status_name{capture_status};
  std::string acquire;
  std::string query;
  if (name == "bash") {
    const std::string files = "__libtmux_mcp_trap_files_" + std::string{nonce};
    acquire = "\\set +f; " + files + "=(); if /usr/bin/mktemp " +
              shell_quote(prefix + ".XXXXXX") + " >/dev/null; then " + files + "=(" +
              shell_quote(prefix) +
              ".?????"
              "?); if [ \"${#" +
              files + "[@]}\" -eq 1 ]; then " + file + "=\"${" + files +
              "[0]}\"; else /bin/rm -f \"${" + files + "[@]}\"; fi; fi; case \"$" +
              std::string{inherited_flags} + "\" in *f*) \\set -f ;; esac";
    query = "\\trap -p ERR DEBUG";
  } else {
    acquire = "if /usr/bin/mktemp " + shell_quote(prefix + ".XXXXXX") +
              " | IFS= \\read -r " + file + "; then :; else " + file + "=; fi";
    query = "\\trap";
  }

  constexpr std::size_t maximum_bytes = 64U * 1024U;
  return declarations_name + "=; " + capture_status_name + "=125; " + file + "=; " +
         read_owned + "=0; " + write_owned + "=0; \\umask 077; " + acquire +
         "; if [ -n \"$" + file + "\" ] && [ -f \"$" + file + "\" ] && [ -O \"$" +
         file +
         "\" ] && ! ( : >&8 ) 2>/dev/null && ! ( : <&8 ) 2>/dev/null && "
         "! ( : >&9 ) 2>/dev/null && ! ( : <&9 ) 2>/dev/null && \\exec 8<> \"$" +
         file + "\" && " + write_owned + "=1 && \\exec 9< \"$" + file + "\" && " +
         read_owned + "=1 && /bin/rm -f \"$" + file + "\"; then if " + query +
         " >&8; then " + capture_status_name +
         "=0; fi; fi; \\trap - ERR DEBUG; if [ \"$" + write_owned +
         "\" -eq 1 ]; then if ! \\exec 8>&-; then " + capture_status_name +
         "=125; fi; " + write_owned + "=0; fi; if [ \"$" + capture_status_name +
         "\" -eq 0 ] && [ \"$" + read_owned + "\" -eq 1 ]; then LC_ALL=C; if " +
         declarations_name + "=$(/usr/bin/head -c " +
         std::to_string(maximum_bytes + 1U) + " <&9); then if [ \"${#" +
         declarations_name + "}\" -gt " + std::to_string(maximum_bytes) + " ]; then " +
         declarations_name + "=; " + capture_status_name + "=125; fi; else " +
         declarations_name + "=; " + capture_status_name + "=125; fi; fi; if [ \"$" +
         read_owned + "\" -eq 1 ]; then if ! \\exec 9<&-; then " + capture_status_name +
         "=125; fi; " + read_owned + "=0; fi; if [ -n \"$" + file +
         "\" ]; then /bin/rm -f \"$" + file + "\"; fi";
}

[[nodiscard]] std::string shell_frame(std::string_view command,
                                      std::string_view current_shell,
                                      std::string_view tmux_executable,
                                      std::string_view socket_path,
                                      std::string_view nonce) {
  const std::string marker_parts = "'__LIBTMUX_MCP_DONE_''" + std::string{nonce} + "'";
  const std::string empty = display_writer(tmux_executable, socket_path, "''");
  const std::string opening =
      display_writer(tmux_executable, socket_path, marker_parts + "'__:BEGIN'");
  const std::string closing =
      display_writer(tmux_executable, socket_path, marker_parts + "'__:'\"$1\"");
  const std::string trap_action =
      "\\set -- \"$?\"; " + empty + "; " + closing + "; \\exit 0";
  const std::string flags = "__libtmux_mcp_flags_" + std::string{nonce};
  const std::string command_text = "__libtmux_mcp_command_" + std::string{nonce};
  const std::string declarations = "__libtmux_mcp_traps_" + std::string{nonce};
  const std::string capture_status = "__libtmux_mcp_trap_status_" + std::string{nonce};
  const std::string remember = flags + "=$-";
  const std::string restore = "case \"$" + flags +
                              "\" in *e*) \\set -e ;; esac; case \"$" + flags +
                              "\" in *x*) \\set -x ;; esac";
  return "( " + remember + "; \\set +e; \\set +x; " + command_text + "=" +
         shell_quote(command) + "; " +
         inherited_trap_capture(current_shell, nonce, declarations, capture_status,
                                flags) +
         "; \\trap " + shell_quote(trap_action) + " 0; " + empty + "; " + opening +
         "; if [ \"$" + capture_status + "\" -ne 0 ]; then \\exit 125; fi; ( " +
         restore + "; \\eval \"$" + declarations + "\n$" + command_text +
         "\" ); \\exit \"$?\" )\n";
}

[[nodiscard]] bool valid_shell_nonce(std::string_view nonce) {
  return nonce.size() == 32U && std::ranges::all_of(nonce, [](const char value) {
           return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
         });
}

} // namespace

libtmux::expected<ShellCommandPayload, ToolError>
shell_command_payload(std::string_view command, std::string_view tmux_executable,
                      std::string_view socket_path, std::string_view current_shell,
                      const ShellNonceFactory& next_nonce) {
  if (contains_control_byte(tmux_executable) || contains_control_byte(socket_path)) {
    return libtmux::unexpected(
        ToolError{false, "shell framing rejects a control byte in its endpoint"});
  }
  if (!std::filesystem::path{tmux_executable}.is_absolute() ||
      !std::filesystem::path{socket_path}.is_absolute() || !next_nonce) {
    return libtmux::unexpected(
        ToolError{false, "shell framing requires an absolute tmux endpoint"});
  }
  std::set<std::string, std::less<>> seen;
  for (std::size_t attempt = 0U; attempt < 32U; ++attempt) {
    const std::string nonce = next_nonce();
    if (!valid_shell_nonce(nonce) || !seen.emplace(nonce).second) {
      continue;
    }
    ShellCommandPayload payload{.marker = "__LIBTMUX_MCP_DONE_" + nonce + "__",
                                .text = {}};
    payload.text =
        shell_frame(command, current_shell, tmux_executable, socket_path, nonce);
    if (payload.text.find(payload.marker) == std::string::npos) {
      return payload;
    }
  }
  return libtmux::unexpected(
      ToolError{false, "collision-free shell framing could not be constructed"});
}

libtmux::expected<std::string, ToolError>
resolve_executable(std::string_view search_path,
                   const std::filesystem::path& current_directory) {
#if defined(_WIN32)
  static_cast<void>(search_path);
  static_cast<void>(current_directory);
  return libtmux::unexpected(
      ToolError{false, "POSIX tmux executable resolution is unavailable"});
#else
  std::size_t begin = 0U;
  while (begin <= search_path.size()) {
    const std::size_t end = search_path.find(':', begin);
    const std::string_view component = search_path.substr(
        begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
    std::filesystem::path directory =
        component.empty() ? current_directory : std::filesystem::path{component};
    if (directory.is_relative()) {
      directory = current_directory / directory;
    }
    const std::filesystem::path candidate = directory / "tmux";
    std::error_code error;
    if (std::filesystem::is_regular_file(candidate, error) && !error &&
        ::access(candidate.c_str(), X_OK) == 0) {
      const std::filesystem::path canonical =
          std::filesystem::canonical(candidate, error);
      if (!error && canonical.is_absolute()) {
        return canonical.string();
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    begin = end + 1U;
  }
  return libtmux::unexpected(
      ToolError{false, "tmux executable was not found on the POSIX search path"});
#endif
}

std::optional<ShellCommandCompletion>
shell_command_completion(std::string_view capture, std::string_view marker,
                         std::size_t search_begin) {
  const std::string boundary = "\n" + std::string{marker} + ":BEGIN";
  const auto boundary_begin = capture.find(boundary, search_begin);
  std::size_t text_begin = search_begin;
  if (boundary_begin != std::string_view::npos) {
    const std::size_t padding_begin = boundary_begin + boundary.size();
    const auto boundary_end = capture.find('\n', padding_begin);
    if (boundary_end != std::string_view::npos &&
        std::ranges::all_of(capture.substr(padding_begin, boundary_end - padding_begin),
                            [](const char value) { return value == ' '; })) {
      text_begin = boundary_end + 1U;
    }
  }
  const std::string prefix = "\n" + std::string{marker} + ":";
  const auto record_begin = capture.find(prefix, text_begin);
  if (record_begin == std::string_view::npos) {
    return std::nullopt;
  }
  const std::size_t status_begin = record_begin + prefix.size();
  const auto status_end = capture.find('\n', status_begin);
  if (status_end == std::string_view::npos || status_end == status_begin) {
    return std::nullopt;
  }
  std::size_t status_value_end = status_end;
  while (status_value_end > status_begin && capture[status_value_end - 1U] == ' ') {
    --status_value_end;
  }
  int status = 0;
  const char* const first = capture.data() + status_begin;
  const char* const last = capture.data() + status_value_end;
  const auto parsed = std::from_chars(first, last, status);
  if (parsed.ec != std::errc{} || parsed.ptr != last || status < 0 || status > 255) {
    return std::nullopt;
  }
  return ShellCommandCompletion{
      .exit_code = status, .text_begin = text_begin, .record_begin = record_begin};
}

std::optional<std::string> parse_linux_process_generation(std::string_view stat) {
  const std::size_t comm_end = stat.rfind(')');
  if (comm_end == std::string_view::npos || comm_end + 2U > stat.size() ||
      stat[comm_end + 1U] != ' ') {
    return std::nullopt;
  }
  std::istringstream fields{std::string{stat.substr(comm_end + 2U)}};
  std::string field;
  for (std::size_t number = 3U; number < 22U; ++number) {
    if (!(fields >> field)) {
      return std::nullopt;
    }
  }
  if (!(fields >> field)) {
    return std::nullopt;
  }
  std::uint64_t ticks = 0U;
  const auto parsed = std::from_chars(field.data(), field.data() + field.size(), ticks);
  if (parsed.ec != std::errc{} || parsed.ptr != field.data() + field.size() ||
      ticks == 0U) {
    return std::nullopt;
  }
  return std::to_string(ticks);
}

namespace {

constexpr std::array<std::string_view, 11> kPaneInputFields{
    "pane_id",        "window_id",         "session_id",          "pid",
    "start_time",     "pane_synchronized", "pane_in_mode",        "pane_dead",
    "pane_input_off", "window_index",      "pane_current_command"};

constexpr std::array<std::string_view, 8> kPaneInputClientFields{
    "client_control_mode", "session_id", "window_id", "window_index", "pane_id",
    "window_zoomed_flag",  "pid",        "start_time"};

[[nodiscard]] bool canonical_number(std::string_view value) {
  if (value.empty() || (value.size() > 1U && value.front() == '0')) {
    return false;
  }
  std::uint64_t parsed = 0U;
  const auto answer =
      std::from_chars(value.data(), value.data() + value.size(), parsed);
  return answer.ec == std::errc{} && answer.ptr == value.data() + value.size();
}

[[nodiscard]] bool canonical_tmux_number(std::string_view value) {
  if (value.empty() || (value.size() > 1U && value.front() == '0')) {
    return false;
  }
  std::uint32_t parsed = 0U;
  const auto answer =
      std::from_chars(value.data(), value.data() + value.size(), parsed);
  return answer.ec == std::errc{} && answer.ptr == value.data() + value.size();
}

[[nodiscard]] bool canonical_id(std::string_view value, char prefix) {
  return value.size() > 1U && value.front() == prefix &&
         canonical_tmux_number(value.substr(1U));
}

[[nodiscard]] bool supported_posix_shell(std::string_view command) {
  const std::string_view basename = shell_name(command);
  constexpr std::array<std::string_view, 8> shells{"sh",  "ash",  "bash",  "dash",
                                                   "ksh", "mksh", "pdksh", "zsh"};
  return std::ranges::find(shells, basename) != shells.end();
}

struct PaneInputRow {
  std::string pane_id;
  std::string window_id;
  std::uint32_t window_index{};
  std::string session_id;
  std::uint64_t server_pid{};
  std::uint64_t server_start_time{};
  bool synchronized{};
  std::uint64_t mode{};
  bool dead{};
  bool input_off{};
  std::string command;
};

[[nodiscard]] ToolError invalid_pane_snapshot(std::string_view source_pane_id) {
  return ToolError{false, "tmux returned an invalid pane input snapshot for pane " +
                              std::string{source_pane_id}};
}

[[nodiscard]] ToolError invalid_pane_caller() {
  return ToolError{false, "pane input is refused because the caller identity is "
                          "incomplete, malformed, or inconsistent"};
}

} // namespace

// The server generation a pane-echo record is keyed by. `server.socket_path()`
// rather than `preflight.endpoint_path`: `wait_for_text` reads the same
// record back from the socket path alone, before any pane-input preflight has
// resolved an endpoint, so the two sides must agree on which string names the
// server.
[[nodiscard]] detail::PaneServerIdentity
pane_server_identity(const Server& server,
                     const detail::PaneInputPreflight& preflight) {
  return detail::PaneServerIdentity{.socket_path = std::string{server.socket_path()},
                                    .server_pid = preflight.server_pid,
                                    .server_start_time = preflight.server_start_time};
}

// Bound memory opportunistically: every pane-input dispatch already has a
// server-wide pane listing on hand, so a stale pane-echo record is dropped
// the next time any pane is written to, without a listing of its own.
void prune_dead_pane_echoes(const Server& server,
                            const detail::PaneInputPreflight& preflight) {
  detail::prune_dead_panes(pane_server_identity(server, preflight),
                           std::set<std::string>{preflight.all_pane_ids.begin(),
                                                 preflight.all_pane_ids.end()});
}

libtmux::expected<PaneInputCaller, ToolError>
parse_pane_input_caller(std::optional<std::string> tmux,
                        std::optional<std::string> tmux_pane,
                        const std::filesystem::path& selected_socket_path) {
  if (!tmux.has_value() && !tmux_pane.has_value()) {
    return PaneInputCaller::detached();
  }
  if (!tmux.has_value() || !tmux_pane.has_value() || tmux->empty() ||
      !canonical_id(*tmux_pane, '%')) {
    return libtmux::unexpected(invalid_pane_caller());
  }

  const std::size_t session_separator = tmux->rfind(',');
  const std::size_t pid_separator = session_separator == std::string::npos
                                        ? std::string::npos
                                        : tmux->rfind(',', session_separator - 1U);
  if (pid_separator == std::string::npos || session_separator == std::string::npos ||
      pid_separator == 0U || pid_separator + 1U == session_separator ||
      session_separator + 1U == tmux->size()) {
    return libtmux::unexpected(invalid_pane_caller());
  }
  const std::string_view pid_text{tmux->data() + pid_separator + 1U,
                                  session_separator - pid_separator - 1U};
  const std::string_view session_text{tmux->data() + session_separator + 1U,
                                      tmux->size() - session_separator - 1U};
  if (!canonical_number(pid_text) || pid_text == "0" ||
      !canonical_tmux_number(session_text)) {
    return libtmux::unexpected(invalid_pane_caller());
  }
  std::uint64_t server_pid = 0U;
  const auto parsed =
      std::from_chars(pid_text.data(), pid_text.data() + pid_text.size(), server_pid);
  if (parsed.ec != std::errc{} || parsed.ptr != pid_text.data() + pid_text.size()) {
    return libtmux::unexpected(invalid_pane_caller());
  }

  const std::string caller_socket_text = tmux->substr(0U, pid_separator);
  const std::string selected_socket_text = selected_socket_path.string();
  const auto caller_endpoint = pane_input_endpoint_identity(caller_socket_text);
  const auto selected_endpoint = pane_input_endpoint_identity(selected_socket_text);
  if (!caller_endpoint.has_value() || !selected_endpoint.has_value()) {
    return libtmux::unexpected(invalid_pane_caller());
  }
  const std::string session_id = "$" + std::string{session_text};
  if (*caller_endpoint != *selected_endpoint) {
    return PaneInputCaller::foreign(std::move(*tmux_pane), session_id, server_pid,
                                    *caller_endpoint);
  }
  return PaneInputCaller::selected(std::move(*tmux_pane), session_id, server_pid,
                                   *caller_endpoint);
}

libtmux::expected<PaneInputPreflight, ToolError>
parse_pane_input_snapshot(std::string_view source_pane_id, std::string raw,
                          PaneInputScope scope, std::string clients,
                          PaneInputCaller caller) {
  if (!canonical_id(source_pane_id, '%') || raw.empty() || raw.back() != '\n' ||
      raw.front() == '\n' || raw.find("\n\n") != std::string::npos) {
    return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
  }
  const auto snapshot = Snapshot::from_recording(kPaneInputFields, std::move(raw));
  if (snapshot == nullptr || snapshot->rows().empty()) {
    return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
  }

  std::vector<PaneInputRow> rows;
  rows.reserve(snapshot->rows().size());
  std::map<std::string, std::size_t, std::less<>> pane_rows;
  using PaneInputPlacement = std::tuple<std::string, std::string, std::uint32_t>;
  std::map<std::string, std::set<PaneInputPlacement>, std::less<>> pane_placements;
  std::map<std::string, std::set<std::string, std::less<>>, std::less<>> window_panes;
  std::map<std::string, std::set<PaneInputPlacement>, std::less<>> window_placements;
  std::map<std::pair<std::string, std::uint32_t>, std::string> session_indices;
  std::uint64_t server_pid = 0U;
  std::uint64_t server_start_time = 0U;
  for (const auto& values : snapshot->rows()) {
    if (!canonical_id(values[0], '%') || !canonical_id(values[1], '@') ||
        !canonical_id(values[2], '$') || !canonical_number(values[3]) ||
        values[3] == "0" || !canonical_number(values[4]) || values[4] == "0" ||
        (values[5] != "0" && values[5] != "1") || !canonical_number(values[6]) ||
        (values[7] != "0" && values[7] != "1") ||
        (values[8] != "0" && values[8] != "1") || !canonical_tmux_number(values[9]) ||
        values[10].empty()) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    std::uint64_t mode = 0U;
    const auto parsed =
        std::from_chars(values[6].data(), values[6].data() + values[6].size(), mode);
    std::uint64_t row_server_pid = 0U;
    const auto parsed_pid = std::from_chars(
        values[3].data(), values[3].data() + values[3].size(), row_server_pid);
    std::uint64_t row_server_start_time = 0U;
    const auto parsed_start_time = std::from_chars(
        values[4].data(), values[4].data() + values[4].size(), row_server_start_time);
    std::uint32_t window_index = 0U;
    const auto parsed_window_index = std::from_chars(
        values[9].data(), values[9].data() + values[9].size(), window_index);
    if (parsed.ec != std::errc{} || parsed.ptr != values[6].data() + values[6].size() ||
        parsed_pid.ec != std::errc{} ||
        parsed_pid.ptr != values[3].data() + values[3].size() ||
        parsed_start_time.ec != std::errc{} ||
        parsed_start_time.ptr != values[4].data() + values[4].size() ||
        parsed_window_index.ec != std::errc{} ||
        parsed_window_index.ptr != values[9].data() + values[9].size() ||
        (server_pid != 0U && row_server_pid != server_pid) ||
        (server_start_time != 0U && row_server_start_time != server_start_time)) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    if (server_pid == 0U) {
      server_pid = row_server_pid;
      server_start_time = row_server_start_time;
    }
    PaneInputRow row{.pane_id = std::string{values[0]},
                     .window_id = std::string{values[1]},
                     .window_index = window_index,
                     .session_id = std::string{values[2]},
                     .server_pid = row_server_pid,
                     .server_start_time = row_server_start_time,
                     .synchronized = values[5] == "1",
                     .mode = mode,
                     .dead = values[7] == "1",
                     .input_off = values[8] == "1",
                     .command = std::string{values[10]}};
    const PaneInputPlacement placement{row.session_id, row.window_id, row.window_index};
    if (!pane_placements[row.pane_id].emplace(placement).second) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    window_panes[row.window_id].emplace(row.pane_id);
    window_placements[row.window_id].emplace(placement);
    const auto [indexed_window, unique_index] = session_indices.try_emplace(
        std::pair{row.session_id, row.window_index}, row.window_id);
    if (!unique_index && indexed_window->second != row.window_id) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    const auto [known, first_placement] =
        pane_rows.try_emplace(row.pane_id, rows.size());
    if (!first_placement) {
      const PaneInputRow& same_pane = rows[known->second];
      if (same_pane.window_id != row.window_id ||
          same_pane.server_pid != row.server_pid ||
          same_pane.server_start_time != row.server_start_time ||
          same_pane.synchronized != row.synchronized || same_pane.mode != row.mode ||
          same_pane.dead != row.dead || same_pane.input_off != row.input_off ||
          same_pane.command != row.command) {
        return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
      }
    }
    rows.push_back(std::move(row));
  }
  for (const auto& [window_id, panes] : window_panes) {
    for (const std::string& pane_id : panes) {
      for (const PaneInputPlacement& placement : window_placements.at(window_id)) {
        if (!pane_placements.at(pane_id).contains(placement)) {
          return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
        }
      }
    }
  }

  const auto source = std::ranges::find(rows, source_pane_id, &PaneInputRow::pane_id);
  if (source == rows.end()) {
    return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
  }
  if (caller.relation == PaneInputCallerRelation::selected) {
    const auto caller_row = std::ranges::find_if(rows, [&](const PaneInputRow& row) {
      return row.pane_id == caller.pane_id && row.session_id == caller.session_id;
    });
    if (caller_row == rows.end() || caller_row->server_pid != caller.server_pid) {
      return libtmux::unexpected(invalid_pane_caller());
    }
  }

  std::set<std::string, std::less<>> attended;
  std::vector<PaneInputClientState> terminal_clients;
  if (!clients.empty()) {
    if (clients.back() != '\n' || clients.front() == '\n' ||
        clients.find("\n\n") != std::string::npos) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    const auto client_snapshot =
        Snapshot::from_recording(kPaneInputClientFields, std::move(clients));
    if (client_snapshot == nullptr || client_snapshot->rows().empty()) {
      return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
    }
    for (const auto& values : client_snapshot->rows()) {
      if (values[0] != "0" && values[0] != "1") {
        return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
      }
      if (values[0] == "1") {
        continue;
      }
      if (!canonical_id(values[1], '$') || !canonical_id(values[2], '@') ||
          !canonical_tmux_number(values[3]) || !canonical_id(values[4], '%') ||
          (values[5] != "0" && values[5] != "1") || !canonical_number(values[6]) ||
          values[6] == "0" || !canonical_number(values[7]) || values[7] == "0") {
        return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
      }
      std::uint32_t window_index = 0U;
      const auto parsed_window_index = std::from_chars(
          values[3].data(), values[3].data() + values[3].size(), window_index);
      std::uint64_t client_server_pid = 0U;
      const auto parsed_pid = std::from_chars(
          values[6].data(), values[6].data() + values[6].size(), client_server_pid);
      std::uint64_t client_server_start_time = 0U;
      const auto parsed_start_time =
          std::from_chars(values[7].data(), values[7].data() + values[7].size(),
                          client_server_start_time);
      if (parsed_window_index.ec != std::errc{} ||
          parsed_window_index.ptr != values[3].data() + values[3].size() ||
          parsed_pid.ec != std::errc{} ||
          parsed_pid.ptr != values[6].data() + values[6].size() ||
          parsed_start_time.ec != std::errc{} ||
          parsed_start_time.ptr != values[7].data() + values[7].size() ||
          client_server_pid != server_pid ||
          client_server_start_time != server_start_time) {
        return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
      }
      const auto active = std::ranges::find_if(rows, [&](const PaneInputRow& row) {
        return row.session_id == values[1] && row.window_id == values[2] &&
               row.window_index == window_index && row.pane_id == values[4];
      });
      if (active == rows.end()) {
        return libtmux::unexpected(invalid_pane_snapshot(source_pane_id));
      }
      terminal_clients.push_back(PaneInputClientState{
          .session_id = std::string{values[1]},
          .window_id = std::string{values[2]},
          .window_index = window_index,
          .pane_id = std::string{values[4]},
          .zoomed = values[5] == "1",
      });
      if (values[5] == "1") {
        attended.emplace(active->pane_id);
      } else {
        for (const PaneInputRow& row : rows) {
          if (row.session_id == active->session_id &&
              row.window_id == active->window_id &&
              row.window_index == active->window_index) {
            attended.emplace(row.pane_id);
          }
        }
      }
    }
  }
  std::ranges::sort(terminal_clients);
  std::vector<const PaneInputRow*> configured;
  if (scope == PaneInputScope::target_only || !source->synchronized) {
    configured.push_back(&*source);
  } else {
    std::set<std::string, std::less<>> configured_ids;
    for (const PaneInputRow& row : rows) {
      if (row.window_id == source->window_id && row.synchronized &&
          configured_ids.emplace(row.pane_id).second) {
        configured.push_back(&row);
      }
    }
  }
  std::ranges::sort(configured, {},
                    [](const PaneInputRow* row) { return row->pane_id; });

  PaneInputPreflight result{.configured_pane_ids = {},
                            .configured_state = {},
                            .terminal_clients = std::move(terminal_clients),
                            .caller = caller,
                            .endpoint_path = {},
                            .window_id = source->window_id,
                            .server_pid = source->server_pid,
                            .server_start_time = source->server_start_time,
                            .server_process_generation = {},
                            .foreground_command = source->command,
                            .all_pane_ids = {}};
  result.configured_pane_ids.reserve(configured.size());
  for (const PaneInputRow* row : configured) {
    if (row->dead) {
      return libtmux::unexpected(ToolError{
          false, "pane " + row->pane_id +
                     " input is refused because its configured process is dead"});
    }
    if (row->input_off) {
      return libtmux::unexpected(
          ToolError{false, "pane " + row->pane_id +
                               " input is refused because tmux input is disabled"});
    }
    if (row->mode != 0U) {
      return libtmux::unexpected(ToolError{
          false, "pane " + row->pane_id +
                     " input is refused because its human-owned mode is active; "
                     "capture pane content and wait for the mode to end"});
    }
    if (caller.relation == PaneInputCallerRelation::selected &&
        row->pane_id == caller.pane_id) {
      return libtmux::unexpected(
          ToolError{false, "pane " + row->pane_id +
                               " input is refused because it belongs to the caller"});
    }
    if (attended.contains(row->pane_id)) {
      return libtmux::unexpected(ToolError{
          false, "pane " + row->pane_id +
                     " input is refused because a terminal client attends it"});
    }
    result.configured_pane_ids.push_back(row->pane_id);
  }
  const std::set<std::string, std::less<>> configured_ids{
      result.configured_pane_ids.begin(), result.configured_pane_ids.end()};
  for (const PaneInputRow& row : rows) {
    if (configured_ids.contains(row.pane_id)) {
      result.configured_state.push_back(PaneInputMemberState{
          .pane_id = row.pane_id,
          .window_id = row.window_id,
          .window_index = row.window_index,
          .session_id = row.session_id,
          .synchronized = row.synchronized,
          .mode = row.mode,
          .dead = row.dead,
          .input_off = row.input_off,
      });
    }
  }
  std::ranges::sort(result.configured_state);
  if (scope == PaneInputScope::singular_target ||
      scope == PaneInputScope::singular_posix_shell) {
    if (result.configured_pane_ids.size() != 1U) {
      std::string ids;
      for (const std::string& id : result.configured_pane_ids) {
        ids += ids.empty() ? id : ", " + id;
      }
      return libtmux::unexpected(ToolError{
          false,
          "run_shell_command requires one configured pane target; configured IDs "
          "are " +
              ids +
              "; disable synchronize-panes or use a source pane whose effective "
              "synchronize-panes state is off"});
    }
    if (scope == PaneInputScope::singular_posix_shell &&
        !supported_posix_shell(result.foreground_command)) {
      return libtmux::unexpected(ToolError{
          false, "run_shell_command requires a supported POSIX shell in pane " +
                     std::string{source_pane_id}});
    }
  }
  // `pane_rows` already has exactly one entry per unique pane id across the
  // whole server (`list-panes -a`), so this rides along for free rather than
  // paying for a listing of its own.
  result.all_pane_ids.reserve(pane_rows.size());
  for (const auto& [pane_id, first_row_index] : pane_rows) {
    result.all_pane_ids.push_back(pane_id);
  }
  return result;
}

[[nodiscard]] static std::optional<std::string>
process_generation(std::uint64_t process_id) noexcept;

[[nodiscard]] static libtmux::expected<std::string, ToolError>
retained_pane_input_endpoint(const Pane& pane) {
  const auto session = pane.session();
  if (!session.has_value()) {
    return libtmux::unexpected(tmux_error(session.error()));
  }
  const auto endpoint = session->attach_command();
  if (!endpoint.has_value()) {
    return libtmux::unexpected(tmux_error(endpoint.error()));
  }
  const std::vector<std::string>& route = endpoint->argv();
  if (route.size() < 3U || route[1] != "-S" ||
      !std::filesystem::path{route[2]}.is_absolute() ||
      contains_control_byte(route[2])) {
    return libtmux::unexpected(
        ToolError{false, "pane input requires a retained POSIX tmux endpoint"});
  }
  return route[2];
}

libtmux::expected<PaneInputPreflight, ToolError>
preflight_pane_input(const Server& server, std::string_view source_pane_id,
                     PaneInputScope scope) {
  const auto pane = server.pane(source_pane_id);
  if (!pane.has_value()) {
    return libtmux::unexpected(tmux_error(pane.error()));
  }
  const auto endpoint = retained_pane_input_endpoint(*pane);
  if (!endpoint.has_value()) {
    return libtmux::unexpected(endpoint.error());
  }
  const auto panes = server.run(
      {"list-panes", "-a", "-F", libtmux::Snapshot::format_request(kPaneInputFields)});
  if (!panes.has_value()) {
    return libtmux::unexpected(tmux_error(panes.error()));
  }
  const auto clients =
      server.run({"list-clients", "-F",
                  libtmux::Snapshot::format_request(kPaneInputClientFields)});
  if (!clients.has_value()) {
    return libtmux::unexpected(tmux_error(clients.error()));
  }
  auto caller = parse_pane_input_caller(environment_value("TMUX"),
                                        environment_value("TMUX_PANE"), *endpoint);
  if (!caller.has_value()) {
    return libtmux::unexpected(caller.error());
  }
  auto parsed = parse_pane_input_snapshot(source_pane_id, *panes, scope, *clients,
                                          std::move(*caller));
  if (!parsed.has_value()) {
    return parsed;
  }
  if (auto generation = process_generation(parsed->server_pid);
      generation.has_value()) {
    parsed->server_process_generation = std::move(*generation);
  }
  parsed->endpoint_path = *endpoint;
  return parsed;
}

libtmux::expected<PaneInputLease, ToolError>
reserve_pane_input(const PaneInputPreflight& preflight, PaneInputReservationKind kind,
                   std::string_view tool_name) {
  return detail::reserve_pane_input(preflight.endpoint_path, preflight.server_pid,
                                    preflight.server_start_time,
                                    preflight.configured_pane_ids, kind, tool_name);
}

bool same_pane_input_route(const PaneInputPreflight& initial,
                           const PaneInputPreflight& final) {
  return initial.configured_pane_ids == final.configured_pane_ids &&
         initial.configured_state == final.configured_state &&
         initial.terminal_clients == final.terminal_clients &&
         initial.caller == final.caller && initial.window_id == final.window_id &&
         initial.server_pid == final.server_pid &&
         initial.server_start_time == final.server_start_time &&
         initial.server_process_generation == final.server_process_generation;
}

bool same_shell_input_route(const PaneInputPreflight& initial,
                            const PaneInputPreflight& final) {
  return same_pane_input_route(initial, final) &&
         initial.foreground_command == final.foreground_command;
}

ToolError changed_pane_input_route(std::string_view tool_name) {
  return ToolError{false, std::string{tool_name} +
                              " refuses because the pane input route changed before "
                              "dispatch; no input was sent"};
}

ToolError cancelled() { return ToolError{false, "request cancelled"}; }

libtmux::expected<PaneInputPreflight, ToolError>
await_shell_start(const Server& server, std::string_view pane_id,
                  std::string_view tmux_executable, const CallContext& context,
                  std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::min(timeout, std::chrono::milliseconds{500});
  auto initial = preflight_pane_input(server, pane_id, PaneInputScope::singular_target);
  if (!initial.has_value()) {
    return initial;
  }
  if (supported_posix_shell(initial->foreground_command)) {
    return initial;
  }
  const ToolError unsupported{
      false, "run_shell_command requires a supported POSIX shell in pane " +
                 std::string{pane_id}};
  const auto query =
      [&](const CommandRequest& request) -> libtmux::expected<std::string, ToolError> {
    if (context.cancelled()) {
      return libtmux::unexpected(cancelled());
    }
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    if (remaining <= std::chrono::milliseconds::zero()) {
      return libtmux::unexpected(unsupported);
    }
    auto answer = server.run(request, remaining);
    if (context.cancelled()) {
      return libtmux::unexpected(cancelled());
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      return libtmux::unexpected(unsupported);
    }
    return answer.has_value()
               ? libtmux::expected<std::string, ToolError>{*std::move(answer)}
               : libtmux::unexpected(tmux_error(answer.error()));
  };
  std::string command = initial->foreground_command;
  // tmux's forkpty parent can answer before the child execs its shell.
  while (shell_name(command) == "tmux" ||
         shell_name(command) == shell_name(tmux_executable)) {
    const auto captured =
        query({"capture-pane", "-p", "-S", "-", "-t", std::string{pane_id}});
    if (!captured.has_value()) {
      return libtmux::unexpected(captured.error());
    }
    const auto current = query({"display-message", "-p", "-t", std::string{pane_id},
                                "#{pane_current_command}"});
    if (!current.has_value()) {
      return libtmux::unexpected(current.error());
    }
    command = *current;
    if (!command.empty() && command.back() == '\n') {
      command.pop_back();
    }
    if (supported_posix_shell(command)) {
      auto ready =
          preflight_pane_input(server, pane_id, PaneInputScope::singular_posix_shell);
      if (!ready.has_value()) {
        return ready;
      }
      if (!same_pane_input_route(*initial, *ready)) {
        return libtmux::unexpected(changed_pane_input_route("run_shell_command"));
      }
      return ready;
    }
    if (captured->find_first_not_of(" \r\n") != std::string::npos) {
      return libtmux::unexpected(unsupported);
    }
    std::this_thread::sleep_until(std::min(
        deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds{20}));
  }
  return libtmux::unexpected(unsupported);
}

[[nodiscard]] static bool pane_identity_settled(std::string raw,
                                                std::string_view pane_id,
                                                std::uint64_t server_pid,
                                                std::uint64_t server_start_time) {
  constexpr std::array<std::string_view, 4> fields{"pane_id", "pid", "start_time",
                                                   "pane_dead"};
  if (raw.empty() || raw.back() != '\n' || raw.front() == '\n' ||
      raw.find("\n\n") != std::string::npos) {
    return false;
  }
  const auto snapshot = Snapshot::from_recording(fields, std::move(raw));
  if (snapshot == nullptr || snapshot->rows().empty()) {
    return false;
  }
  std::optional<bool> matching_dead;
  for (const auto& values : snapshot->rows()) {
    if (!canonical_id(values[0], '%') || !canonical_number(values[1]) ||
        values[1] == "0" || !canonical_number(values[2]) || values[2] == "0" ||
        (values[3] != "0" && values[3] != "1")) {
      return false;
    }
    std::uint64_t row_pid = 0U;
    const auto parsed =
        std::from_chars(values[1].data(), values[1].data() + values[1].size(), row_pid);
    std::uint64_t row_start_time = 0U;
    const auto parsed_start = std::from_chars(
        values[2].data(), values[2].data() + values[2].size(), row_start_time);
    if (parsed.ec != std::errc{} || parsed.ptr != values[1].data() + values[1].size()) {
      return false;
    }
    if (parsed_start.ec != std::errc{} ||
        parsed_start.ptr != values[2].data() + values[2].size()) {
      return false;
    }
    if (row_pid != server_pid || row_start_time != server_start_time) {
      return false;
    }
    if (values[0] == pane_id) {
      const bool dead = values[3] == "1";
      if (matching_dead.has_value() && *matching_dead != dead) {
        return false;
      }
      matching_dead = dead;
    }
  }
  return !matching_dead.has_value() || *matching_dead;
}

[[nodiscard]] static std::optional<std::string>
process_generation(std::uint64_t process_id) noexcept {
#if defined(_WIN32)
  // Safe only while pane input is itself unreachable here: psmux offers no
  // process table to read a start time from, so a replaced daemon cannot be
  // told from the one that was reserved against. The library refuses pane
  // input on this platform first, which is what keeps the pairing honest. A
  // psmux that grows pane input needs a generation source before it does.
  static_cast<void>(process_id);
  return std::nullopt;
#else
  if (process_id == 0U ||
      process_id > static_cast<std::uint64_t>(std::numeric_limits<pid_t>::max())) {
    return std::nullopt;
  }
  try {
#if defined(__linux__)
    std::ifstream process{"/proc/" + std::to_string(process_id) + "/stat"};
    std::string stat;
    if (!std::getline(process, stat)) {
      return std::nullopt;
    }
    return parse_linux_process_generation(stat);
#elif defined(__APPLE__)
    struct kinfo_proc process {};
    std::size_t size = sizeof(process);
    int query[4]{CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(process_id)};
    if (::sysctl(query, 4U, &process, &size, nullptr, 0U) != 0 ||
        size != sizeof(process) || process.kp_proc.p_starttime.tv_sec <= 0) {
      return std::nullopt;
    }
    return std::to_string(process.kp_proc.p_starttime.tv_sec) + ":" +
           std::to_string(process.kp_proc.p_starttime.tv_usec);
#else
    static_cast<void>(process_id);
    return std::nullopt;
#endif
  } catch (...) {
    return std::nullopt;
  }
#endif
}

[[nodiscard]] static bool
process_identity_absent(std::uint64_t process_id, std::uint64_t server_start_time,
                        std::string_view captured_generation) noexcept {
#if defined(_WIN32)
  static_cast<void>(process_id);
  static_cast<void>(server_start_time);
  static_cast<void>(captured_generation);
  return false;
#else
  if (process_id == 0U || server_start_time == 0U ||
      process_id > static_cast<std::uint64_t>(std::numeric_limits<pid_t>::max())) {
    return false;
  }
  errno = 0;
  if (::kill(static_cast<pid_t>(process_id), 0) == -1) {
    return errno == ESRCH;
  }
  if (captured_generation.empty()) {
    return false;
  }
  const auto current_generation = process_generation(process_id);
  return current_generation.has_value() && *current_generation != captured_generation;
#endif
}

void retain_run_until_proven_complete(PaneInputLease lease, Server server, Pane pane,
                                      std::string marker,
                                      const PaneInputPreflight& preflight) noexcept {
  class Settlement final {
  public:
    explicit Settlement(PaneInputLease lease) : lease_{std::move(lease)} {}

    ~Settlement() {
      if (!settled_.load(std::memory_order_acquire)) {
        lease_.abandon();
      }
    }

    [[nodiscard]] bool settled() const noexcept {
      return settled_.load(std::memory_order_acquire);
    }

    void settle() {
      bool expected = false;
      if (settled_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        lease_.release();
      }
    }

    void prove_completion_with(std::function<bool()> proves_complete) {
      lease_.prove_completion_with(std::move(proves_complete));
    }

  private:
    PaneInputLease lease_;
    std::atomic_bool settled_{};
  };

  try {
    auto settlement = std::make_shared<Settlement>(std::move(lease));
    const std::string pane_id{pane.id().str()};
    const std::string endpoint = preflight.endpoint_path;
    const auto retained_endpoint = pane_input_endpoint_identity(endpoint);
    const auto same_endpoint = [endpoint, retained_endpoint] {
      return retained_endpoint.has_value() &&
             pane_input_endpoint_identity(endpoint) == retained_endpoint;
    };
    const auto watch = [settlement](auto prove) mutable {
      try {
        if (prove_pane_input_settlement([&] { return settlement->settled(); },
                                        std::move(prove),
                                        [](std::chrono::milliseconds delay) {
                                          std::this_thread::sleep_for(delay);
                                        })) {
          settlement->settle();
        }
      } catch (...) {
      }
    };
    const auto launch = [&](auto prove) {
      try {
        std::thread{watch, std::move(prove)}.detach();
      } catch (...) {
      }
    };

    const auto command_finished = [server, pane_id, marker = std::move(marker),
                                   same_endpoint] {
      if (!same_endpoint()) {
        return false;
      }
      const auto captured =
          server.run({"capture-pane", "-p", "-t", pane_id, "-S", "-", "-J"},
                     kPaneInputSettlementProofTimeout);
      return captured.has_value() && same_endpoint() &&
             shell_command_completion(*captured, marker).has_value();
    };
    const auto pane_replaced = [server, pane_id, server_pid = preflight.server_pid,
                                server_start_time = preflight.server_start_time,
                                same_endpoint] {
      if (!same_endpoint()) {
        return false;
      }
      constexpr std::array<std::string_view, 4> fields{"pane_id", "pid", "start_time",
                                                       "pane_dead"};
      const auto panes = server.run(
          {"list-panes", "-a", "-F", libtmux::Snapshot::format_request(fields)},
          kPaneInputSettlementProofTimeout);
      return panes.has_value() && same_endpoint() &&
             pane_identity_settled(*panes, pane_id, server_pid, server_start_time);
    };
    const auto server_gone = [server_pid = preflight.server_pid,
                              server_start_time = preflight.server_start_time,
                              process_generation =
                                  preflight.server_process_generation] {
      return process_identity_absent(server_pid, server_start_time, process_generation);
    };
    // The watchers below give up after about a second. A run that finishes
    // later is proved by whichever request next wants the pane, so it is never
    // locked for the life of this process by a command that has already ended.
    settlement->prove_completion_with([command_finished, pane_replaced, server_gone] {
      return command_finished() || pane_replaced() || server_gone();
    });
    launch(command_finished);
    launch(pane_replaced);
    launch(server_gone);
  } catch (...) {
    lease.abandon();
  }
}

// `#{session_attached}` counts every attached
// client, including this process's own `wait_for_text` control connection.
// Only queried when tmux's own raw count found somebody - a session nobody
// has touched costs no extra round trip - and only the pids this process
// itself is not currently observing through count as really attached.
long long external_client_count(const Server& server, const Session& session) {
  const long long raw_count = session.client_count();
  if (raw_count == 0) {
    return 0;
  }
  const auto clients = server.run(
      {"list-clients", "-t", std::string{session.id().str()}, "-F", "#{client_pid}"});
  if (!clients.has_value()) {
    // A failed query is not evidence nobody is attached; fall back to
    // tmux's own raw count rather than report a confident-looking zero.
    return raw_count;
  }
  long long external = 0;
  std::size_t start = 0;
  const std::string& text = *clients;
  while (start <= text.size()) {
    const auto newline = text.find('\n', start);
    const std::string_view line =
        newline == std::string::npos
            ? std::string_view{text}.substr(start)
            : std::string_view{text}.substr(start, newline - start);
    if (!line.empty()) {
      std::int64_t pid = 0;
      const auto [parsed, error] =
          std::from_chars(line.data(), line.data() + line.size(), pid);
      if (error == std::errc{} && parsed == line.data() + line.size() &&
          !is_own_observation_client(pid)) {
        ++external;
      }
    }
    if (newline == std::string::npos) {
      break;
    }
    start = newline + 1U;
  }
  return external;
}

StructuredValue session_value(const Server& server, const Session& session) {
  return encode_row(SessionRow{session, external_client_count(server, session)},
                    session_fields);
}

StructuredValue window_value(const Window& window) {
  return encode_row(window, window_fields);
}

StructuredValue pane_value(const Pane& pane) { return encode_row(pane, pane_fields); }

libtmux::expected<BoundedRegex, std::string>
BoundedRegex::compile(std::string_view pattern) {
  std::vector<Atom> atoms;
  bool escaped = false;
  for (const char value : pattern) {
    if (escaped) {
      atoms.push_back(Atom{.value = value});
      escaped = false;
      continue;
    }
    if (value == '\\') {
      escaped = true;
      continue;
    }
    if (value == '*') {
      if (atoms.empty() || atoms.back().repeated) {
        return libtmux::unexpected(std::string{"misplaced regex repetition"});
      }
      atoms.back().repeated = true;
      continue;
    }
    if (value == '.') {
      atoms.push_back(Atom{.any = true});
      continue;
    }
    if (std::string_view{"+?[](){}|^$"}.find(value) != std::string_view::npos) {
      return libtmux::unexpected(
          std::string{"unsupported regex operator; escape it for a literal"});
    }
    atoms.push_back(Atom{.value = value});
  }
  if (escaped || atoms.empty()) {
    return libtmux::unexpected(std::string{"incomplete or empty regex"});
  }
  return BoundedRegex{std::move(atoms)};
}

libtmux::expected<bool, std::string>
BoundedRegex::search(std::string_view text, std::size_t& remaining_work) const {
  const auto charge = [&remaining_work](std::size_t work) {
    if (work > remaining_work) {
      return false;
    }
    remaining_work -= work;
    return true;
  };
  if (!charge(atoms_.size())) {
    return libtmux::unexpected(std::string{"search matching work limit exceeded"});
  }
  std::vector<bool> previous(atoms_.size() + 1U);
  std::vector<bool> next(atoms_.size() + 1U);
  previous[0] = true;
  for (std::size_t index = 1U; index <= atoms_.size(); ++index) {
    previous[index] = atoms_[index - 1U].repeated && previous[index - 1U];
  }
  if (previous.back()) {
    return true;
  }
  for (const char character : text) {
    if (!charge(atoms_.size())) {
      return libtmux::unexpected(std::string{"search matching work limit exceeded"});
    }
    next.assign(atoms_.size() + 1U, false);
    next[0] = true;
    for (std::size_t index = 1U; index <= atoms_.size(); ++index) {
      const Atom& atom = atoms_[index - 1U];
      const bool matches = atom.any || atom.value == character;
      next[index] = atom.repeated ? next[index - 1U] || (matches && previous[index])
                                  : matches && previous[index - 1U];
    }
    if (next.back()) {
      return true;
    }
    previous.swap(next);
  }
  return false;
}
} // namespace libtmux::mcp::detail
