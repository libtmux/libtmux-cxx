#pragma once

// A program run in a pane this library made for it.
//
// `Server::run_program` starts one from an argument vector, and the `Program`
// it returns keeps how it ended, signals it, captures its screen and removes
// its pane. Neither `Server::run` nor a pane's shell command line owns one.

#include "libtmux/abi.hpp"
#include "libtmux/cancellation.hpp"
#include "libtmux/command.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/expected.hpp"
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

class Server;

/// What `Server::run_program()` starts, and where. A string in it that holds a
/// NUL byte is refused.
///
/// versionadded: 0.3.0
struct ProgramOptions {
  /// The executable, then its arguments. Required and non-empty.
  ///
  /// Every element reaches the program as one argument, byte for byte: no
  /// shell reads a space, a `$`, a quote or a `;` in it, and an empty element
  /// stays an empty argument. tmux finds the executable on `PATH` the way
  /// `execvp` does.
  ///
  /// tmux hands a lone word to the user's shell as a command line, so a
  /// program with no arguments is started through `nice -n 0`, which tmux has
  /// to find on `PATH` too. It replaces itself with the program, at the same
  /// priority and with the same environment.
  std::vector<std::string> argv{};
  /// Where the program starts. Absent starts it in the working directory of
  /// the tmux client that asked, which is the calling process's by default.
  std::optional<std::string> start_directory{};
  /// Variables the program starts with, on top of what tmux passes down.
  ///
  /// Pairs rather than `NAME=value` strings: tmux takes a `-e` without an `=`
  /// without complaint and creates nothing, so the pair is joined here and a
  /// name carrying an `=` is refused where the command is built.
  ///
  /// An empty value sets the variable to empty. It does not remove it. tmux
  /// replaces `PATH` with that of an unattached client that asks, which the
  /// default transport is, so a `PATH` listed here is not one to rely on. Pass
  /// an absolute path to the executable, or run it through `/usr/bin/env
  /// PATH=...` when it needs a different `PATH`.
  ///
  /// Not a place for a secret. Each pair is an argument of the `tmux` process
  /// that starts the program, which other users can list while it runs, and
  /// tmux keeps it in the server's message log, which `show-messages` prints to
  /// any client. It is in the program's own environment too. tmux keeps it out
  /// of `#{pane_start_command}` and `show-environment`, and a failure's
  /// diagnostic from this library leaves the value out.
  std::vector<std::pair<std::string, std::string>> environment{};
  /// The size of the terminal the program sees. A side left absent takes
  /// tmux's `default-size` option, 80x24 unless the server was told otherwise.
  std::optional<long long> width{};
  std::optional<long long> height{};
};

/// How a program stands.
///
/// versionadded: 0.3.0
enum class ProgramState : std::uint8_t {
  /// Still running, or ended without tmux having collected how yet.
  running,
  /// Ended by returning an exit status.
  exited,
  /// Ended by a signal.
  signalled,
};

[[nodiscard]] constexpr std::string_view to_string(ProgramState state) noexcept {
  switch (state) {
  case ProgramState::running:
    return "running";
  case ProgramState::exited:
    return "exited";
  case ProgramState::signalled:
    return "signalled";
  }
  return "unknown";
}

/// How a program stood when tmux was asked.
///
/// tmux starts a program it cannot find and then reports it as one that
/// exited: with status 1 from its own failed `exec`, or status 127 and a line
/// from `nice` for a program with no arguments. Neither is told apart from a
/// program that returned that status itself.
///
/// versionadded: 0.3.0
struct ProgramStatus {
  ProgramState state{ProgramState::running};
  /// What the program returned. Present exactly when `state` is `exited`.
  std::optional<int> exit_status{};
  /// The number of the signal that ended the program.
  ///
  /// tmux reports the number on Linux and the name on a platform that keeps a
  /// table of them, such as macOS and the BSDs. That is read from tmux's
  /// source: the names have been checked on Linux only, by rewriting tmux's
  /// answer, and not on a platform that prints them. A name is turned back into a
  /// number only for the signals every POSIX platform numbers alike: `HUP`,
  /// `INT`, `QUIT`, `ILL`, `TRAP`, `ABRT`, `FPE`, `KILL`, `SEGV`, `PIPE`,
  /// `ALRM` and `TERM`. For any other name this is absent and `signal_name`
  /// holds what tmux said.
  std::optional<int> signal{};
  /// The signal's name in capitals without `SIG`, such as `TERM`. Empty for a
  /// number outside the list above, which names a different signal on
  /// different platforms.
  std::string signal_name{};

  [[nodiscard]] bool running() const noexcept { return state == ProgramState::running; }
  [[nodiscard]] bool exited() const noexcept { return state == ProgramState::exited; }
  [[nodiscard]] bool signalled() const noexcept {
    return state == ProgramState::signalled;
  }
  /// Whether the program has ended, either way.
  [[nodiscard]] bool ended() const noexcept { return state != ProgramState::running; }

  friend bool operator==(const ProgramStatus&, const ProgramStatus&) = default;
};

/// How long `Program::wait()` watches, and how often it looks.
///
/// versionadded: 0.3.0
struct ProgramWaitOptions {
  /// Absent waits until the program ends or the wait is cancelled. The
  /// deadline is checked between reads, so one read of a tmux that has stopped
  /// answering can outlast it by the server's command timeout.
  std::optional<std::chrono::milliseconds> timeout{};
  /// Delay between reads. Anything under a millisecond is read as one. A
  /// cancellation is noticed between reads as well, so within this delay
  /// unless a read is under way, and a read of a tmux that has stopped
  /// answering lasts up to the server's command timeout.
  std::chrono::milliseconds poll_interval{50};
  /// Ends the wait with `FailureKind::cancelled`. The program keeps running.
  CancellationToken cancel{};
};

/// Which signal `Program::terminate()` sends.
///
/// versionadded: 0.3.0
enum class ProgramSignal : std::uint8_t {
  /// `SIGTERM`, which a program may catch to shut down in order.
  terminate,
  /// `SIGKILL`, which it cannot catch.
  kill,
};

/// A running program and the pane made for it.
///
/// Move-only, because it owns the pane: `close()` removes it, and so does the
/// destructor. Removing the pane hangs up the program's terminal and sends no
/// other signal, so a program that ignores or handles `SIGHUP` outlives its
/// pane. `terminate(ProgramSignal::kill)` and then `wait()` end one first.
///
/// The pane is the only one in a detached session `Server::run_program` created.
/// tmux removes a session with its last pane, so that session goes when the
/// program is closed, unless another client or a user's hook has put a pane or a
/// window in it. A session of somebody else's goes the same way if the program's
/// pane is all it holds by then, after a `swap-pane` or a `link-window`, or
/// because the two are grouped. No other session is touched.
///
/// Reading does not end anything. `status()`, `wait()` and `capture()` only
/// observe, and a wait that times out or is cancelled leaves the program
/// running. `pane()` reaches the pane for input: `send_text`, `send_key` and
/// `wait_for_text` work on it as on any other.
///
/// The pane stands for the program only until somebody respawns it. From then
/// on `status()`, `wait()`, `capture()` and `terminate()` fail with
/// `FailureKind::missing` and leave the other process alone. The process id and
/// the command line of the pane tell the two apart. The pane keeps those of the
/// program in its `@libtmux-program` option, behind a random name that no other
/// start has.
///
/// tmux 3.8 and newer print no process id once the pane's terminal is closed,
/// because the process ended or closed it. Two cases are not told apart there:
///
/// - A respawn with the same command line, or with none, which repeats it. Once
///   that process has ended or closed its terminal it is read as this program,
///   unless a call had already found the pane respawned. That is remembered.
/// - On 3.8 itself, a pane emptied with `respawn-pane -E`. It reports the
///   program's end, by `SIGHUP`, or reads as running if the program had already
///   ended. Its screen can hold somebody else's text. From 3.8a it is told
///   apart, as a respawn is.
///
/// `close()` goes by the same signs: it leaves a pane that somebody respawned or
/// emptied, and removes it in these two cases.
///
/// tmux keeps the pane after the program ends so that its status and its last
/// screen can still be read. The exit status and signal are exact. The end of
/// the output is not always on that screen, as `capture()` says.
///
/// The const members may be called from several threads at once, so one thread
/// can `wait()` while another calls `terminate()` or reads the screen.
/// `close()`, a move and the destructor change the owner, so no other thread
/// may be using it then: cancel a wait and let it return first.
///
/// versionadded: 0.3.0
class Program final {
public:
  Program(const Program&) = delete;
  Program& operator=(const Program&) = delete;
  Program(Program&& other) noexcept;
  /// Closes the program this one owned before taking over the one `other` owns.
  Program& operator=(Program&& other) noexcept;
  /// Calls `close()` and drops its result. A caller that needs to know whether
  /// the pane went calls `close()` itself first.
  ~Program() noexcept;

  /// Whether this still owns its pane: false once closed or moved from.
  [[nodiscard]] bool open() const noexcept { return open_; }

  /// The pane as it stood when the program started. Its `pid()` is the
  /// program's process id on the server's machine.
  [[nodiscard]] Pane pane() const { return pane_; }

  /// Ask tmux how the program stands. A pane that has gone, a pane that runs a
  /// process other than the one started here, or a server that has gone, is a
  /// failure rather than a status. A program that has ended is reported as ended
  /// while a process it left behind still holds its terminal.
  ///
  /// tmux gives up on an answer that takes it more than 100 ms. It is asked up
  /// to three times, and then this fails with `FailureKind::timeout`.
  [[nodiscard]] expected<ProgramStatus, CommandFailure> status() const;

  /// Watch until the program ends, and report how.
  ///
  /// A program that ended before the first read is still reported, because
  /// tmux keeps its pane. A wait whose deadline passes returns the last status
  /// it read, whose state is `running`. That is a value and no failure, so a
  /// caller with a deadline checks `ended()` on what comes back. An answer tmux
  /// gave up on does not end the wait before its deadline.
  ///
  /// A process the program left on its terminal does not hold up the wait for
  /// longer than half a second, in which tmux reads what the program wrote last.
  ///
  /// If a user pipes the pane with `pipe-pane`, the wait goes on until that
  /// command has all of the output, because closing the program cuts off the
  /// rest. It ends at the deadline, or after 30 seconds without one.
  ///
  /// Once the wait has read how the program ended it reports that, also if the
  /// pane goes, somebody respawns it or tmux stops answering before the output
  /// is complete.
  [[nodiscard]] expected<ProgramStatus, CommandFailure>
  wait(const ProgramWaitOptions& options = {}) const;

  /// The program's screen, as `Pane::capture` reads it: the visible rows unless
  /// `options` asks for scrollback, and at most `options.output_limit` bytes,
  /// or the server's limit when that is absent. A screen that does not fit is a
  /// failure rather than a shortened answer. Works after the program has
  /// ended, until the pane is closed. A pane that has gone or runs a process
  /// other than the one started here fails with `FailureKind::missing`, as it
  /// does for `status()`. A user's `after-capture-pane` hook runs: what it
  /// prints follows the screen, and one that fails makes this fail, as it does
  /// `Pane::capture`.
  ///
  /// The text is the screen tmux holds, as UTF-8: a wide or combining character
  /// comes back as the program wrote it, and a byte that is not valid UTF-8
  /// comes back as U+FFFD.
  ///
  /// The end of a program's output can be missing when the program exits right
  /// after writing it. tmux closes the pane's terminal when it collects the
  /// program and sees nothing pending there
  /// ([window.c](https://github.com/tmux/tmux/blob/3.7/window.c#L372-L384)), so
  /// output still on its way at that moment is lost. A caller that needs the end
  /// of the output has the program stay until it is read.
  ///
  /// tmux also deletes rows below the cursor when the window gets lower
  /// ([screen.c](https://github.com/tmux/tmux/blob/3.7/screen.c#L424-L433)), which
  /// a client that attaches can cause. Nothing here says that rows are missing.
  [[nodiscard]] expected<std::string, CommandFailure>
  capture(CaptureOptions options = {}) const;

  /// Send the program a signal, on the machine the server is on.
  ///
  /// Success means that `kill` sent it, or that the program had already ended
  /// and there was nothing to send. The program may still be running: `wait()`
  /// says when it has ended, and how. Only the process tmux started is
  /// signalled, not what it started in turn.
  ///
  /// A signal that was not sent is a failure. It is `FailureKind::refused` when
  /// `kill` failed, as it does for a program running as another user, and
  /// `FailureKind::missing` when the pane has gone or holds something else, or
  /// when this `Program` was closed or moved from.
  ///
  /// tmux 3.8 and newer print no process id for a program that closed its
  /// terminal. The one it started with is signalled then, if `ps` shows it as a
  /// child of the tmux server. In the rare case tmux's 100 ms format timer
  /// expires while expanding `if-shell`'s inner job string, this call can
  /// return success without signalling.
  [[nodiscard]] expected<void, CommandFailure>
  terminate(ProgramSignal signal = ProgramSignal::terminate) const;

  /// Remove the pane, and with it the session made for the program. The
  /// program is hung up, not waited for, and may still be running afterwards.
  ///
  /// A pane that somebody respawned or emptied holds nothing of this program's.
  /// It stays, with what runs in it, and this succeeds and gives it up. tmux
  /// compares and removes in one step.
  ///
  /// A window that holds only this pane is removed as a window. A user's
  /// `after-kill-pane` hook runs only if somebody put another pane in it.
  ///
  /// A pane that is already gone counts as closed, and so does one whose tmux
  /// server has ended or been replaced. A socket somebody removed does not say
  /// that its server ended, so it is a failure. On a failure this still owns the
  /// pane, and the call can be made again. Calling it on a closed `Program` does
  /// nothing.
  [[nodiscard]] expected<void, CommandFailure> close();

private:
  friend class Server;

  struct Origin;

  Program(Pane pane, std::shared_ptr<const Origin> origin) noexcept;

  Pane pane_;
  std::shared_ptr<const Origin> origin_;
  bool open_{true};
};

LIBTMUX_NAMESPACE_END
