#pragma once

// The tmux object hierarchy.
//
// A Session, Window, Pane or Client is one row of a snapshot: a shared pointer
// to the listing it came from plus the index of its row. That representation
// is what lets an entity be copied, stored in a container and returned from a
// function with nothing to keep alive alongside it, while still costing no
// per-row allocation and no tmux call to read.
//
// The other side of that: keeping one entity keeps its whole listing. A pane
// held from a thousand-pane server retains all thousand rows and the bytes
// tmux sent for them, and ten panes from one listing retain it once, not ten
// times. For the sizes tmux serves this is the cheaper trade — but a program
// that holds handles across large servers for a long time should hold the id
// it needs and look the entity up again, rather than hold the entity.
//
// Reading a field is local and cannot fail. Every method returning `expected`
// runs tmux, and a returned entity describes the moment that command ran:
// entities do not update themselves, `refresh` takes a new snapshot.
//
// Psmux numbers windows and panes per session, so Windows snapshots retain
// their owning session identity alongside tmux's `$0`, `@0`, and `%0` IDs.
//
// Every field below is a format token tmux 3.3a already registers, which is
// the oldest version this library supports. That is a hard constraint rather
// than a preference: tmux expands a token it does not know to the empty
// string, so requesting a newer one would read as a present-but-empty value on
// an older server instead of failing.

#include "libtmux/abi.hpp"
#include "libtmux/capabilities.hpp"
#include "libtmux/command.hpp"
#include "libtmux/expected.hpp"
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "libtmux/filter_expr.hpp"
#include "libtmux/options.hpp"
#include "libtmux/snapshot.hpp"
#include "libtmux/wait.hpp"

LIBTMUX_NAMESPACE_BEGIN

class Server;
class Session;
class Window;
class Pane;
class Buffer;
class Client;
class Command;

/// What a creation command can be told.
///
/// Every field maps to a flag tmux 3.3a already has, and every default is what
/// tmux does when the flag is absent — except focus, which defaults to leaving
/// it where the user put it. A library that moves someone's cursor because it
/// created something is a library people stop calling.
///
/// Aggregates rather than parameters: a caller writes only the fields it cares
/// about, and a field added later does not renumber anything.

struct SplitOptions {
  /// Side by side. tmux stacks by default.
  bool horizontal{false};
  /// Before the target rather than after it.
  bool before{false};
  /// Spanning the full width or height of the window rather than of the pane.
  bool full_size{false};
  /// Where the new pane starts. Absent inherits from the window.
  std::optional<std::string> start_directory{};
  /// Run this instead of the default shell.
  std::optional<std::string> shell_command{};
  /// Size as a percentage of the space being divided.
  std::optional<long long> percentage{};
  /// Make the new pane the active one.
  bool focus{false};
  /// Variables the new process starts with, on top of what tmux passes down.
  ///
  /// Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=`
  /// without complaint and creates nothing, so the pair is joined here and a
  /// name carrying an `=` is refused where the command is built.
  ///
  /// An empty value sets the variable to empty. It does not remove it.
  std::vector<std::pair<std::string, std::string>> environment{};
};

/// What a new window is created as, and where it lands.
///
/// Placing a window after the current one shifts the windows above it up, so
/// an index a caller is holding can change.
struct NewWindowOptions {
  std::optional<std::string> name{};
  std::optional<std::string> start_directory{};
  std::optional<std::string> shell_command{};
  /// Immediately after the current window rather than at the end.
  bool after_current{false};
  /// Put the window at this index rather than at the next free one.
  ///
  /// tmux refuses an index already in use rather than shifting anything, and
  /// that refusal is kept: a workspace rebuilt over a running one should say
  /// so rather than quietly land somewhere else.
  std::optional<long long> index{};
  bool focus{false};
  /// Variables the new process starts with, on top of what tmux passes down.
  ///
  /// Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=`
  /// without complaint and creates nothing, so the pair is joined here and a
  /// name carrying an `=` is refused where the command is built.
  ///
  /// An empty value sets the variable to empty. It does not remove it.
  std::vector<std::pair<std::string, std::string>> environment{};
};

/// What a new session is created as, including its first window.
///
/// tmux always creates a first window, so the fields naming one are not
/// optional in effect — leaving them absent takes tmux's defaults rather than
/// creating nothing.
struct NewSessionOptions {
  std::optional<std::string> name{};
  std::optional<std::string> start_directory{};
  /// The name of the window the session starts with.
  std::optional<std::string> first_window_name{};
  std::optional<std::string> shell_command{};
  /// The size tmux gives the session while no client is attached. Without it a
  /// detached session is 80x24, and a pane that reports its size to a program
  /// reports that.
  std::optional<long long> width{};
  std::optional<long long> height{};
  /// Variables the new process starts with, on top of what tmux passes down.
  ///
  /// Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=`
  /// without complaint and creates nothing, so the pair is joined here and a
  /// name carrying an `=` is refused where the command is built.
  ///
  /// An empty value sets the variable to empty. It does not remove it.
  std::vector<std::pair<std::string, std::string>> environment{};
};

struct RespawnOptions {
  bool replace_running{false};
  /// Where the replacement process starts. Absent inherits the pane's current
  /// directory. The command builder escapes tmux format markers once.
  std::optional<std::string> start_directory{};
};

struct PasteOptions {
  /// Delete the buffer once pasted (`paste-buffer -d`).
  bool consume{false};
  /// Wrap pasted bytes in bracketed-paste sequences (`paste-buffer -p`).
  bool bracketed{false};
};

/// Which part of a pane's screen and scrollback a capture reads.
///
/// A capture reads what the pane is showing, so a line the program redrew is
/// the redrawn one and a line scrolled past the history limit is gone.
struct CaptureOptions {
  /// Where to start, counting back into the scrollback. Absent starts at the
  /// top of the visible pane.
  std::optional<long long> start_line{};
  std::optional<long long> end_line{};
  /// Everything tmux still remembers, which is what a caller reading history
  /// usually means.
  bool whole_history{false};
  /// Join a line tmux wrapped back into the one line it was.
  bool join_wrapped{false};
  /// Keep the escape sequences rather than the text they produced.
  bool with_escape_sequences{false};
  /// Keep the spaces at the end of a line, which tmux otherwise trims.
  bool keep_trailing_spaces{false};
  /// How much of the answer this call is prepared to hold. A scrollback can be
  /// far larger than the default, and one that does not fit is reported.
  std::optional<std::size_t> output_limit{};
};

/// A tmux object id, typed by what it names.
///
/// tmux spells these `$0`, `@1` and `%2`. The prefix says which kind it is, and
/// nothing in the type did: six accessors returned `std::string_view`, so a
/// window id compiled wherever a pane id belonged, and
/// `pane.id() == window.id()` was a comparison that can never be true but
/// always built.
///
/// The string is reached through `value()` (borrowed view, deleted on rvalues)
/// or `str()` (owned `std::string`, safe past the snapshot's lifetime) rather
/// than through an implicit conversion. A conversion is what let the mix-up
/// through in the first place: with one, every `std::string_view` parameter
/// accepts any id again, and this would read as type safety while providing
/// none.
///
/// An `EntityId` owns its `std::string` storage so saving `auto id = pane.id()`
/// outlives the snapshot that produced it. Comparing an id to plain text still
/// works, because that cannot confuse two kinds — `pane.id() == "%0"` asks
/// something answerable. Comparing two ids of different kinds does not compile.
template <typename Kind> class EntityId {
public:
  EntityId() = default;
  explicit EntityId(std::string_view value) : value_{value} {}

  [[nodiscard]] std::string_view value() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value_;
  }
  std::string_view value() const&& = LIBTMUX_DELETED(
      "keep the EntityId alive while borrowing a string_view, or call str()");
  [[nodiscard]] const std::string& str() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value_;
  }
  [[nodiscard]] std::string str() && noexcept { return std::move(value_); }
  [[nodiscard]] std::string str() const&& { return value_; }
  [[nodiscard]] bool empty() const noexcept { return value_.empty(); }

  [[nodiscard]] friend bool operator==(const EntityId& left,
                                       const EntityId& right) noexcept {
    return left.value_ == right.value_;
  }
  [[nodiscard]] friend bool operator==(const EntityId& left,
                                       std::string_view right) noexcept {
    return left.value_ == right;
  }
  [[nodiscard]] friend auto operator<=>(const EntityId& left,
                                        const EntityId& right) noexcept {
    return left.value_ <=> right.value_;
  }

private:
  std::string value_{};
};

/// Distinct types, not aliases of one: `Kind` is only ever named here.
using SessionId = EntityId<struct SessionIdKind>;
using WindowId = EntityId<struct WindowIdKind>;
using PaneId = EntityId<struct PaneIdKind>;

template <typename Kind>
std::ostream& operator<<(std::ostream& stream, const EntityId<Kind>& id);

namespace detail {

/// tmux renders every value as text. These read the three shapes it uses, and
/// answer zero, false or the epoch for a value it did not render — which within
/// the supported version range means tmux had nothing to say, not that the
/// token was unknown.
[[nodiscard]] inline long long to_number(std::string_view text) noexcept {
  long long value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped, code] = std::from_chars(text.data(), end, value);
  return code == std::errc{} && stopped == end ? value : 0;
}

/// tmux renders flag formats as "1" or "0"; anything else is not the flag.
[[nodiscard]] inline bool to_flag(std::string_view text) noexcept {
  return text == "1";
}

[[nodiscard]] inline std::chrono::sys_seconds to_time(std::string_view text) noexcept {
  return std::chrono::sys_seconds{std::chrono::seconds{to_number(text)}};
}

// Whether two ids name the same object.
//
// `scoped_by_session` is the server's answer, not the build's: tmux numbers
// panes and windows uniquely across the whole server, so the id settles it and
// a pane that moves between sessions stays the same pane. psmux numbers them
// within a session, so the same id in two sessions is two objects. Asking the
// server rather than the platform is what keeps two builds of this source
// agreeing about identity — and what keeps a psmux-like transport reached
// through `Server::over` from being treated as tmux because it happens to run
// on POSIX.
[[nodiscard]] inline bool same_entity_id(bool scoped_by_session,
                                         std::string_view left_id,
                                         std::string_view left_session_id,
                                         std::string_view right_id,
                                         std::string_view right_session_id) noexcept {
  if (left_id != right_id) {
    return false;
  }
  return !scoped_by_session || left_session_id == right_session_id;
}

struct EntityFieldAccess {
  template <typename Entity>
  [[nodiscard]] static std::string_view read(const Entity& row,
                                             typename Entity::Field field) noexcept {
    return row.value(field);
  }
};

void field_order_mismatch();

template <typename FieldEnum>
[[nodiscard]] consteval std::array<std::string_view,
                                   static_cast<std::size_t>(FieldEnum::count_)>
make_field_names(
    const std::array<std::pair<FieldEnum, std::string_view>,
                     static_cast<std::size_t>(FieldEnum::count_)>& entries) {
  constexpr std::size_t kCount = static_cast<std::size_t>(FieldEnum::count_);
  std::array<std::string_view, kCount> names{};
  for (std::size_t index = 0; index < kCount; ++index) {
    if (static_cast<std::size_t>(entries[index].first) != index) {
      field_order_mismatch();
    }
    names[index] = entries[index].second;
  }
  return names;
}

/// The storage every entity has, in one place: the snapshot that owns the bytes
/// and which of its rows this entity is. Inherited privately — an entity is
/// implemented in terms of a row, it is not a kind of row.
class Row {
public:
  Row(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : snapshot_{std::move(snapshot)}, row_{row} {}

protected:
  // Absent reads as empty, which every field decodes as its own zero.
  //
  // The bound is not defensive programming: `from_recording` takes whatever
  // field list a caller passes, and entity constructors are public, so a
  // recording made against an older schema — one field list shorter than the
  // entity now names — is an ordinary value a caller can hold. Indexing it
  // unchecked read past the row, which the by-name overload below never did.
  [[nodiscard]] std::string_view
  value(std::size_t index) const& noexcept LIBTMUX_LIFETIMEBOUND {
    const auto& rows = snapshot_->rows();
    if (row_ >= rows.size()) {
      return {};
    }
    const auto& row = rows[row_];
    return index < row.size() ? row[index] : std::string_view{};
  }
  std::string_view value(std::size_t) const&& =
      LIBTMUX_DELETED("keep the entity alive while borrowing a row field");

  [[nodiscard]] std::string_view
  value(std::string_view field) const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(snapshot_->index_of(field));
  }
  std::string_view value(std::string_view) const&& =
      LIBTMUX_DELETED("keep the entity alive while borrowing a row field");

  template <typename FieldEnum>
    requires std::is_enum_v<FieldEnum>
  [[nodiscard]] std::string_view
  value(FieldEnum field) const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(static_cast<std::size_t>(field));
  }
  template <typename FieldEnum>
    requires std::is_enum_v<FieldEnum>
  std::string_view value(FieldEnum) const&& =
      LIBTMUX_DELETED("keep the entity alive while borrowing a row field");

  [[nodiscard]] const std::shared_ptr<const Backend>&
  backend() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return snapshot_->backend();
  }
  const std::shared_ptr<const Backend>& backend() const&& =
      LIBTMUX_DELETED("keep the entity alive while borrowing its backend handle");

  /// Run a command for this entity. An entity read out of a recording has no
  /// server to run it against, and says so rather than doing nothing.
  [[nodiscard]] expected<std::string, CommandFailure>
  run(const CommandRequest& command,
      std::optional<std::size_t> output_limit = {}) const;

  /// The refusal to return when this server is known to get `feature` wrong,
  /// and nothing when it is not. `why` says what it does instead, which is the
  /// part a caller cannot look up.
  [[nodiscard]] std::optional<CommandFailure> refused(ServerFeature feature,
                                                      std::string_view why) const;

public:
  /// The server this entity came from, for a command the typed surface does not
  /// cover. This rather than a public `run`: a command built there would lose
  /// the qualified target the entity knows to use, and a caller reaching for
  /// the escape hatch should be able to see that they are back to raw argv.
  [[nodiscard]] expected<Server, CommandFailure> server() const;

  /// Which tmux server incarnation this came from. Equality and hashing are
  /// defined in terms of it, so two handles opened on one live socket agree but
  /// a handle kept across a restart does not become a handle to the replacement.
  ///
  /// Empty for a value read out of a recording, which is on no server at all.
  [[nodiscard]] std::string_view
  connection_identity() const& noexcept LIBTMUX_LIFETIMEBOUND;
  std::string_view connection_identity() const&& =
      LIBTMUX_DELETED("keep the entity alive while using its connection_identity()");

protected:
  /// Whether another value came from the same tmux server. Out of line because
  /// answering it needs the connection type, which no installed header sees.
  [[nodiscard]] bool same_connection(const Row& other) const noexcept;

  // Whether this server scopes pane and window ids within a session, so that
  // an id alone does not name an object. Out of line for the same reason as
  // `same_connection`: answering it needs the backend. False for a value read
  // out of a recording, which is on no server and can only be compared by id.
  [[nodiscard]] bool ids_scoped_by_session() const noexcept;

private:
  std::shared_ptr<const Snapshot> snapshot_;
  std::size_t row_;
};

} // namespace detail

/// An attach argv and the private route selecting this server incarnation.
/// Keep it alive until the client exits; same-process `exec` leaves the route on disk.
class AttachCommand final {
public:
  AttachCommand(const AttachCommand&) noexcept;
  AttachCommand(AttachCommand&&) noexcept;
  AttachCommand& operator=(const AttachCommand&) noexcept;
  AttachCommand& operator=(AttachCommand&&) noexcept;
  ~AttachCommand();

  /// Exec-order arguments; empty after this value is moved from.
  [[nodiscard]] const std::vector<std::string>&
  argv() const& noexcept LIBTMUX_LIFETIMEBOUND;
  const std::vector<std::string>& argv() const&& =
      LIBTMUX_DELETED("keep the AttachCommand alive while using its argv()");

private:
  struct State;
  explicit AttachCommand(std::shared_ptr<const State> state) noexcept;

  friend class Session;
  std::shared_ptr<const State> state_;
};

/// One session, as one listing saw it.
///
/// Reads its own fields without touching tmux: the listing ran once, and every
/// value here is that moment's. A window created since is not in
/// `window_count`, and a session killed since still answers.
///
/// Equality is the server incarnation and the session id together, so two
/// handles from separate listings of one live server agree, and a handle kept
/// across a restart does not become a handle to whatever reused `$0`.
///
/// # What is on here
///
/// The members fall into a few groups. A call that reaches tmux returns an
/// `expected`, and none throws to report a tmux failure.
///
/// **Reading it.** These read the listing the value came from and never touch
/// tmux. `id()` is tmux's `$` id, which survives a rename where `name()` does
/// not. `attached()` is true for any `client_count()` other than zero, `path()`
/// is the directory a new window starts in, and `group()` is empty unless the
/// session shares its windows with a group.
///
/// `id()`, `name()`, `attached()`, `client_count()`, `window_count()`,
/// `path()`, `created()`, `group()` and `grouped()`
///
/// **Finding what is inside.** `windows()` and `panes()` list what the session
/// holds, and `active_window()` and `active_pane()` name the ones in use. Each
/// asks tmux, so each can fail.
///
/// `windows()`, `panes()`, `active_window()` and `active_pane()`
///
/// **Moving the selection.** Each call answers with the window it landed on.
/// Next and previous wrap around the window list, and a session with one window
/// refuses all three rather than selecting the window already active.
///
/// `select_next_window()`, `select_previous_window()` and
/// `select_last_window()`
///
/// **Adding windows.** A window is created detached and returned. With an
/// `index` in `NewWindowOptions`, an index already in use is refused rather
/// than shifted.
///
/// `new_window()`
///
/// **Changing it.** `rename()` refuses an empty name. `kill()` ends the
/// session, and `detach_clients()` sends every client away and leaves it
/// running. `refresh()` asks tmux again and returns a new value, leaving this
/// one as it was.
///
/// `rename()`, `kill()`, `detach_clients()` and `refresh()`
///
/// **Options and hooks.** `options()` reports the value tmux would use and
/// marks one that comes from a wider scope as inherited. `unset_option()`
/// removes the value set here so the wider scope shows through again.
///
/// `options()`, `option()`, `set_option()`, `unset_option()`, `hooks()` and
/// `set_hook()`
///
/// **Reaching further.** `expand()` asks tmux to expand a format against the
/// session and reports `missing` when the answer is not this session.
/// `show_message()` expands its text as a format, so a `#{...}` in it is
/// substituted. `attach_command()` returns the argv for a terminal you own to
/// run and does not attach.
///
/// `expand()`, `show_message()` and `attach_command()`
class Session : private detail::Row {
public:
  static constexpr std::string_view kNoun{"session"};
  enum class Field : std::size_t {
    id,
    name,
    attached,
    windows,
    path,
    created,
    group,
    grouped,
    count_
  };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::id, "session_id"},
      {Field::name, "session_name"},
      {Field::attached, "session_attached"},
      {Field::windows, "session_windows"},
      {Field::path, "session_path"},
      {Field::created, "session_created"},
      {Field::group, "session_group"},
      {Field::grouped, "session_grouped"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Session(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  [[nodiscard]] SessionId id() const { return SessionId{value(Field::id)}; }
  [[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::name);
  }
  std::string_view
  name() const&& = LIBTMUX_DELETED("keep the Session alive while using its name()");
  /// `session_attached` counts clients rather than rendering a flag, so any
  /// count other than zero means attached.
  [[nodiscard]] bool attached() const noexcept { return client_count() != 0; }
  [[nodiscard]] long long client_count() const noexcept {
    return detail::to_number(value(Field::attached));
  }
  [[nodiscard]] long long window_count() const noexcept {
    return detail::to_number(value(Field::windows));
  }
  /// The directory a new window starts in, not the shell's current directory.
  [[nodiscard]] std::string_view path() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::path);
  }
  std::string_view
  path() const&& = LIBTMUX_DELETED("keep the Session alive while using its path()");
  [[nodiscard]] std::chrono::sys_seconds created() const noexcept {
    return detail::to_time(value(Field::created));
  }
  /// Empty unless the session belongs to a group sharing its windows.
  [[nodiscard]] std::string_view group() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::group);
  }
  std::string_view
  group() const&& = LIBTMUX_DELETED("keep the Session alive while using its group()");
  [[nodiscard]] bool grouped() const noexcept {
    return detail::to_flag(value(Field::grouped));
  }

  /// Two values are the same session when they name the same tmux object on the
  /// same connection — not when they were listed at the same moment. A
  /// session refreshed after a rename equals the one it was refreshed from.
  [[nodiscard]] bool operator==(const Session& other) const noexcept {
    return same_connection(other) && id() == other.id();
  }

  [[nodiscard]] expected<std::vector<Window>, CommandFailure> windows() const;
  [[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
  [[nodiscard]] expected<Window, CommandFailure> active_window() const;
  [[nodiscard]] expected<Pane, CommandFailure> active_pane() const;

  /// Move the selection, and answer with the window it landed on.
  ///
  /// Named for what they do rather than for what they return: `next_window()`
  /// would read as a question, and these change which window is active.
  ///
  /// Relative navigation is tmux's to perform, not a caller's to compute.
  /// Next and previous wrap around the window list, and "last" means the
  /// previously selected window — state only the server holds, which a caller
  /// listing windows has no way to reconstruct.
  ///
  /// Each fails when there is nowhere to go, as tmux does: a session with one
  /// window refuses all three rather than selecting the window already active.
  [[nodiscard]] expected<Window, CommandFailure> select_next_window() const;
  [[nodiscard]] expected<Window, CommandFailure> select_previous_window() const;
  [[nodiscard]] expected<Window, CommandFailure> select_last_window() const;

  /// Created detached: a library call that stole the terminal would be a
  /// surprise, and attaching is a separate decision.
  [[nodiscard]] expected<Window, CommandFailure>
  new_window(std::string_view name) const;
  [[nodiscard]] expected<Window, CommandFailure>
  new_window(NewWindowOptions options) const;

  [[nodiscard]] expected<void, CommandFailure> rename(std::string_view name) const;
  [[nodiscard]] expected<void, CommandFailure> kill() const;
  [[nodiscard]] expected<Session, CommandFailure> refresh() const;

  /// Session options. Reading reports the value tmux would use, marking one
  /// that comes from a wider scope as inherited rather than hiding it.
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
  [[nodiscard]] expected<OptionEntry, CommandFailure>
  option(std::string_view name) const;
  [[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name,
                                                          std::string_view value) const;
  /// Remove the value set here, so the wider scope shows through again.
  [[nodiscard]] expected<void, CommandFailure>
  unset_option(std::string_view name) const;

  /// A command line that attaches a terminal to this session.
  ///
  /// Not a method that attaches: a tmux client needs a terminal, and every
  /// command this library runs talks to it through pipes, so an attach it
  /// performed itself could only ever fail. Spawn the returned argv and retain
  /// the value until that client exits.
  [[nodiscard]] expected<AttachCommand, CommandFailure> attach_command() const;

  /// Send every client here away, leaving the session running.
  [[nodiscard]] expected<void, CommandFailure> detach_clients() const;

  /// Ask tmux to expand a format against this session. The fields above are
  /// what a session is; this reaches the rest of tmux's vocabulary without a
  /// method per variable.
  ///
  /// A target tmux cannot find is not an error to tmux. It expands the fields
  /// it cannot resolve to nothing, prints the literals around them, and exits
  /// zero — so a session that has been killed answers with a blank that reads
  /// like a value. This asks for the session's own id alongside the caller's
  /// format and reports `missing` when the answer is not this session.
  [[nodiscard]] expected<std::string, CommandFailure>
  expand(std::string_view format) const;

  /// Put a message on the status line of every client attached here, and send
  /// it to a control client as `%message`.
  ///
  /// tmux expands the text as a format, so a `#{...}` in it is substituted
  /// rather than shown. Text built from data belongs in `escape_literal` first.
  [[nodiscard]] expected<void, CommandFailure>
  show_message(std::string_view text) const;

  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> hooks() const;
  [[nodiscard]] expected<void, CommandFailure> set_hook(std::string_view name,
                                                        std::string_view command) const;
};

/// One window, as one listing saw it.
///
/// A window can be linked into more than one session; this handle carries the
/// session it was reached through, which is the one its qualified target
/// addresses.
///
/// Reads its own fields without touching tmux, on the same terms as
/// `Session`.
///
/// # What is on here
///
/// The members fall into a few groups. A call that reaches tmux returns an
/// `expected`, and none throws to report a tmux failure.
///
/// **Reading it.** These read the listing the value came from and never touch
/// tmux. A window can be linked into several sessions, and the value carries
/// the one it was listed from: `session_id()` names it, and `linked_sessions()`
/// counts how many hold the window. `index()` is a position that `base-index`
/// can start anywhere, and `layout()` is an opaque token to hand back to
/// `select_layout()` as received.
///
/// `id()`, `name()`, `active()`, `session_id()`, `index()`, `pane_count()`,
/// `width()`, `height()`, `layout()`, `zoomed()`, `bell()`, `activity()` and
/// `linked_sessions()`
///
/// **Finding its neighbours.** `session()`, `panes()` and `active_pane()` ask
/// tmux, so each can fail. `checked_target()` qualifies the window by the
/// session it was listed from, because a bare `@id` leaves tmux to pick one of
/// its homes.
///
/// `session()`, `panes()`, `active_pane()`, `checked_target()` and `target()`
///
/// **Splitting and arranging.** `split()` divides the window's active pane and
/// returns the new one. A layout name, a saved layout string or, from tmux 3.8,
/// a JSON layout goes to `select_layout()`, and a shape tmux does not accept is
/// refused before it is sent. `next_layout()`, `previous_layout()` and
/// `rotate()` succeed on a window with one pane and change nothing, where
/// `select_last_pane()` refuses it.
///
/// `split()`, `select_layout()`, `resize()`, `next_layout()`,
/// `previous_layout()`, `rotate()` and `select_last_pane()`
///
/// **Linking and moving.** `link_to()` shows the same window in another
/// session, not a copy. `unlink()` refuses to remove the last link, and
/// `kill()` is how to be rid of the window. `swap_with()` keeps both ids, and
/// `move_to()` stays in the same session.
///
/// `link_to()`, `unlink()`, `swap_with()`, `move_to()` and `select()`
///
/// **Changing it.** `refresh()` asks tmux again and returns a new value,
/// leaving this one as it was.
///
/// `rename()`, `kill()` and `refresh()`
///
/// **Options.** `options()`, `option()`, `set_option()` and `unset_option()`
/// take the window as the context for tmux's lookup, so the window selects the
/// inheritance chain and not which names are legal.
///
/// `options()`, `option()`, `set_option()` and `unset_option()`
///
/// **Reaching further.** `expand()` reports `missing` for a window that has
/// gone rather than answering with a blank. `show_message()` expands its text
/// against this window, even while another is active.
///
/// `expand()` and `show_message()`
class Window : private detail::Row {
public:
  static constexpr std::string_view kNoun{"window"};
  static constexpr std::string_view kSessionNameField{"session_name"};
  enum class Field : std::size_t {
    id,
    name,
    active,
    session_id,
    index,
    panes,
    width,
    height,
    layout,
    zoomed,
    bell,
    activity,
    linked_sessions,
    count_
  };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::id, "window_id"},
      {Field::name, "window_name"},
      {Field::active, "window_active"},
      {Field::session_id, "session_id"},
      {Field::index, "window_index"},
      {Field::panes, "window_panes"},
      {Field::width, "window_width"},
      {Field::height, "window_height"},
      {Field::layout, "window_layout"},
      {Field::zoomed, "window_zoomed_flag"},
      {Field::bell, "window_bell_flag"},
      {Field::activity, "window_activity_flag"},
      {Field::linked_sessions, "window_linked_sessions"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Window(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  [[nodiscard]] WindowId id() const { return WindowId{value(Field::id)}; }
  [[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::name);
  }
  std::string_view
  name() const&& = LIBTMUX_DELETED("keep the Window alive while using its name()");
  [[nodiscard]] bool active() const noexcept {
    return detail::to_flag(value(Field::active));
  }
  /// The link to the parent, carried in the row so traversal upward costs
  /// nothing until the parent itself is wanted.
  [[nodiscard]] SessionId session_id() const {
    return SessionId{value(Field::session_id)};
  }
  /// Position within its session, which `base-index` is free to start anywhere.
  [[nodiscard]] long long index() const noexcept {
    return detail::to_number(value(Field::index));
  }
  [[nodiscard]] long long pane_count() const noexcept {
    return detail::to_number(value(Field::panes));
  }
  [[nodiscard]] long long width() const noexcept {
    return detail::to_number(value(Field::width));
  }
  [[nodiscard]] long long height() const noexcept {
    return detail::to_number(value(Field::height));
  }
  /// An opaque token: hand it back to `select_layout` exactly as received,
  /// and do not parse its shape. tmux 3.8+ reports JSON here for a plain
  /// client, and keeps the classic layout string for a control client
  /// unless that client has asked tmux for JSON with `refresh-client -f
  /// new-layouts` — which `Connection::connect` sends on every connection,
  /// so control mode through this library gets JSON on 3.8+ too.
  ///
  /// A version's own `layout()` output round-trips through its own
  /// `select_layout` on that version; see that method's comment for what
  /// "round-trips" promises and what it does not.
  [[nodiscard]] std::string_view layout() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::layout);
  }
  std::string_view
  layout() const&& = LIBTMUX_DELETED("keep the Window alive while using its layout()");
  [[nodiscard]] bool zoomed() const noexcept {
    return detail::to_flag(value(Field::zoomed));
  }
  [[nodiscard]] bool bell() const noexcept {
    return detail::to_flag(value(Field::bell));
  }
  [[nodiscard]] bool activity() const noexcept {
    return detail::to_flag(value(Field::activity));
  }
  /// How many sessions hold this window. More than one means the same window
  /// is shown in several places, and a command aimed at a bare id could land
  /// on any of them — which is why targets here are qualified.
  [[nodiscard]] long long linked_sessions() const noexcept {
    return detail::to_number(value(Field::linked_sessions));
  }
  /// The owning psmux route carried by Windows live snapshots. Empty on POSIX
  /// and in recordings made from the backward-compatible `kFields` schema.
  [[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(kSessionNameField);
  }
  std::string_view session_name() const&& =
      LIBTMUX_DELETED("keep the entity alive while using its session_name()");

  /// Two values are the same window when they name the same tmux object on the
  /// same connection — not when they were listed at the same moment. A
  /// window refreshed after a rename equals the one it was refreshed from.
  [[nodiscard]] bool operator==(const Window& other) const noexcept {
    return same_connection(other) &&
           detail::same_entity_id(ids_scoped_by_session(), value(Field::id),
                                  value(Field::session_id), other.value(Field::id),
                                  other.value(Field::session_id));
  }

  /// How to address this window, and the reason a window id alone will not do.
  ///
  /// The same window can be linked into several sessions, and a bare `@id`
  /// leaves tmux to pick one of those homes: the index it reports, the session
  /// it names, and the link a move or a kill lands on then depend on a choice
  /// the caller did not make. Qualifying by the session this window was listed
  /// from names one link.
  ///
  /// Prefer `checked_target()`; this source-compatible form returns an empty
  /// string when psmux cannot bind a reusable target without a stale race.
  [[nodiscard]] expected<std::string, CommandFailure> checked_target() const;

  [[nodiscard]] expected<Session, CommandFailure> session() const;
  [[nodiscard]] expected<std::vector<Pane>, CommandFailure> panes() const;
  [[nodiscard]] expected<Pane, CommandFailure> active_pane() const;

  [[nodiscard]] expected<Pane, CommandFailure> split() const;
  [[nodiscard]] expected<Pane, CommandFailure> split(SplitOptions options) const;
  [[nodiscard]] expected<void, CommandFailure> rename(std::string_view name) const;

  /// Rearrange the panes. tmux names five layouts, plus two mirrored ones on
  /// tmux 3.5+, and also accepts the layout description `layout()` returns.
  ///
  /// Restoring one exactly — the same pane back at the same position, not
  /// only the same shape — holds on tmux 3.8+, where the saved string is
  /// JSON and carries each pane's id. On tmux 3.7 and earlier the classic
  /// layout string restores the shape but can rotate which pane lands in
  /// which cell (measured against raw tmux; not a choice this library
  /// makes). A JSON layout is refused before 3.8, the first release that
  /// sends one, and a mirrored preset before 3.5.
  ///
  /// Anything not shaped like one of those — a leading `-`, a name tmux
  /// does not know, or an incomplete layout string — is refused before
  /// reaching tmux rather than passed through: on tmux 3.3 and 3.3a, that
  /// shape crashes the server outright rather than being refused.
  [[nodiscard]] expected<void, CommandFailure>
  select_layout(std::string_view layout) const;
  [[nodiscard]] expected<void, CommandFailure> resize(long long width,
                                                      long long height) const;
  /// Step through tmux's preset arrangements, and turn the panes within the
  /// one in use.
  ///
  /// The layouts are tmux's list, not a caller's: asking for "the next one"
  /// is the only way to reach them without naming each. Rotating is a
  /// different act — it moves which pane occupies which cell and leaves the
  /// cells where they are.
  ///
  /// None of the three refuses a window holding a single pane. tmux accepts
  /// all of them there and changes nothing, which is worth knowing before
  /// treating success as evidence that something moved.
  [[nodiscard]] expected<void, CommandFailure> next_layout() const;
  [[nodiscard]] expected<void, CommandFailure> previous_layout() const;
  [[nodiscard]] expected<void, CommandFailure> rotate() const;
  /// Go back to the pane that was selected before the current one, and
  /// answer with it.
  ///
  /// Server state, like the window equivalent: nothing in a listing says
  /// which pane that was. A window holding one pane is refused rather than
  /// reselecting it, which is what tmux does.
  [[nodiscard]] expected<Pane, CommandFailure> select_last_pane() const;

  /// Show this window in another session as well. The same window, not a
  /// copy: what runs in it is running in one place and shown in two.
  [[nodiscard]] expected<void, CommandFailure> link_to(const Session& target) const;

  /// Stop showing it in the session this value came from.
  ///
  /// tmux refuses to remove the last link rather than leaving a window no
  /// session holds, and that refusal is kept: a caller who meant to be rid
  /// of the window wants `kill`, which says so.
  [[nodiscard]] expected<void, CommandFailure> unlink() const;

  /// Exchange positions with another window, keeping both ids.
  [[nodiscard]] expected<void, CommandFailure> swap_with(const Window& other) const;
  /// Move to another index within the same session.
  [[nodiscard]] expected<void, CommandFailure> move_to(long long index) const;

  /// Ask tmux to expand a format against this window: the same reach the
  /// session form gives, guarded the same way. A window that has gone reports
  /// `missing` rather than answering with a blank.
  [[nodiscard]] expected<std::string, CommandFailure>
  expand(std::string_view format) const;

  /// Show a message to the clients watching this window's session.
  ///
  /// The window is the context the text expands in, not just who sees it:
  /// `#{window_name}` in a message sent from here names this window even
  /// while another is the active one.
  [[nodiscard]] expected<void, CommandFailure>
  show_message(std::string_view text) const;

  [[nodiscard]] expected<void, CommandFailure> select() const;
  [[nodiscard]] expected<void, CommandFailure> kill() const;
  [[nodiscard]] expected<Window, CommandFailure> refresh() const;

  /// Window options. tmux looks a named option up in the table it belongs to,
  /// so the scope here selects which window provides the context and the
  /// inheritance chain, not which names are legal.
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
  [[nodiscard]] expected<OptionEntry, CommandFailure>
  option(std::string_view name) const;
  [[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name,
                                                          std::string_view value) const;
  [[nodiscard]] expected<void, CommandFailure>
  unset_option(std::string_view name) const;
};

/// One pane, as one listing saw it.
///
/// The narrowest thing tmux addresses, and the only one that owns a process:
/// `pid` is the command tmux started, not the shell's children, so a pane
/// running a program under a shell reports the shell.
///
/// Reads its own fields without touching tmux, on the same terms as
/// `Session`.
///
/// # What is on here
///
/// The members fall into a few groups. A call that reaches tmux returns an
/// `expected`, and none throws to report a tmux failure.
///
/// **Reading it.** These read the listing the value came from and never touch
/// tmux. `command()` is what runs in the pane now, which is not what started
/// it, and `pid()` is the command tmux started, so a program under a shell
/// reports the shell. `exit_status()` is absent until the process has gone, and
/// only a pane held by `remain-on-exit` can report one.
///
/// `id()`, `command()`, `active()`, `window_id()`, `session_id()`, `index()`,
/// `title()`, `pid()`, `tty()`, `path()`, `width()`, `height()`, `dead()`,
/// `in_mode()`, `at_top()`, `at_bottom()`, `at_left()`, `at_right()`,
/// `piping()`, `left()`, `top()` and `exit_status()`
///
/// **Finding its parents.** Each asks tmux, so each can fail.
///
/// `window()` and `session()`
///
/// **Sending input.** `send_text()` sends literal text, never read as key names
/// or formats and never followed by a newline you did not ask for, and refuses
/// empty text. `send_line()` sends the text and Enter in one batch, so a
/// refused line is not followed by an Enter. `paste()` delivers a buffer as if
/// typed and does not run it.
///
/// `send_text()`, `send_key()`, `send_line()` and `paste()`
///
/// **Reading output.** `capture()` returns what the pane shows as tmux printed
/// it. A capture that does not fit its output limit is reported rather than
/// cut, so a caller reading history passes the size it can hold in
/// `CaptureOptions::output_limit`. `wait_for_text()` waits until the pane
/// produces the text, not until it appears on screen, and `WaitResult::path`
/// says whether the control stream or a re-read of the screen answered.
///
/// `capture()`, `wait_for_text()` and `Server::wait_for_text()`
///
/// **Splitting and arranging.** `split()` divides this exact pane, not
/// whichever pane in its window is active. `break_out()` takes the pane into a
/// window of its own and returns that window, and `join()` moves it into
/// another window and keeps its id. `toggle_zoom()` gives the window to this
/// pane when it is not zoomed.
///
/// `split()`, `set_width()`, `set_height()`, `swap_with()`, `toggle_zoom()`,
/// `break_out()`, `join()` and `select()`
///
/// **Modes, piping and history.** `enter_copy_mode()` needs no attached client,
/// and entering twice is harmless. `leave_mode()` refuses a pane in no mode
/// with tmux's "not in a mode". Starting a second pipe replaces the first, and
/// `stop_piping()` is harmless on a pane that was not piping. `clear_history()`
/// forgets the scrollback without restarting what runs.
///
/// `enter_copy_mode()`, `leave_mode()`, `pipe_to()`, `stop_piping()`,
/// `clear_history()` and `set_title()`
///
/// **Changing it.** `respawn()` refuses a pane whose process is still running
/// unless `replace_running` is set. `refresh()` asks tmux again and returns a
/// new value, leaving this one as it was.
///
/// `respawn()`, `kill()` and `refresh()`
///
/// **Options.** Pane options are the narrowest scope tmux has, at the end of a
/// chain that runs pane, window, session, global.
///
/// `options()`, `option()`, `set_option()` and `unset_option()`
///
/// **Reaching further.** `expand()` reads `#{pane_current_command}` and
/// `#{pane_current_path}`, which change under a value that stays still, and
/// reports `missing` for a pane that has gone. `show_message()` expands its
/// text against this pane.
///
/// `expand()` and `show_message()`
class Pane : private detail::Row {
public:
  static constexpr std::string_view kNoun{"pane"};
  static constexpr std::string_view kSessionNameField{"session_name"};
  enum class Field : std::size_t {
    id,
    command,
    active,
    window_id,
    session_id,
    index,
    title,
    pid,
    tty,
    path,
    width,
    height,
    dead,
    in_mode,
    at_top,
    at_bottom,
    at_left,
    at_right,
    piping,
    left,
    top,
    exit_status,
    count_
  };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::id, "pane_id"},
      {Field::command, "pane_current_command"},
      {Field::active, "pane_active"},
      {Field::window_id, "window_id"},
      {Field::session_id, "session_id"},
      {Field::index, "pane_index"},
      {Field::title, "pane_title"},
      {Field::pid, "pane_pid"},
      {Field::tty, "pane_tty"},
      {Field::path, "pane_current_path"},
      {Field::width, "pane_width"},
      {Field::height, "pane_height"},
      {Field::dead, "pane_dead"},
      {Field::in_mode, "pane_in_mode"},
      {Field::at_top, "pane_at_top"},
      {Field::at_bottom, "pane_at_bottom"},
      {Field::at_left, "pane_at_left"},
      {Field::at_right, "pane_at_right"},
      {Field::piping, "pane_pipe"},
      {Field::left, "pane_left"},
      {Field::top, "pane_top"},
      {Field::exit_status, "pane_dead_status"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Pane(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  [[nodiscard]] PaneId id() const { return PaneId{value(Field::id)}; }
  /// What is running in the pane now, which is not what started it.
  [[nodiscard]] std::string_view command() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::command);
  }
  std::string_view
  command() const&& = LIBTMUX_DELETED("keep the Pane alive while using its command()");
  [[nodiscard]] bool active() const noexcept {
    return detail::to_flag(value(Field::active));
  }
  [[nodiscard]] WindowId window_id() const { return WindowId{value(Field::window_id)}; }
  [[nodiscard]] SessionId session_id() const {
    return SessionId{value(Field::session_id)};
  }
  [[nodiscard]] long long index() const noexcept {
    return detail::to_number(value(Field::index));
  }
  [[nodiscard]] std::string_view title() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::title);
  }
  std::string_view
  title() const&& = LIBTMUX_DELETED("keep the Pane alive while using its title()");
  [[nodiscard]] long long pid() const noexcept {
    return detail::to_number(value(Field::pid));
  }
  [[nodiscard]] std::string_view tty() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::tty);
  }
  std::string_view
  tty() const&& = LIBTMUX_DELETED("keep the Pane alive while using its tty()");
  [[nodiscard]] std::string_view path() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::path);
  }
  std::string_view
  path() const&& = LIBTMUX_DELETED("keep the Pane alive while using its path()");
  [[nodiscard]] long long width() const noexcept {
    return detail::to_number(value(Field::width));
  }
  [[nodiscard]] long long height() const noexcept {
    return detail::to_number(value(Field::height));
  }
  /// A pane whose program exited while `remain-on-exit` kept it on screen.
  [[nodiscard]] bool dead() const noexcept {
    return detail::to_flag(value(Field::dead));
  }
  /// Copy mode and its relatives, in which sent keys move the cursor rather
  /// than reaching the program.
  [[nodiscard]] bool in_mode() const noexcept {
    return detail::to_flag(value(Field::in_mode));
  }
  [[nodiscard]] bool at_top() const noexcept {
    return detail::to_flag(value(Field::at_top));
  }
  [[nodiscard]] bool at_bottom() const noexcept {
    return detail::to_flag(value(Field::at_bottom));
  }
  [[nodiscard]] bool at_left() const noexcept {
    return detail::to_flag(value(Field::at_left));
  }
  [[nodiscard]] bool at_right() const noexcept {
    return detail::to_flag(value(Field::at_right));
  }
  /// Whether this pane's output is currently being copied to a command.
  [[nodiscard]] bool piping() const noexcept {
    return detail::to_flag(value(Field::piping));
  }
  /// Position within the window, in cells from its top-left corner — the
  /// geometry `select_layout`'s saved arrangement places panes at.
  [[nodiscard]] long long left() const noexcept {
    return detail::to_number(value(Field::left));
  }
  /// Its counterpart along the other axis.
  [[nodiscard]] long long top() const noexcept {
    return detail::to_number(value(Field::top));
  }
  /// What the pane's process exited with, once it has.
  ///
  /// Optional rather than a number because zero is a real exit status and
  /// "still running" is not a status at all — tmux renders the field empty
  /// until the process is gone. Only a pane held on screen by `remain-on-exit`
  /// can report one: without it tmux destroys the pane, and there is nothing
  /// left to ask.
  [[nodiscard]] std::optional<int> exit_status() const noexcept {
    const std::string_view raw = value(Field::exit_status);
    if (raw.empty()) {
      return std::nullopt;
    }
    int status = 0;
    const char* const end = raw.data() + raw.size();
    const auto [stopped, code] = std::from_chars(raw.data(), end, status);
    if (code != std::errc{} || stopped != end) {
      return std::nullopt;
    }
    return status;
  }
  /// The owning psmux route carried by Windows live snapshots. Empty on POSIX
  /// and in recordings made from the backward-compatible `kFields` schema.
  [[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(kSessionNameField);
  }
  std::string_view session_name() const&& =
      LIBTMUX_DELETED("keep the entity alive while using its session_name()");

  /// Two values are the same pane when they name the same tmux object on the
  /// same connection — not when they were listed at the same moment. A
  /// pane refreshed after a rename equals the one it was refreshed from.
  [[nodiscard]] bool operator==(const Pane& other) const noexcept {
    return same_connection(other) &&
           detail::same_entity_id(ids_scoped_by_session(), value(Field::id),
                                  value(Field::session_id), other.value(Field::id),
                                  other.value(Field::session_id));
  }

  [[nodiscard]] expected<Window, CommandFailure> window() const;
  [[nodiscard]] expected<Session, CommandFailure> session() const;

  /// Literal text, never interpreted as key names or formats, and never
  /// followed by a newline the caller did not ask for.
  [[nodiscard]] expected<void, CommandFailure> send_text(std::string_view text) const;
  [[nodiscard]] expected<void, CommandFailure> send_key(std::string_view key) const;

  /// The text and then Enter, as one tmux invocation.
  ///
  /// Running a command in a pane is two commands to tmux, and sending them
  /// separately costs two round trips and leaves a window where the line is
  /// typed and not submitted. This sends both in one batch, which tmux runs
  /// fail-fast, so a refused line is not followed by an Enter.
  ///
  /// Empty text sends Enter alone, which is what submitting a blank line
  /// means. `send_text` refuses it instead: there, nothing would be sent.
  [[nodiscard]] expected<void, CommandFailure> send_line(std::string_view text) const;

  /// Split this exact pane rather than whichever pane in its window happens to
  /// be active.
  [[nodiscard]] expected<Pane, CommandFailure> split(SplitOptions options = {}) const;

  /// The visible contents, as tmux printed them. `capture_lines` frames it into
  /// lines, and takes a named string: the lines are views into it, so framing
  /// this return value directly is a compile error rather than a dangling read.
  ///
  /// A pane's scrollback can be far larger than the default bound, and a
  /// capture that does not fit is reported rather than cut, so a caller reading
  /// history passes the size it is prepared to hold.
  [[nodiscard]] expected<std::string, CommandFailure> capture() const;
  [[nodiscard]] expected<std::string, CommandFailure>
  capture(CaptureOptions options) const;

  /// Wait until this pane produces `wanted`, rather than until it merely
  /// appears on screen. Prefers the control stream's <code>\%output</code> and falls
  /// back to re-reading the screen when no connection can be opened; `WaitOptions` says
  /// which, and `WaitResult::path` says which answered. A caller that typed the text it
  /// is waiting for names it in `WaitOptions::sent`, or the shell's echo of its own
  /// command is credited to the pane as output.
  [[nodiscard]] expected<WaitResult, CommandFailure>
  wait_for_text(std::string_view wanted, const WaitOptions& options = {}) const;

  [[nodiscard]] expected<void, CommandFailure> set_width(long long width) const;
  [[nodiscard]] expected<void, CommandFailure> set_height(long long height) const;
  [[nodiscard]] expected<void, CommandFailure> swap_with(const Pane& other) const;

  /// Toggle whether this pane's window is zoomed onto it — the whole window
  /// given over to one pane, full size. Zoom is window state, which
  /// `Window::zoomed()` reads; naming a pane here is how tmux picks which one
  /// to give the window to.
  ///
  /// Only the zoom-in direction reads this pane: a window already zoomed
  /// unzooms on any target, this pane included, and stays on whichever pane
  /// it was zoomed onto (measured against raw tmux).
  [[nodiscard]] expected<void, CommandFailure> toggle_zoom() const;

  /// Take this pane out into a window of its own, which is returned. If it is
  /// already the window's only pane, return that window without moving it.
  /// An empty name leaves tmux to name the window after what is running.
  [[nodiscard]] expected<Window, CommandFailure>
  break_out(std::string_view name = {}) const;

  /// Move this pane into another window, splitting it. The other half of
  /// `break_out`: that takes the tree apart, this puts it back.
  ///
  /// The pane keeps its id, so a value held across the move still names it.
  /// The window it came from disappears if it held nothing else, which is
  /// why the target is named rather than inferred from where this pane is.
  [[nodiscard]] expected<void, CommandFailure> join(const Window& target) const;

  /// Put this pane into copy mode, where its contents can be scrolled and
  /// selected rather than typed into.
  ///
  /// Needs no attached client: the mode is pane state, which `in_mode`
  /// reports. Entering twice is harmless.
  [[nodiscard]] expected<void, CommandFailure> enter_copy_mode() const;

  /// Leave whatever mode the pane is in.
  ///
  /// A pane in no mode is refused, with tmux's "not in a mode". That is kept
  /// rather than smoothed into success: checking first would cost a round
  /// trip and still race, and a caller who cares can read `in_mode` or
  /// ignore the failure.
  [[nodiscard]] expected<void, CommandFailure> leave_mode() const;

  /// Copy everything this pane prints to a shell command, until told to
  /// stop. The command runs on the tmux server's machine with the pane's
  /// output on its standard input.
  ///
  /// Starting a second pipe replaces the first: tmux keeps one per pane, so
  /// there is nothing to close and nothing to leak.
  [[nodiscard]] expected<void, CommandFailure> pipe_to(std::string_view command) const;

  /// Stop copying. Harmless on a pane that was not piping.
  [[nodiscard]] expected<void, CommandFailure> stop_piping() const;

  /// Name this pane. The title is what `#{pane_title}` reports and what a
  /// status line can show; it survives the process being replaced.
  [[nodiscard]] expected<void, CommandFailure> set_title(std::string_view title) const;

  /// Start the pane's command again.
  ///
  /// tmux refuses a pane whose process is still running unless told to kill
  /// it, and that refusal is kept rather than smoothed over: replacing a
  /// live process is a decision, so `replace_running` has to be asked for.
  [[nodiscard]] expected<void, CommandFailure>
  respawn(RespawnOptions options = {}) const;

  /// Forget the scrollback, which is the only way to bound a pane's memory
  /// without restarting what is running in it.
  [[nodiscard]] expected<void, CommandFailure> clear_history() const;

  /// Ask tmux to expand a format against this pane. `#{pane_current_command}`
  /// and `#{pane_current_path}` are the two most callers reach for, and
  /// neither is a field this class carries: both change under a value that
  /// stays still.
  ///
  /// Guarded like the session and window forms, because tmux answers a pane
  /// that has gone with a blank and a zero exit status.
  [[nodiscard]] expected<std::string, CommandFailure>
  expand(std::string_view format) const;

  /// Show a message to the clients watching this pane's session, expanded
  /// against this pane.
  [[nodiscard]] expected<void, CommandFailure>
  show_message(std::string_view text) const;

  /// Deliver a buffer's text to this pane, as if it had been typed. The text
  /// arrives on the command line and is not run: a caller wanting it executed
  /// sends Enter afterwards, which is the same distinction `send_text` draws.
  ///
  /// `consume` is tmux's `-d`, deleting the buffer once it has been pasted,
  /// which is what a caller treating it as a one-shot transfer wants.
  [[nodiscard]] expected<void, CommandFailure> paste(const Buffer& buffer,
                                                     PasteOptions options = {}) const;

  [[nodiscard]] expected<void, CommandFailure> select() const;
  [[nodiscard]] expected<void, CommandFailure> kill() const;
  [[nodiscard]] expected<Pane, CommandFailure> refresh() const;

  /// Pane options, the narrowest scope tmux has, and the end of an inheritance
  /// chain that runs pane, window, session, global.
  [[nodiscard]] expected<std::vector<OptionEntry>, CommandFailure> options() const;
  [[nodiscard]] expected<OptionEntry, CommandFailure>
  option(std::string_view name) const;
  [[nodiscard]] expected<void, CommandFailure> set_option(std::string_view name,
                                                          std::string_view value) const;
  [[nodiscard]] expected<void, CommandFailure>
  unset_option(std::string_view name) const;
};

/// One command this tmux understands.
///
/// The list is how a caller asks what the server can do rather than deducing
/// it from a version string. A build with commands compiled out, or a
/// version between releases, answers for itself.
class Command : private detail::Row {
public:
  static constexpr std::string_view kNoun{"command"};
  enum class Field : std::size_t { name, alias, usage, count_ };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::name, "command_list_name"},
      {Field::alias, "command_list_alias"},
      {Field::usage, "command_list_usage"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Command(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  [[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::name);
  }
  std::string_view
  name() const&& = LIBTMUX_DELETED("keep the Command alive while using its name()");
  /// tmux's short form, such as `lscm` for `list-commands`. Empty when the
  /// command has none.
  [[nodiscard]] std::string_view alias() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::alias);
  }
  std::string_view
  alias() const&& = LIBTMUX_DELETED("keep the Command alive while using its alias()");
  /// The flags and arguments, as tmux prints them in its own help.
  [[nodiscard]] std::string_view usage() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::usage);
  }
  std::string_view
  usage() const&& = LIBTMUX_DELETED("keep the Command alive while using its usage()");

  [[nodiscard]] bool operator==(const Command& other) const noexcept {
    return same_connection(other) && name() == other.name();
  }
};

/// A named piece of text the server holds, outliving the pane it came from.
///
/// tmux's cut buffers are the clipboard between panes: a pane's selection
/// lands in one, and pasting reads one back. They belong to the server, not
/// to any pane, which is why they are listed from it.
class Buffer : private detail::Row {
public:
  static constexpr std::string_view kNoun{"buffer"};
  enum class Field : std::size_t { name, size, sample, created, count_ };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::name, "buffer_name"},
      {Field::size, "buffer_size"},
      {Field::sample, "buffer_sample"},
      {Field::created, "buffer_created"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Buffer(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  /// Named by the caller, or by tmux as `buffer0` and upward when it is not.
  [[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::name);
  }
  std::string_view
  name() const&& = LIBTMUX_DELETED("keep the Buffer alive while using its name()");
  [[nodiscard]] long long size() const noexcept {
    return detail::to_number(value(Field::size));
  }
  /// The opening of the contents, as tmux prints it in a listing. Truncated,
  /// and with control characters rendered — `contents()` reads the bytes.
  [[nodiscard]] std::string_view sample() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::sample);
  }
  std::string_view
  sample() const&& = LIBTMUX_DELETED("keep the Buffer alive while using its sample()");
  [[nodiscard]] std::chrono::sys_seconds created() const noexcept {
    return detail::to_time(value(Field::created));
  }

  [[nodiscard]] bool operator==(const Buffer& other) const noexcept {
    return same_connection(other) && name() == other.name();
  }

  /// The whole contents. tmux prints them with no trailing newline, so what
  /// comes back is exactly what was put in.
  [[nodiscard]] expected<std::string, CommandFailure> contents() const;
  [[nodiscard]] expected<void, CommandFailure> remove() const;

private:
  friend class Server;
};

/// One attached client, as one listing saw it.
///
/// The shortest-lived of these: a client goes away with its terminal, so a
/// handle outlives what it names more often than the others do. It is named
/// by its tty rather than by an id tmux issues.
class Client : private detail::Row {
public:
  static constexpr std::string_view kNoun{"client"};
  enum class Field : std::size_t {
    name,
    session_name,
    read_only,
    tty,
    width,
    height,
    created,
    last_activity,
    terminal,
    control_mode,
    pid,
    active_pane_id,
    flags,
    window_id,
    count_
  };
  static constexpr std::array kFields = detail::make_field_names<Field>({{
      {Field::name, "client_name"},
      {Field::session_name, "client_session"},
      {Field::read_only, "client_readonly"},
      {Field::tty, "client_tty"},
      {Field::width, "client_width"},
      {Field::height, "client_height"},
      {Field::created, "client_created"},
      {Field::last_activity, "client_activity"},
      {Field::terminal, "client_termname"},
      {Field::control_mode, "client_control_mode"},
      {Field::pid, "client_pid"},
      {Field::active_pane_id, "pane_id"},
      {Field::flags, "client_flags"},
      {Field::window_id, "window_id"},
  }});
  [[nodiscard]] static constexpr std::string_view field_name(Field field) noexcept {
    return kFields[static_cast<std::size_t>(field)];
  }

  Client(std::shared_ptr<const Snapshot> snapshot, std::size_t row) noexcept
      : Row{std::move(snapshot), row} {}

  using Row::connection_identity;
  using Row::server;
  friend struct detail::EntityFieldAccess;

  /// A client is named by its terminal path, which is the only stable handle
  /// tmux gives; there is no client id format.
  [[nodiscard]] std::string_view name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::name);
  }
  std::string_view
  name() const&& = LIBTMUX_DELETED("keep the Client alive while using its name()");
  [[nodiscard]] std::string_view session_name() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::session_name);
  }
  std::string_view session_name() const&& =
      LIBTMUX_DELETED("keep the Client alive while using its session_name()");
  [[nodiscard]] bool read_only() const noexcept {
    return detail::to_flag(value(Field::read_only));
  }
  [[nodiscard]] std::string_view tty() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::tty);
  }
  std::string_view
  tty() const&& = LIBTMUX_DELETED("keep the Client alive while using its tty()");
  [[nodiscard]] long long width() const noexcept {
    return detail::to_number(value(Field::width));
  }
  [[nodiscard]] long long height() const noexcept {
    return detail::to_number(value(Field::height));
  }
  [[nodiscard]] std::chrono::sys_seconds created() const noexcept {
    return detail::to_time(value(Field::created));
  }
  [[nodiscard]] std::chrono::sys_seconds last_activity() const noexcept {
    return detail::to_time(value(Field::last_activity));
  }
  [[nodiscard]] std::string_view terminal() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::terminal);
  }
  std::string_view terminal() const&& =
      LIBTMUX_DELETED("keep the Client alive while using its terminal()");
  /// A control-mode client is a program driving tmux, not a terminal.
  [[nodiscard]] bool control_mode() const noexcept {
    return detail::to_flag(value(Field::control_mode));
  }
  [[nodiscard]] long long pid() const noexcept {
    return detail::to_number(value(Field::pid));
  }
  /// The session window's active pane, not independent client-local focus.
  [[nodiscard]] PaneId active_pane_id() const {
    return PaneId{value(Field::active_pane_id)};
  }
  [[nodiscard]] std::string_view flags() const& noexcept LIBTMUX_LIFETIMEBOUND {
    return value(Field::flags);
  }
  std::string_view
  flags() const&& = LIBTMUX_DELETED("keep the Client alive while using its flags()");
  [[nodiscard]] WindowId window_id() const { return WindowId{value(Field::window_id)}; }

  /// Two values are the same client when they name the same terminal on the
  /// same connection.
  [[nodiscard]] bool operator==(const Client& other) const noexcept {
    return same_connection(other) && name() == other.name();
  }

  [[nodiscard]] expected<Session, CommandFailure> session() const;

  /// Point this client at another session, leaving it attached.
  [[nodiscard]] expected<void, CommandFailure> switch_to(const Session& session) const;
  [[nodiscard]] expected<void, CommandFailure> detach() const;
  /// Redraw, and tell tmux the size this client is now, which matters for a
  /// control-mode client whose size tmux cannot otherwise observe.
  [[nodiscard]] expected<void, CommandFailure> refresh() const;
};

// Typed field handles. A handle exists for every field a filter can compare —
// the strings and the flags — and names the tmux token beside the accessor, so
// an expression can be evaluated here and translated to a tmux `-f` filter
// later without a second table to keep in step.

/// Written as tmux would name it, with the detail that identifies it: an id
/// and the thing a reader recognises it by. Declared against a forward-declared
/// stream so no consumer pays for `<ostream>` to include an entity.
std::ostream& operator<<(std::ostream& stream, const Session& session);
std::ostream& operator<<(std::ostream& stream, const Window& window);
std::ostream& operator<<(std::ostream& stream, const Pane& pane);
std::ostream& operator<<(std::ostream& stream, const Client& client);

/// The same text as a value, for a caller building a message rather than
/// writing to a stream. `std::format` reaches these through the formatters at
/// the end of this header.
[[nodiscard]] std::string to_string(const Session& session);
[[nodiscard]] std::string to_string(const Window& window);
[[nodiscard]] std::string to_string(const Pane& pane);
[[nodiscard]] std::string to_string(const Client& client);

namespace session {

inline constexpr IdFieldHandle<Session, SessionIdKind> id{
    {Session::field_name(Session::Field::id), [](const Session& row) {
       return detail::EntityFieldAccess::read(row, Session::Field::id);
     }}};
inline constexpr StringFieldHandle<Session> name{
    {Session::field_name(Session::Field::name),
     [](const Session& row) { return row.name(); }}};
inline constexpr BoolFieldHandle<Session> attached{
    {Session::field_name(Session::Field::attached),
     [](const Session& row) { return row.attached(); }}};
inline constexpr StringFieldHandle<Session> path{
    {Session::field_name(Session::Field::path),
     [](const Session& row) { return row.path(); }}};
inline constexpr StringFieldHandle<Session> group{
    {Session::field_name(Session::Field::group),
     [](const Session& row) { return row.group(); }}};
inline constexpr BoolFieldHandle<Session> grouped{
    {Session::field_name(Session::Field::grouped),
     [](const Session& row) { return row.grouped(); }}};
inline constexpr NumberFieldHandle<Session> client_count{
    {Session::field_name(Session::Field::attached),
     [](const Session& row) { return row.client_count(); }}};
inline constexpr NumberFieldHandle<Session> window_count{
    {Session::field_name(Session::Field::windows),
     [](const Session& row) { return row.window_count(); }}};
/// tmux renders a timestamp as epoch seconds, which is what a filter compares
/// and what `-f` would compare on the server. The accessor beside this one
/// answers `sys_seconds` because that is what a caller wants to hold.
inline constexpr NumberFieldHandle<Session> created{
    {Session::field_name(Session::Field::created), [](const Session& row) {
       return static_cast<long long>(row.created().time_since_epoch().count());
     }}};

} // namespace session

namespace window {

inline constexpr IdFieldHandle<Window, WindowIdKind> id{
    {Window::field_name(Window::Field::id), [](const Window& row) {
       return detail::EntityFieldAccess::read(row, Window::Field::id);
     }}};
inline constexpr StringFieldHandle<Window> name{
    {Window::field_name(Window::Field::name),
     [](const Window& row) { return row.name(); }}};
inline constexpr BoolFieldHandle<Window> active{
    {Window::field_name(Window::Field::active),
     [](const Window& row) { return row.active(); }}};
inline constexpr IdFieldHandle<Window, SessionIdKind> session_id{
    {Window::field_name(Window::Field::session_id), [](const Window& row) {
       return detail::EntityFieldAccess::read(row, Window::Field::session_id);
     }}};
inline constexpr StringFieldHandle<Window> session_name{
    {Window::kSessionNameField, [](const Window& row) { return row.session_name(); }}};
inline constexpr StringFieldHandle<Window> layout{
    {Window::field_name(Window::Field::layout),
     [](const Window& row) { return row.layout(); }}};
inline constexpr BoolFieldHandle<Window> zoomed{
    {Window::field_name(Window::Field::zoomed),
     [](const Window& row) { return row.zoomed(); }}};
inline constexpr BoolFieldHandle<Window> bell{
    {Window::field_name(Window::Field::bell),
     [](const Window& row) { return row.bell(); }}};
inline constexpr BoolFieldHandle<Window> activity{
    {Window::field_name(Window::Field::activity),
     [](const Window& row) { return row.activity(); }}};
inline constexpr NumberFieldHandle<Window> index{
    {Window::field_name(Window::Field::index),
     [](const Window& row) { return row.index(); }}};
inline constexpr NumberFieldHandle<Window> pane_count{
    {Window::field_name(Window::Field::panes),
     [](const Window& row) { return row.pane_count(); }}};
inline constexpr NumberFieldHandle<Window> width{
    {Window::field_name(Window::Field::width),
     [](const Window& row) { return row.width(); }}};
inline constexpr NumberFieldHandle<Window> height{
    {Window::field_name(Window::Field::height),
     [](const Window& row) { return row.height(); }}};
inline constexpr NumberFieldHandle<Window> linked_sessions{
    {Window::field_name(Window::Field::linked_sessions),
     [](const Window& row) { return row.linked_sessions(); }}};

} // namespace window

namespace pane {

inline constexpr IdFieldHandle<Pane, PaneIdKind> id{
    {Pane::field_name(Pane::Field::id), [](const Pane& row) {
       return detail::EntityFieldAccess::read(row, Pane::Field::id);
     }}};
inline constexpr StringFieldHandle<Pane> command{
    {Pane::field_name(Pane::Field::command),
     [](const Pane& row) { return row.command(); }}};
inline constexpr BoolFieldHandle<Pane> active{
    {Pane::field_name(Pane::Field::active),
     [](const Pane& row) { return row.active(); }}};
inline constexpr IdFieldHandle<Pane, WindowIdKind> window_id{
    {Pane::field_name(Pane::Field::window_id), [](const Pane& row) {
       return detail::EntityFieldAccess::read(row, Pane::Field::window_id);
     }}};
inline constexpr IdFieldHandle<Pane, SessionIdKind> session_id{
    {Pane::field_name(Pane::Field::session_id), [](const Pane& row) {
       return detail::EntityFieldAccess::read(row, Pane::Field::session_id);
     }}};
inline constexpr StringFieldHandle<Pane> session_name{
    {Pane::kSessionNameField, [](const Pane& row) { return row.session_name(); }}};
inline constexpr StringFieldHandle<Pane> title{
    {Pane::field_name(Pane::Field::title),
     [](const Pane& row) { return row.title(); }}};
inline constexpr StringFieldHandle<Pane> tty{
    {Pane::field_name(Pane::Field::tty), [](const Pane& row) { return row.tty(); }}};
inline constexpr StringFieldHandle<Pane> path{
    {Pane::field_name(Pane::Field::path), [](const Pane& row) { return row.path(); }}};
inline constexpr BoolFieldHandle<Pane> dead{
    {Pane::field_name(Pane::Field::dead), [](const Pane& row) { return row.dead(); }}};
inline constexpr BoolFieldHandle<Pane> in_mode{
    {Pane::field_name(Pane::Field::in_mode),
     [](const Pane& row) { return row.in_mode(); }}};
inline constexpr NumberFieldHandle<Pane> index{
    {Pane::field_name(Pane::Field::index),
     [](const Pane& row) { return row.index(); }}};
inline constexpr NumberFieldHandle<Pane> pid{
    {Pane::field_name(Pane::Field::pid), [](const Pane& row) { return row.pid(); }}};
inline constexpr NumberFieldHandle<Pane> width{
    {Pane::field_name(Pane::Field::width),
     [](const Pane& row) { return row.width(); }}};
inline constexpr NumberFieldHandle<Pane> height{
    {Pane::field_name(Pane::Field::height),
     [](const Pane& row) { return row.height(); }}};
inline constexpr BoolFieldHandle<Pane> at_top{
    {Pane::field_name(Pane::Field::at_top),
     [](const Pane& row) { return row.at_top(); }}};
inline constexpr BoolFieldHandle<Pane> at_bottom{
    {Pane::field_name(Pane::Field::at_bottom),
     [](const Pane& row) { return row.at_bottom(); }}};
inline constexpr BoolFieldHandle<Pane> at_left{
    {Pane::field_name(Pane::Field::at_left),
     [](const Pane& row) { return row.at_left(); }}};
inline constexpr BoolFieldHandle<Pane> at_right{
    {Pane::field_name(Pane::Field::at_right),
     [](const Pane& row) { return row.at_right(); }}};
inline constexpr BoolFieldHandle<Pane> piping{
    {Pane::field_name(Pane::Field::piping),
     [](const Pane& row) { return row.piping(); }}};
inline constexpr NumberFieldHandle<Pane> left{
    {Pane::field_name(Pane::Field::left), [](const Pane& row) { return row.left(); }}};
inline constexpr NumberFieldHandle<Pane> top{
    {Pane::field_name(Pane::Field::top), [](const Pane& row) { return row.top(); }}};
/// A pane that has not exited reads -1, which tmux cannot report: the field is
/// `WEXITSTATUS` and so is 0 through 255, or empty. That makes
/// `pane::exit_status == 0` exactly the panes that exited cleanly and
/// `pane::exit_status >= 0` exactly the ones that exited at all, rather than
/// folding "still running" into status zero.
inline constexpr NumberFieldHandle<Pane> exit_status{
    {Pane::field_name(Pane::Field::exit_status), [](const Pane& row) {
       return static_cast<long long>(row.exit_status().value_or(-1));
     }}};

} // namespace pane

namespace client {

inline constexpr StringFieldHandle<Client> name{
    {Client::field_name(Client::Field::name),
     [](const Client& row) { return row.name(); }}};
inline constexpr StringFieldHandle<Client> session_name{
    {Client::field_name(Client::Field::session_name),
     [](const Client& row) { return row.session_name(); }}};
inline constexpr BoolFieldHandle<Client> read_only{
    {Client::field_name(Client::Field::read_only),
     [](const Client& row) { return row.read_only(); }}};
inline constexpr StringFieldHandle<Client> tty{
    {Client::field_name(Client::Field::tty),
     [](const Client& row) { return row.tty(); }}};
inline constexpr StringFieldHandle<Client> terminal{
    {Client::field_name(Client::Field::terminal),
     [](const Client& row) { return row.terminal(); }}};
inline constexpr BoolFieldHandle<Client> control_mode{
    {Client::field_name(Client::Field::control_mode),
     [](const Client& row) { return row.control_mode(); }}};
inline constexpr NumberFieldHandle<Client> width{
    {Client::field_name(Client::Field::width),
     [](const Client& row) { return row.width(); }}};
inline constexpr NumberFieldHandle<Client> height{
    {Client::field_name(Client::Field::height),
     [](const Client& row) { return row.height(); }}};
inline constexpr NumberFieldHandle<Client> created{
    {Client::field_name(Client::Field::created), [](const Client& row) {
       return static_cast<long long>(row.created().time_since_epoch().count());
     }}};
inline constexpr NumberFieldHandle<Client> last_activity{
    {Client::field_name(Client::Field::last_activity), [](const Client& row) {
       return static_cast<long long>(row.last_activity().time_since_epoch().count());
     }}};
inline constexpr NumberFieldHandle<Client> pid{
    {Client::field_name(Client::Field::pid),
     [](const Client& row) { return row.pid(); }}};
inline constexpr IdFieldHandle<Client, PaneIdKind> active_pane_id{
    {Client::field_name(Client::Field::active_pane_id), [](const Client& row) {
       return detail::EntityFieldAccess::read(row, Client::Field::active_pane_id);
     }}};
inline constexpr StringFieldHandle<Client> flags{
    {Client::field_name(Client::Field::flags),
     [](const Client& row) { return row.flags(); }}};
inline constexpr IdFieldHandle<Client, WindowIdKind> window_id{
    {Client::field_name(Client::Field::window_id), [](const Client& row) {
       return detail::EntityFieldAccess::read(row, Client::Field::window_id);
     }}};

} // namespace client

// `Server::commands()` and `Server::buffers()` list like anything else, so
// they filter like anything else. Without these two namespaces `matching(...)`
// reached four of the six types the server can list, and the two it could not
// reach were the two whose listings a caller is most likely to search: which
// commands this tmux understands, and which buffer holds what.
namespace command {

inline constexpr StringFieldHandle<Command> name{
    {Command::field_name(Command::Field::name),
     [](const Command& row) { return row.name(); }}};
inline constexpr StringFieldHandle<Command> alias{
    {Command::field_name(Command::Field::alias),
     [](const Command& row) { return row.alias(); }}};
inline constexpr StringFieldHandle<Command> usage{
    {Command::field_name(Command::Field::usage),
     [](const Command& row) { return row.usage(); }}};

} // namespace command

namespace buffer {

inline constexpr StringFieldHandle<Buffer> name{
    {Buffer::field_name(Buffer::Field::name),
     [](const Buffer& row) { return row.name(); }}};
inline constexpr NumberFieldHandle<Buffer> size{
    {Buffer::field_name(Buffer::Field::size),
     [](const Buffer& row) { return row.size(); }}};
inline constexpr StringFieldHandle<Buffer> sample{
    {Buffer::field_name(Buffer::Field::sample),
     [](const Buffer& row) { return row.sample(); }}};
/// Epoch seconds, as tmux renders it and as `-f` would compare it; the accessor
/// beside this one answers `sys_seconds` because that is what a caller holds.
inline constexpr NumberFieldHandle<Buffer> created{
    {Buffer::field_name(Buffer::Field::created), [](const Buffer& row) {
       return static_cast<long long>(row.created().time_since_epoch().count());
     }}};

} // namespace buffer

LIBTMUX_NAMESPACE_END

/// Hashing an entity id hashes its text, keeping lookup consistent with equality.
template <typename Kind> struct std::hash<libtmux::EntityId<Kind>> {
  [[nodiscard]] std::size_t
  operator()(const libtmux::EntityId<Kind>& value) const noexcept {
    return std::hash<std::string_view>{}(value.value());
  }
};

/// Hashing an entity uses exactly what its equality compares, so values from
/// separate listings key an unordered container consistently.
template <> struct std::hash<libtmux::Session> {
  [[nodiscard]] std::size_t operator()(const libtmux::Session& value) const noexcept;
};
/// Hashing a window, on the same terms as its equality.
template <> struct std::hash<libtmux::Window> {
  [[nodiscard]] std::size_t operator()(const libtmux::Window& value) const noexcept;
};
/// Hashing a pane, on the same terms as its equality.
template <> struct std::hash<libtmux::Pane> {
  [[nodiscard]] std::size_t operator()(const libtmux::Pane& value) const noexcept;
};
/// Hashing a client, on the same terms as its equality.
template <> struct std::hash<libtmux::Client> {
  [[nodiscard]] std::size_t operator()(const libtmux::Client& value) const noexcept;
};

/// An entity formats as it prints.
///
/// Inheriting the string formatter keeps fill, alignment and width working, so
/// `{:>24}` pads a pane exactly as it pads its text. `__cpp_lib_format` is
/// deliberately not tested: libc++ 18 leaves it undefined while `std::format`
/// works, so guarding on it would drop these from the clang lane and keep them
/// on the GCC one.
template <typename Kind>
struct std::formatter<libtmux::EntityId<Kind>> : std::formatter<std::string_view> {
  template <typename Context>
  auto format(const libtmux::EntityId<Kind>& value, Context& context) const {
    return std::formatter<std::string_view>::format(value.value(), context);
  }
};
template <> struct std::formatter<libtmux::Session> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Session& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};
template <> struct std::formatter<libtmux::Window> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Window& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};
template <> struct std::formatter<libtmux::Pane> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Pane& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};
template <> struct std::formatter<libtmux::Client> : std::formatter<std::string> {
  template <typename Context>
  auto format(const libtmux::Client& value, Context& context) const {
    return std::formatter<std::string>::format(libtmux::to_string(value), context);
  }
};
