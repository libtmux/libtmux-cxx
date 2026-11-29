#pragma once

// Events tmux emits outside guarded control reply blocks.
//
// Most are protocol notifications. A wait-capable command may also print
// delayed output or errors there, without a request identifier. Raw bytes
// preserve that ambiguity; `parse` adds borrowed views only for known
// notification shapes.

#include "libtmux/abi.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

/// One control event tmux sent unprompted, still as bytes.
///
/// Kept undecoded because deciding what it is costs a parse a caller may not
/// need — `ParsedNotification` is that parse.
struct Notification {
  /// Compatibility name for one outside-block control event. Unknown content
  /// is not proof that tmux emitted a notification rather than delayed output.
  std::vector<std::byte> body;
};

/// What a notification is, once its name and arguments have been read.
///
/// `unknown` is not a failure. The body may be a notification added by a newer
/// tmux or unguarded delayed command output. A kind and fields keep additions
/// from breaking an exhaustive `std::visit` in caller code.
enum class NotificationKind : std::uint8_t {
  unknown,
  output,
  extended_output,
  paused,
  resumed,
  sessions_changed,
  session_changed,
  session_renamed,
  session_window_changed,
  client_detached,
  client_session_changed,
  window_add,
  window_close,
  window_renamed,
  window_pane_changed,
  unlinked_window_add,
  unlinked_window_close,
  unlinked_window_renamed,
  pane_mode_changed,
  paste_buffer_changed,
  paste_buffer_deleted,
  subscription_changed,
  config_error,
  exit,
  layout_change,
  message,
};

[[nodiscard]] std::string_view to_string(NotificationKind kind) noexcept;

/// A notification's arguments, as views into the notification it was read from.
///
/// IDs are read only from the positions defined by each notification's grammar.
/// Their expected `$`, `@` or `%` prefix must be followed by decimal digits;
/// missing or malformed IDs leave the corresponding fields empty.
///
/// `text` holds the trailing text after the fixed identity arguments, including
/// its spaces. For `client_session_changed` and `subscription_changed`, it keeps
/// the entire argument body, including the client or subscription name and IDs.
/// Text-only and unknown notifications also keep their entire argument body.
/// `payload` is the pane bytes of an output notification, already unescaped;
/// it is empty for every other kind.
///
/// The string views and payload span borrow storage from `Notification::body`.
/// Destroying the body or reallocating its storage invalidates them. `kind`
/// and `age` are values.
struct ParsedNotification {
  NotificationKind kind{NotificationKind::unknown};
  std::string_view name{};
  std::string_view session{};
  std::string_view window{};
  std::string_view pane{};
  std::string_view text{};
  std::span<const std::byte> payload{};
  /// Milliseconds this output was behind when tmux wrote it. Only
  /// `extended_output` carries one.
  std::optional<std::uint64_t> age{};
};

[[nodiscard]] ParsedNotification parse(const Notification& notification);
#if __cplusplus > 202302L && defined(__cpp_deleted_function)
ParsedNotification parse(Notification&&) =
    delete("keep the notification alive while using its parsed views");
ParsedNotification parse(const Notification&&) =
    delete("keep the notification alive while using its parsed views");
#else
ParsedNotification parse(Notification&&) = delete;
ParsedNotification parse(const Notification&&) = delete;
#endif

/// Whether `pane_id` (<code>\%N</code>) is still part of a window's arrangement,
/// reading a `layout_change` notification's own `text` — `window_layout` followed by
/// `window_visible_layout` and the window's flags (control-notify.c) — for
/// its first, whitespace-delimited token.
///
/// tmux gives no notification dedicated to a pane leaving its window; a
/// <code>\%layout-change</code> naming the pane gone is the only signal there is. This
/// answers only from the JSON layout (3.8+, and only for a connection that
/// requested it — see `Window::layout()`), which carries each pane's stable
/// id. The classic layout string encodes each pane's position by index
/// instead, which the removal of any other pane in the window renumbers, so
/// this returns `std::nullopt` there rather than guessing: killing the
/// observed pane is the one case a caller most wants an honest answer for,
/// and a stale index is exactly where a guess would be wrong.
[[nodiscard]] std::optional<bool>
layout_contains_pane(std::string_view layout_change_text, std::string_view pane_id);

namespace detail {
struct NotificationWatchState;
}

/// One independent view of outside-block events emitted after opening.
///
/// Taking from one watch never drains another watch or the Connection's legacy
/// event queue. The retained log is shared and bounded; this watch's dropped
/// count reports only events this watch actually missed.
///
/// A watch retains the stream state. It can drain already-buffered events after
/// its Connection is moved or destroyed; waits then wake as a closed stream.
class NotificationWatch final {
public:
  NotificationWatch() noexcept;
  ~NotificationWatch() noexcept;
  NotificationWatch(NotificationWatch&&) noexcept;
  NotificationWatch& operator=(NotificationWatch&&) noexcept;
  NotificationWatch(const NotificationWatch&) = delete;
  NotificationWatch& operator=(const NotificationWatch&) = delete;

  /// Everything this watch has not taken yet, returned without waiting.
  [[nodiscard]] std::vector<Notification> take_notifications();
  /// Wait for this watch to have an event, for the stream to close, or for the
  /// deadline. An empty result means one of the latter two happened.
  [[nodiscard]] std::vector<Notification>
  wait_for_notifications(std::chrono::steady_clock::time_point deadline);
  /// Readable when this watch has something to take or its stream has closed.
  /// Do not read it; taking all available events clears this watch's byte while
  /// the stream is open, and closure remains readable. `-1` means the pipe
  /// could not be created or the watch is empty/moved from.
  [[nodiscard]] int notification_fd() const noexcept;
  /// Events evicted before this watch took them, excluding events consumed by
  /// other cursors and events emitted before this watch opened.
  [[nodiscard]] std::size_t dropped_notifications() const noexcept;

private:
  friend class Connection;
  explicit NotificationWatch(
      std::unique_ptr<detail::NotificationWatchState> state) noexcept;
  std::unique_ptr<detail::NotificationWatchState> state_;
};

LIBTMUX_NAMESPACE_END
