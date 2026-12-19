#pragma once

// Wait for a pane to produce text.
//
// Tells output apart from a command still sitting on the prompt
// (`output_confirms` in `capture.hpp`), prefers the control stream's `%output`
// over polling, and falls back to capture when no control connection opens.

#include "libtmux/abi.hpp"
#include "libtmux/cancellation.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

/// How a wait ended. Mutually exclusive outcomes replace separate booleans so
/// contradictory states are unrepresentable.
enum class WaitOutcome : std::uint8_t {
  /// `text` contains `wanted` as output the pane produced.
  matched,
  /// The deadline expired before `wanted` appeared as confirmed output.
  timed_out,
  /// The deadline expired while `wanted` was on screen, but every occurrence
  /// was unconfirmed (for example, echoed caller input).
  timed_out_unconfirmed,
  /// The pane or its server disappeared while the wait ran.
  pane_died,
};

[[nodiscard]] constexpr std::string_view to_string(WaitOutcome outcome) noexcept {
  switch (outcome) {
  case WaitOutcome::matched:
    return "matched";
  case WaitOutcome::timed_out:
    return "timed_out";
  case WaitOutcome::timed_out_unconfirmed:
    return "timed_out_unconfirmed";
  case WaitOutcome::pane_died:
    return "pane_died";
  }
  return "unknown";
}

/// Which path answered the wait.
enum class WaitPath : std::uint8_t {
  /// The target never resolved to a pane. Only the `Server` overload reports
  /// this; a `Pane` is already resolved.
  pane_lookup,
  /// Already on screen when the wait began, and credited to the pane.
  capture_at_entry,
  /// Found by the capture taken right after the control connection opened.
  capture_after_control_connect,
  /// The budget expired before a control connection could be opened.
  capture_before_control,
  /// A `%output` notification for this pane prompted the matching capture.
  control_output,
  /// Re-read on a timer because no control connection stayed open.
  capture_polling,
};

struct WaitResult {
  WaitOutcome outcome{WaitOutcome::timed_out};
  /// Whether `wanted` was already on screen before the wait began, regardless
  /// of whether it was credited to the pane.
  bool matched_at_entry{};
  std::chrono::milliseconds elapsed{};
  WaitPath path{};
  /// The pane waited on; absent only when `Server::wait_for_text` timed out
  /// before resolving its target.
  std::optional<std::string> pane_id{};
  /// Why the pane could not be read, in tmux's own words. Present when
  /// `outcome == WaitOutcome::pane_died`.
  std::optional<std::string> reason{};
  /// The last capture taken, matched or not.
  std::string text{};

  [[nodiscard]] bool matched() const noexcept {
    return outcome == WaitOutcome::matched;
  }
  [[nodiscard]] bool timed_out() const noexcept {
    return outcome == WaitOutcome::timed_out ||
           outcome == WaitOutcome::timed_out_unconfirmed;
  }
  [[nodiscard]] bool pane_died() const noexcept {
    return outcome == WaitOutcome::pane_died;
  }
};

/// Optional callbacks used by supervising callers such as the MCP server.
struct WaitHooks {
  /// Whole input echoes to discount, queried before every match attempt.
  std::function<std::vector<std::string>(std::string_view pane_id)> sent{};
  /// Read after `sent`. Absent means `!sent.empty()`.
  std::function<bool(std::string_view pane_id)> input_pending{};
  /// Polled alongside `poll_interval`; returning true ends the wait with
  /// `FailureKind::cancelled`.
  std::function<bool()> cancelled{};
  /// Called at most once per second while the wait runs.
  std::function<void(std::chrono::milliseconds elapsed, WaitPath path)> on_progress{};
  /// Called with the control client's PID when the wait opens one; the wait
  /// holds the returned guard until it closes that connection.
  std::function<std::shared_ptr<void>(std::int64_t pid)> observe_control_client{};
};

struct WaitOptions {
  std::chrono::milliseconds timeout{std::chrono::seconds{10}};
  /// Maximum total bytes searched across every capture before failing.
  std::size_t match_budget{8U * 1024U * 1024U};
  /// Delay between polling captures and maximum wait between cancellation
  /// checks on the event path.
  std::chrono::milliseconds poll_interval{50};
  /// Portable cooperative cancellation token checked alongside
  /// `hooks.cancelled`.
  CancellationToken cancel{};
  WaitHooks hooks{};
};

LIBTMUX_NAMESPACE_END
