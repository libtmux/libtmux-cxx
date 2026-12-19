#include "libtmux/wait.hpp"

#include "support_versions.hpp"
#include "wait_capture.hpp"

#include "libtmux/capture.hpp"
#include "libtmux/control.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/format.hpp"
#include "libtmux/notification.hpp"
#include "libtmux/server.hpp"
#include "libtmux/snapshot.hpp"
#include "libtmux/target.hpp"
#include <array>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN
namespace {

using detail::PaneCursor;

class Deadline {
public:
  explicit Deadline(std::chrono::milliseconds budget)
      : started_{std::chrono::steady_clock::now()}, deadline_{started_ + budget} {}

  // Absent once the budget is spent. Rounded up and floored at one
  // millisecond, so a caller with a sliver left still gets one real attempt
  // rather than a zero timeout, which every command here would read as
  // "give up now".
  [[nodiscard]] std::optional<std::chrono::milliseconds> remaining() const {
    const auto left = deadline_ - std::chrono::steady_clock::now();
    if (left <= std::chrono::steady_clock::duration::zero()) {
      return std::nullopt;
    }
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(left);
    if (milliseconds < left) {
      milliseconds += std::chrono::milliseconds{1};
    }
    return std::max(milliseconds, std::chrono::milliseconds{1});
  }

  [[nodiscard]] bool expired() const noexcept {
    return std::chrono::steady_clock::now() >= deadline_;
  }

  [[nodiscard]] std::chrono::milliseconds elapsed() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started_);
  }

  [[nodiscard]] std::chrono::steady_clock::time_point started() const noexcept {
    return started_;
  }

private:
  std::chrono::steady_clock::time_point started_;
  std::chrono::steady_clock::time_point deadline_;
};

[[nodiscard]] CommandFailure cancelled_failure() {
  return CommandFailure{.kind = FailureKind::cancelled,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = "the wait was cancelled"};
}

[[nodiscard]] bool gave_up(const WaitOptions& options) {
  return options.cancel.stop_requested() ||
         (options.hooks.cancelled && options.hooks.cancelled());
}

// The whole wait in one place, so that the several paths below cannot drift
// on what they carry.
struct Wait {
  const Server& server;
  const std::string& pane_id;
  std::string_view wanted;
  const WaitOptions& options;
  Deadline deadline;
  std::size_t match_budget;
  // Refreshed immediately before each confirmation, including the final one.
  std::vector<std::string> sent{};
  // Empty until looked up, and only looked up when a connection is about to
  // open. The `Server` entry point already has it and fills it in.
  std::string session_id{};
  bool session_known{};
  bool matched_at_entry{};
};

// Absent means the budget ran out rather than the command failing: a wait
// whose deadline passes mid-capture has timed out, which is an outcome, not an
// error.
using BoundedOutput = expected<std::optional<std::string>, CommandFailure>;

[[nodiscard]] BoundedOutput
run_before_deadline(const Wait& wait, const std::vector<std::string>& command) {
  if (gave_up(wait.options)) {
    return unexpected(cancelled_failure());
  }
  const auto remaining = wait.deadline.remaining();
  if (!remaining.has_value()) {
    return std::optional<std::string>{};
  }
  auto reply = wait.server.run(command, *remaining);
  if (!reply.has_value()) {
    if (reply.error().kind == FailureKind::timeout) {
      return std::optional<std::string>{};
    }
    return unexpected(std::move(reply.error()));
  }
  if (gave_up(wait.options)) {
    return unexpected(cancelled_failure());
  }
  return std::optional<std::string>{*std::move(reply)};
}

// `-J`: without it tmux reports a soft-wrapped line — one logical line that
// ran past the pane's width — as separate lines split at the wrap column, with
// no marker that the break is not a real one. Text straddling that column then
// never matches, and `output_confirms` also reads the wrong row as the active
// one. Not `Pane::capture`, which cannot be given the remaining budget: a
// capture that outlives the deadline would turn a timeout into a hang.
[[nodiscard]] BoundedOutput capture_before_deadline(const Wait& wait) {
  auto captured =
      run_before_deadline(wait, {"capture-pane", "-p", "-J", "-t", wait.pane_id});
  if (!captured.has_value()) {
    return unexpected(std::move(captured.error()));
  }
  auto text = std::move(*captured);
  // A blank pane still has row terminators. Shutdown can instead end the
  // command with exit zero and no bytes; keep that out of the saved capture.
  // https://github.com/tmux/tmux/blob/3.4/client.c (client_dispatch_wait)
  if (text.has_value() && text->empty()) {
    return unexpected(CommandFailure{.kind = FailureKind::pipe,
                                     .delivery = DeliveryStatus::replied,
                                     .exit_code = 0,
                                     .diagnostic = "capture-pane returned no output"});
  }
  return text;
}

// A failed position lookup uses the capture-only fallback.
[[nodiscard]] std::optional<PaneCursor> cursor_before_deadline(Wait& wait) {
  const auto reply =
      run_before_deadline(wait, {"display-message", "-p", "-t", wait.pane_id, "--",
                                 "#{cursor_y} #{pane_height}"});
  if (!reply.has_value()) {
    return std::nullopt;
  }
  const auto& body = *reply;
  if (!body.has_value()) {
    return std::nullopt;
  }
  std::string_view text = *body;
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  const auto separator = text.find(' ');
  if (separator == std::string_view::npos) {
    return std::nullopt;
  }
  const std::string_view row_field = text.substr(0, separator);
  const std::string_view height_field = text.substr(separator + 1);
  std::size_t row = 0;
  std::size_t pane_height = 0;
  const auto row_parsed =
      std::from_chars(row_field.data(), row_field.data() + row_field.size(), row);
  const auto height_parsed = std::from_chars(
      height_field.data(), height_field.data() + height_field.size(), pane_height);
  if (row_parsed.ec != std::errc{} ||
      row_parsed.ptr != row_field.data() + row_field.size() ||
      height_parsed.ec != std::errc{} ||
      height_parsed.ptr != height_field.data() + height_field.size() ||
      pane_height == 0U) {
    return std::nullopt;
  }
  return PaneCursor{.row = row, .pane_height = pane_height};
}

// One capture, paired with the cursor position read just before it.
struct GridSnapshot {
  std::optional<PaneCursor> cursor;
  std::string text;
};
using BoundedGrid = expected<std::optional<GridSnapshot>, CommandFailure>;

[[nodiscard]] BoundedGrid grid_before_deadline(Wait& wait) {
  const std::optional<PaneCursor> cursor = cursor_before_deadline(wait);
  auto captured = capture_before_deadline(wait);
  if (!captured.has_value()) {
    return unexpected(std::move(captured.error()));
  }
  auto text = std::move(*captured);
  if (!text.has_value()) {
    return std::optional<GridSnapshot>{};
  }
  return std::optional<GridSnapshot>{
      GridSnapshot{.cursor = cursor, .text = std::move(*text)}};
}

// Charge a search against the budget before running it. A pane printing faster
// than this can read it would otherwise spin until the deadline with nothing
// to show.
[[nodiscard]] expected<bool, CommandFailure> within_budget(Wait& wait,
                                                           std::string_view text) {
  if (text.size() > wait.match_budget ||
      wait.wanted.size() > wait.match_budget - text.size()) {
    return unexpected(
        CommandFailure{.kind = FailureKind::truncated,
                       .delivery = DeliveryStatus::replied,
                       .exit_code = 0,
                       .diagnostic = "wait matching work limit exceeded"});
  }
  wait.match_budget -= text.size() + wait.wanted.size();
  return text.find(wait.wanted) != std::string_view::npos;
}

[[nodiscard]] WaitResult matched_result(const Wait& wait, WaitPath path,
                                        std::string text) {
  return WaitResult{.outcome = WaitOutcome::matched,
                    .matched_at_entry = wait.matched_at_entry,
                    .elapsed = wait.deadline.elapsed(),
                    .path = path,
                    .pane_id = wait.pane_id,
                    .text = std::move(text)};
}

[[nodiscard]] bool confirms(Wait& wait, std::string_view text,
                            std::optional<PaneCursor> cursor) {
  if (wait.options.hooks.sent) {
    wait.sent = wait.options.hooks.sent(wait.pane_id);
  }
  const bool pending = wait.options.hooks.input_pending
                           ? wait.options.hooks.input_pending(wait.pane_id)
                           : !wait.sent.empty();
  return detail::output_confirms(text, wait.wanted, wait.sent, cursor, pending);
}

// Every path defers a match it cannot credit to the pane, treating it exactly
// as "not yet" and capturing again. This is where every timeout is built, and
// a deferred match still standing at the deadline is never promoted: text the
// caller itself sent is not output, however new the bytes are. It is reported
// separately instead, so a caller can tell "I saw it but could not credit it"
// apart from a plain silent timeout.
//
// `cursor` is the position paired with `text`, when the caller has one: the
// deadline can expire between a capture and the check that follows it, and
// this is that check's last chance to use the same cursor rather than falling
// back to the active-row heuristic despite already having the real position.
[[nodiscard]] WaitResult timed_out(Wait& wait, WaitPath path, std::string text,
                                   std::optional<PaneCursor> cursor = std::nullopt) {
  if (!wait.wanted.empty() && confirms(wait, text, cursor)) {
    return matched_result(wait, path, std::move(text));
  }
  const bool present =
      !wait.wanted.empty() && text.find(wait.wanted) != std::string::npos;
  return WaitResult{.outcome = present ? WaitOutcome::timed_out_unconfirmed
                                       : WaitOutcome::timed_out,
                    .matched_at_entry = wait.matched_at_entry,
                    .elapsed = wait.deadline.elapsed(),
                    .path = path,
                    .pane_id = wait.pane_id,
                    .text = std::move(text)};
}

void report(const Wait& wait, WaitPath path) {
  if (wait.options.hooks.on_progress) {
    wait.options.hooks.on_progress(wait.deadline.elapsed(), path);
  }
}

// Whether the pane or its server is gone. tmux answers a format query for a
// missing pane with success and an empty line, so the answer has to be the id.
[[nodiscard]] bool pane_gone(const Wait& wait, bool allow_after_deadline = false) {
  const auto remaining = wait.deadline.remaining();
  if (!remaining.has_value() && !allow_after_deadline) {
    return false;
  }
  const auto timeout = remaining.has_value()
                           ? std::min(*remaining, std::chrono::milliseconds{2000})
                           : std::chrono::milliseconds{200};
  const auto probe = wait.server.run(
      {"display-message", "-p", "-t", wait.pane_id, "--", "#{pane_id}"}, timeout);
  if (!probe.has_value()) {
    return probe.error().kind != FailureKind::timeout &&
           probe.error().kind != FailureKind::cancelled;
  }
  std::string_view text = *probe;
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text != wait.pane_id;
}

// Whether a command's own diagnostic proves there is no server to ask.
[[nodiscard]] bool server_gone(std::string_view diagnostic) {
  return support::versions::endpoint_is_absent(diagnostic) ||
         diagnostic.find("server exited unexpectedly") != std::string_view::npos;
}

[[nodiscard]] WaitResult pane_died(const Wait& wait, WaitPath path, std::string last,
                                   std::string reason) {
  return WaitResult{.outcome = WaitOutcome::pane_died,
                    .matched_at_entry = wait.matched_at_entry,
                    .elapsed = wait.deadline.elapsed(),
                    .path = path,
                    .pane_id = wait.pane_id,
                    .reason = std::move(reason),
                    .text = std::move(last)};
}

// A capture that failed because the pane or its server is gone ends the wait
// as a failed one that keeps what was read, whichever path was waiting. Any
// other failure, a cancellation included, is the caller's to see unchanged.
[[nodiscard]] expected<WaitResult, CommandFailure>
capture_failed(const Wait& wait, WaitPath path, CommandFailure failure,
               std::string last) {
  if (failure.kind == FailureKind::cancelled || failure.kind == FailureKind::timeout) {
    return unexpected(std::move(failure));
  }
  // A capture that says the server is gone has already answered. The probe
  // would ask the same dying server, and a probe that times out reads as "not
  // gone", which let the raw failure through.
  if (!server_gone(failure.diagnostic) && !pane_gone(wait, true)) {
    return unexpected(std::move(failure));
  }
  return pane_died(wait, path, std::move(last), std::move(failure.diagnostic));
}

[[nodiscard]] expected<WaitResult, CommandFailure>
poll_for_text(Wait& wait, WaitPath path, std::string last) {
  std::optional<PaneCursor> last_cursor;
  auto next_progress = wait.deadline.started();
  while (!wait.deadline.expired()) {
    if (gave_up(wait.options)) {
      return unexpected(cancelled_failure());
    }
    auto captured = grid_before_deadline(wait);
    if (!captured.has_value()) {
      return capture_failed(wait, path, std::move(captured.error()), std::move(last));
    }
    auto grid = std::move(*captured);
    if (!grid.has_value()) {
      return timed_out(wait, path, std::move(last), last_cursor);
    }
    GridSnapshot snapshot = std::move(*grid);
    last = std::move(snapshot.text);
    last_cursor = snapshot.cursor;
    if (wait.deadline.expired()) {
      return timed_out(wait, path, std::move(last), last_cursor);
    }
    auto present = within_budget(wait, last);
    if (!present.has_value()) {
      return unexpected(std::move(present.error()));
    }
    if (*present && confirms(wait, last, last_cursor)) {
      return matched_result(wait, path, std::move(last));
    }
    if (std::chrono::steady_clock::now() >= next_progress) {
      report(wait, path);
      next_progress = std::chrono::steady_clock::now() + std::chrono::seconds{1};
    }
    const auto remaining = wait.deadline.remaining();
    if (remaining.has_value()) {
      std::this_thread::sleep_for(std::min(*remaining, wait.options.poll_interval));
    }
  }
  return timed_out(wait, path, std::move(last), last_cursor);
}

constexpr std::string_view kPaneIoRefusal =
    "psmux can capture the active pane for a stale target";

[[nodiscard]] expected<WaitResult, CommandFailure>
stream_for_text(Wait& wait, std::string_view session_id, std::string screen,
                std::optional<PaneCursor> entry_cursor) {
  if (gave_up(wait.options)) {
    return unexpected(cancelled_failure());
  }
  if (session_id.empty()) {
    return poll_for_text(wait, WaitPath::capture_polling, std::move(screen));
  }
  const auto remaining = wait.deadline.remaining();
  if (!remaining.has_value()) {
    return timed_out(wait, WaitPath::capture_before_control, std::move(screen),
                     entry_cursor);
  }

  ConnectionOptions options;
  options.startup_timeout = std::min(*remaining, std::chrono::milliseconds{2000});
  options.shutdown_timeout = std::min(*remaining, std::chrono::milliseconds{500});
  options.pane_output = true;
  options.pause_after = std::chrono::seconds{2};
  auto connected = wait.server.control_with_options(session_id, std::move(options));
  if (!connected.has_value()) {
    if (gave_up(wait.options)) {
      return unexpected(cancelled_failure());
    }
    if (wait.deadline.expired()) {
      return timed_out(wait, WaitPath::capture_before_control, std::move(screen),
                       entry_cursor);
    }
    return poll_for_text(wait, WaitPath::capture_polling, std::move(screen));
  }
  Connection connection = *std::move(connected);
  // Held for exactly as long as the connection is open, so a caller counting
  // attached clients does not count this wait's own observation as somebody
  // else.
  std::shared_ptr<void> observed;
  if (wait.options.hooks.observe_control_client) {
    observed = wait.options.hooks.observe_control_client(connection.native_child_pid());
  }
  if (gave_up(wait.options)) {
    return unexpected(cancelled_failure());
  }

  // The window between the entry capture and the first notification belongs to
  // nobody otherwise: output that landed while the connection was starting
  // would not appear on the wire and would not have been on screen yet.
  auto after_connect = grid_before_deadline(wait);
  if (!after_connect.has_value()) {
    return capture_failed(wait, WaitPath::capture_after_control_connect,
                          std::move(after_connect.error()), std::move(screen));
  }
  auto connect_grid = std::move(*after_connect);
  if (!connect_grid.has_value()) {
    return timed_out(wait, WaitPath::capture_after_control_connect, std::move(screen));
  }
  GridSnapshot connect_snapshot = std::move(*connect_grid);
  screen = std::move(connect_snapshot.text);
  std::optional<PaneCursor> cursor = connect_snapshot.cursor;
  if (wait.deadline.expired()) {
    return timed_out(wait, WaitPath::capture_after_control_connect, std::move(screen),
                     cursor);
  }
  auto present = within_budget(wait, screen);
  if (!present.has_value()) {
    return unexpected(std::move(present.error()));
  }
  if (*present && confirms(wait, screen, cursor)) {
    return matched_result(wait, WaitPath::capture_after_control_connect,
                          std::move(screen));
  }

  auto next_progress = wait.deadline.started();
  auto next_liveness =
      std::chrono::steady_clock::now() + std::chrono::milliseconds{500};
  while (!wait.deadline.expired()) {
    if (gave_up(wait.options)) {
      return unexpected(cancelled_failure());
    }
    const auto slice = wait.deadline.remaining();
    if (!slice.has_value()) {
      break;
    }
    const auto slice_deadline =
        std::chrono::steady_clock::now() + std::min(*slice, wait.options.poll_interval);
    auto notifications = connection.wait_for_notifications(slice_deadline);
    // Back early with nothing is the connection saying it has stopped
    // delivering, not a quiet pane: a quiet pane uses the whole slice. Falling
    // back to capture keeps the wait answering rather than blocking on a wire
    // that will stay silent.
    if (notifications.empty() &&
        std::chrono::steady_clock::now() + std::chrono::milliseconds{5} <
            slice_deadline) {
      return poll_for_text(wait, WaitPath::capture_polling, std::move(screen));
    }
    // A pane that dies, or a server that is killed, may send nothing this wait
    // reads, so a quiet stream is checked against the pane itself.
    if (std::chrono::steady_clock::now() >= next_liveness) {
      next_liveness = std::chrono::steady_clock::now() + std::chrono::milliseconds{500};
      if (pane_gone(wait)) {
        return pane_died(wait, WaitPath::control_output, std::move(screen),
                         "tmux has no pane " + wait.pane_id);
      }
    }
    for (const Notification& notification : notifications) {
      const ParsedNotification parsed = parse(notification);
      if ((parsed.kind != NotificationKind::output &&
           parsed.kind != NotificationKind::extended_output) ||
          parsed.pane != wait.pane_id) {
        continue;
      }
      // The notification says the pane produced something, not what the screen
      // now reads: `%output` carries the bytes written, which a redraw, a
      // wrap or a clear can place anywhere. The capture is what gets searched.
      auto captured = grid_before_deadline(wait);
      if (!captured.has_value()) {
        return capture_failed(wait, WaitPath::control_output,
                              std::move(captured.error()), std::move(screen));
      }
      auto output_grid = std::move(*captured);
      if (!output_grid.has_value()) {
        return timed_out(wait, WaitPath::control_output, std::move(screen), cursor);
      }
      GridSnapshot output_snapshot = std::move(*output_grid);
      screen = std::move(output_snapshot.text);
      cursor = output_snapshot.cursor;
      if (wait.deadline.expired()) {
        return timed_out(wait, WaitPath::control_output, std::move(screen), cursor);
      }
      auto found = within_budget(wait, screen);
      if (!found.has_value()) {
        return unexpected(std::move(found.error()));
      }
      if (*found && confirms(wait, screen, cursor)) {
        return matched_result(wait, WaitPath::control_output, std::move(screen));
      }
    }
    if (std::chrono::steady_clock::now() >= next_progress) {
      report(wait, WaitPath::control_output);
      next_progress = std::chrono::steady_clock::now() + std::chrono::seconds{1};
    }
  }
  return timed_out(wait, WaitPath::control_output, std::move(screen), cursor);
}

// Both entry points meet here, with the deadline already running and the pane
// settled: a wait that had to resolve its target first has already spent part
// of its budget doing so, and must not start over.
[[nodiscard]] expected<WaitResult, CommandFailure> perform(Wait& wait) {
  auto captured = grid_before_deadline(wait);
  if (!captured.has_value()) {
    return capture_failed(wait, WaitPath::capture_at_entry, std::move(captured.error()),
                          {});
  }
  auto entry_grid = std::move(*captured);
  if (!entry_grid.has_value()) {
    return timed_out(wait, WaitPath::capture_at_entry, {});
  }
  GridSnapshot snapshot = std::move(*entry_grid);
  std::string screen = std::move(snapshot.text);
  const std::optional<PaneCursor> cursor = snapshot.cursor;
  // The screen at entry is read before anything else runs, so a later capture
  // that merely rediscovers text that was already here is never reported as
  // fresh output.
  auto present = within_budget(wait, screen);
  if (!present.has_value()) {
    return unexpected(std::move(present.error()));
  }
  wait.matched_at_entry = *present;
  if (wait.deadline.expired()) {
    return timed_out(wait, WaitPath::capture_at_entry, std::move(screen), cursor);
  }
  if (*present && confirms(wait, screen, cursor)) {
    return matched_result(wait, WaitPath::capture_at_entry, std::move(screen));
  }

  // Query `#{session_id}` only for the control connection: a wait answered by
  // the entry capture pays nothing, and session IDs avoid `.` / `:` splits
  // inside `Server::control_with_options()`.
  if (!wait.session_known) {
    if (auto owning = run_before_deadline(
            wait, {"display-message", "-p", "-t", wait.pane_id, "--", "#{session_id}"});
        owning.has_value()) {
      if (auto owner_id = std::move(*owning); owner_id.has_value()) {
        wait.session_id = std::move(*owner_id);
        while (!wait.session_id.empty() &&
               (wait.session_id.back() == '\n' || wait.session_id.back() == '\r')) {
          wait.session_id.pop_back();
        }
      }
    }
    wait.session_known = true;
  }
  return stream_for_text(wait, wait.session_id, std::move(screen), cursor);
}

} // namespace

expected<WaitResult, CommandFailure>
Pane::wait_for_text(std::string_view wanted, const WaitOptions& options) const {
  if (auto refusal = refused(ServerFeature::pane_io, kPaneIoRefusal)) {
    return unexpected(std::move(*refusal));
  }
  auto server = this->server();
  if (!server.has_value()) {
    return unexpected(std::move(server.error()));
  }
  const std::string pane_id = id().str();
  Wait wait{.server = *server,
            .pane_id = pane_id,
            .wanted = wanted,
            .options = options,
            .deadline = Deadline{options.timeout},
            .match_budget = options.match_budget};
  return perform(wait);
}

expected<WaitResult, CommandFailure>
Server::wait_for_text(std::string_view target, std::string_view wanted,
                      const WaitOptions& options) const {
  if (capabilities().refuses(ServerFeature::pane_io)) {
    return unexpected(CommandFailure{.kind = FailureKind::unsupported,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = std::string{kPaneIoRefusal}});
  }
  // One deadline covers the lookup and the wait, because the caller's budget is
  // for the whole question: a target that will not resolve must not be able to
  // spend it all and leave nothing for waiting.
  Deadline deadline{options.timeout};
  std::string pane_id;
  std::string session_id;
  {
    // Both fields in one command. The pane is what gets captured; the session
    // is what the control connection attaches to, and asking separately would
    // pay a second round trip for something tmux will answer at the same time.
    constexpr std::array fields{std::string_view{"pane_id"},
                                std::string_view{"session_id"}};
    Wait lookup{.server = *this,
                .pane_id = pane_id,
                .wanted = wanted,
                .options = options,
                .deadline = deadline,
                .match_budget = options.match_budget};
    auto reply = run_before_deadline(
        lookup, {"display-message", "-p", "-t", std::string{target}, "--",
                 std::string{detail::format_request(fields)}});
    if (!reply.has_value()) {
      return unexpected(std::move(reply.error()));
    }
    auto reply_text = std::move(*reply);
    if (!reply_text.has_value()) {
      return WaitResult{.outcome = WaitOutcome::timed_out,
                        .elapsed = deadline.elapsed(),
                        .path = WaitPath::pane_lookup};
    }
    auto snapshot = Snapshot::from_recording(fields, std::move(*reply_text));
    if (snapshot == nullptr || snapshot->rows().size() != 1U ||
        snapshot->rows().front()[0].empty()) {
      return unexpected(CommandFailure{
          .kind = FailureKind::missing,
          .delivery = DeliveryStatus::replied,
          .exit_code = 0,
          .diagnostic = "tmux could not resolve the pane " + std::string{target}});
    }
    pane_id = std::string{snapshot->rows().front()[0]};
    session_id = std::string{snapshot->rows().front()[1]};
  }
  Wait wait{.server = *this,
            .pane_id = pane_id,
            .wanted = wanted,
            .options = options,
            .deadline = deadline,
            .match_budget = options.match_budget,
            .session_id = session_id,
            .session_known = true};
  return perform(wait);
}

expected<WaitResult, CommandFailure>
Server::wait_for_text(const PaneId& id, std::string_view wanted,
                      const WaitOptions& options) const {
  const std::string_view value = id.value();
  if (!detail::is_typed_id(value, '%')) {
    return unexpected(CommandFailure{.kind = FailureKind::validation,
                                     .delivery = DeliveryStatus::not_started,
                                     .exit_code = 0,
                                     .diagnostic = "invalid PaneId: " + id.str()});
  }
  return wait_for_text(value, wanted, options);
}

LIBTMUX_NAMESPACE_END
