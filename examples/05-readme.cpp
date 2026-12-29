// Every C++ example in the top-level README, compiled and run.
//
// A README is the most-read file in a repository and the least-tested, so the
// snippets in it live here instead: each `#region` below is quoted verbatim by
// README.md, and `scripts/docs/check_readme.py` fails the build if the two ever
// disagree. A code sample that no longer compiles is a bug that greets every
// new reader, and this is the cheapest way to never ship one.
//
// It runs against a tmux server of its own, like every other example here.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include <libtmux/libtmux.hpp>
#include <libtmux/testing/scoped_server.hpp>

#include "scratch_server.hpp"

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view{argv[1]} == "--editor-stand-in") {
    std::this_thread::sleep_for(std::chrono::seconds{300});
    return 0;
  }

  const example::ScratchServer scratch = example::ScratchServer::open();
  const libtmux::Server& server = scratch.get();

  // #region connect
  // Given: const libtmux::Server& server
  const auto sessions = server.sessions();
  if (!sessions.has_value()) {
    std::cerr << std::format("{}\n", sessions.error());
    return 1;
  }

  for (const libtmux::Session& session : *sessions) {
    std::cout << std::format("{} has {} window(s)\n", session.name(),
                             session.window_count());
  }
  // #endregion connect

  const libtmux::Session& session = sessions->at(0);

  // #region build
  // Given: const libtmux::Session& session
  // Build an arrangement without composing a single tmux argument.
  {
    const auto editor = session.new_window({.name = "editor"});
    if (!editor.has_value()) {
      std::cerr << std::format("{}\n", editor.error());
      return 1;
    }

    const auto logs = editor->split({.horizontal = true, .percentage = 30});
    if (!logs.has_value()) {
      std::cerr << std::format("{}\n", logs.error());
      return 1;
    }

    // A window and a pane are sized by separate calls.
    if (const auto sized = editor->resize(120, 40); !sized.has_value()) {
      std::cerr << std::format("{}\n", sized.error());
      return 1;
    }
    if (const auto widened = logs->set_width(40); !widened.has_value()) {
      std::cerr << std::format("{}\n", widened.error());
      return 1;
    }

    // Text and Enter in one invocation, which is what running a command in a
    // pane means. `send_text` and `send_key` stay available for the times the
    // two halves are separate acts.
    if (const auto sent = logs->send_line("journalctl -f"); !sent.has_value()) {
      std::cerr << std::format("{}\n", sent.error());
      return 1;
    }
  }
  // #endregion build

  // Read what tmux did, so a resize that stops working fails this program.
  {
    const auto windows = session.windows();
    if (!windows.has_value()) {
      std::cerr << std::format("{}\n", windows.error());
      return 1;
    }
    bool resized = false;
    for (const libtmux::Window& window : *windows) {
      if (window.name() != "editor") {
        continue;
      }
      const auto panes = window.panes();
      resized = panes.has_value() && panes->size() == 2 && window.width() == 120 &&
                window.height() == 40 && panes->at(1).width() == 40;
    }
    if (!resized) {
      std::cerr << "the editor window was not resized\n";
      return 1;
    }
  }

  // tmux needs to see nvim. A renamed multicall sleep, such as uutils,
  // dispatches on that name and exits before the filter can match it.
#if defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::vector<char> path(size);
  if (_NSGetExecutablePath(path.data(), &size) != 0) {
    std::cerr << "cannot locate the example executable\n";
    return 1;
  }
  const auto executable = path.data();
#elif defined(__linux__)
  const auto executable = "/proc/self/exe";
#else
  const auto executable = argv[0];
#endif
  const auto editor_directory = scratch.socket_path().parent_path();
  std::error_code editor_error;
  std::filesystem::copy_file(executable, editor_directory / "nvim", editor_error);
  if (editor_error) {
    std::cerr << std::format("cannot copy the editor stand-in: {}\n",
                             editor_error.message());
    return 1;
  }
  const auto editing_window = session.new_window({
      .name = "editing",
      .start_directory = editor_directory.string(),
      .shell_command = "exec ./nvim --editor-stand-in",
  });
  if (!editing_window.has_value()) {
    std::cerr << std::format("{}\n", editing_window.error());
    return 1;
  }

  const auto settled_by = std::chrono::steady_clock::now() + std::chrono::seconds{5};
  while (std::chrono::steady_clock::now() < settled_by) {
    const auto panes = editing_window->panes();
    if (panes.has_value() && !panes->empty() &&
        panes->at(0).command().ends_with("nvim")) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }

  // #region intro
  // Given: const libtmux::Server& server
  {
    const auto panes = server.panes();
    if (!panes.has_value()) {
      std::cerr << std::format("{}\n", panes.error());
      return 1;
    }

    // Find the active pane running an editor, and press Escape in it.
    auto editing =
        *panes | libtmux::matching(libtmux::pane::command.ends_with("nvim") &&
                                   libtmux::pane::active);

    const auto* pane = libtmux::first(editing);
    if (pane == nullptr) {
      std::cerr << "no active editor pane matched\n";
      return 1;
    }
    if (const auto sent = pane->send_key("Escape"); !sent.has_value()) {
      std::cerr << std::format("{}\n", sent.error());
      return 1;
    }
    std::cout << std::format("sent Escape to {}\n", pane->id());
  }
  // #endregion intro

  // #region owned
  // Given: const libtmux::Server& server
  std::optional<libtmux::Pane> selected;
  {
    const auto panes = server.panes();
    if (!panes.has_value()) {
      std::cerr << std::format("{}\n", panes.error());
      return 1;
    }
    selected = libtmux::first_owned(*panes | libtmux::matching(libtmux::pane::active));
  }

  if (!selected.has_value()) {
    std::cerr << "no active pane matched\n";
    return 1;
  }
  std::cout << std::format("kept pane {}\n", selected->id());
  // #endregion owned

  // #region query
  // Given: const libtmux::Server& server
  // A filter is built from typed fields. Filters compose with `&&`, `||` and
  // `!`, and applying one gives a standard range.
  {
    const auto panes = server.panes();
    if (!panes.has_value()) {
      std::cerr << std::format("{}\n", panes.error());
      return 1;
    }
    const auto interesting =
        (libtmux::pane::command == "bash" || libtmux::pane::command == "zsh") &&
        !libtmux::pane::dead;

    for (const libtmux::Pane& shell : *panes | libtmux::matching(interesting)) {
      std::cout << std::format("{} is a live shell, {} columns wide\n", shell.id(),
                               shell.width());
    }

    // An expression owns what it compares against, so this one still works
    // after the string it was built from has gone out of scope.
    const auto by_name = [] {
      const std::string wanted = std::string{"edi"} + "tor";
      return libtmux::window::name == wanted;
    }();

    const auto windows = server.windows();
    if (windows.has_value()) {
      auto matching_windows = *windows | libtmux::matching(by_name);
      const auto found = std::ranges::distance(matching_windows);
      std::cout << std::format("{} window(s) called editor\n", found);
    }
  }
  // #endregion query

  // #region project
  // Given: const libtmux::Server& server
  // A handle reads a row, so the name that filters also projects, and a flag
  // handle is a predicate on its own. The standard algorithms take them as
  // they are, with no lambda naming the accessor a second time.
  const auto windows = server.windows();
  if (windows.has_value() && !windows->empty()) {
    std::vector<libtmux::Window> ordered = *windows;
    std::ranges::sort(ordered, {}, libtmux::window::index);

    const auto active = std::ranges::count_if(ordered, libtmux::window::active);
    const libtmux::Window widest =
        std::ranges::max(ordered, {}, libtmux::window::width);
    const auto count = ordered.size();
    const auto summary =
        std::format("{} of {} active, widest {}\n", active, count, widest);
    std::cout << summary;
  }
  // #endregion project

  // #region cardinality
  // Given: const libtmux::Server& server
  // `exactly_one` replaces a `.size() == 1` check, and says why it failed.
  const auto panes = server.panes();
  if (!panes.has_value()) {
    std::cerr << std::format("{}\n", panes.error());
    return 1;
  }
  if (panes->empty()) {
    std::cerr << "no panes to read\n";
    return 1;
  }
  auto addressed = *panes | libtmux::matching(libtmux::pane::id == panes->at(0).id());

  if (const auto one = libtmux::exactly_one(addressed); one.has_value()) {
    std::cout << std::format("exactly one: {}\n", one->get());
  }

  // And when it is not one, the answer says which way it went wrong.
  const auto missing = libtmux::pane::command == "no-such-command";
  auto absent = *panes | libtmux::matching(missing);

  if (const auto none = libtmux::exactly_one(absent); !none.has_value()) {
    std::cout << std::format("not one: {}\n", libtmux::to_string(none.error()));
  }
  // #endregion cardinality

  // The panes shown below all read one already-listed pane, so each shows
  // only what it does with it rather than how it was found.
  const libtmux::Pane& pane = panes->at(0);

  // #region capture
  // Given: const libtmux::Pane& pane
  const auto visible = pane.capture();
  if (!visible.has_value()) {
    std::cerr << std::format("{}\n", visible.error());
    return 1;
  }
  const auto lines = libtmux::capture_lines(*visible);
  if (!lines.empty()) {
    std::cout << std::format("first line: {}\n", lines.front());
  }

  const auto history = pane.capture({.whole_history = true});
  if (!history.has_value()) {
    std::cerr << std::format("{}\n", history.error());
    return 1;
  }
  std::cout << std::format("{} bytes including scrollback\n", history->size());
  // #endregion capture

  // #region traverse
  // Given: const libtmux::Pane& pane
  // Every entity knows the server it came from, so it can reach its children
  // and its parents without a target string.
  const auto window = pane.window();
  const auto owner = pane.session();
  if (window.has_value() && owner.has_value()) {
    std::cout << std::format("{} is in {}, in {}\n", pane, *window, *owner);
  }
  // #endregion traverse

  // #region snapshot
  // Given: const libtmux::Session& session
  // An entity holds the row its listing returned. Ask again to read the
  // present.
  const auto editor = session.new_window({.name = "editor"});
  if (!editor.has_value()) {
    std::cerr << std::format("{}\n", editor.error());
    return 1;
  }
  if (const auto renamed = editor->rename("renamed"); !renamed.has_value()) {
    std::cerr << std::format("{}\n", renamed.error());
    return 1;
  }

  std::cout << std::format("held: {}\n", editor->name()); // still "editor"

  const auto now = editor->refresh();
  if (now.has_value()) {
    std::cout << std::format("now: {}\n", now->name()); // "renamed"
  }
  // #endregion snapshot

  // #region errors
  // Given: const libtmux::Server& server
  // Failures are values with a kind, so a caller can tell "you asked wrongly"
  // from "tmux said no" from "tmux never answered".
  const auto gone = server.run({"kill-session", "-t", "=no-such-session"});
  if (!gone.has_value()) {
    switch (gone.error().kind) {
    case libtmux::FailureKind::validation:
      std::cout << "the request was malformed before it was sent\n";
      break;
    case libtmux::FailureKind::unsupported:
      std::cout << "this backend cannot provide the operation safely\n";
      break;
    case libtmux::FailureKind::refused:
      std::cout << std::format("tmux refused it: {}\n", gone.error().diagnostic);
      break;
    case libtmux::FailureKind::timeout:
      std::cout << "tmux did not answer in time\n";
      break;
    default:
      std::cout << std::format("{}\n", gone.error());
      break;
    }
  }
  // #endregion errors

  // #region compose
  // Given: const libtmux::Server& server; const libtmux::Session& session
  const auto columns =
      server.session(session.name())
          .and_then([](const libtmux::Session& s) { return s.active_pane(); })
          .transform([](const libtmux::Pane& p) { return p.width(); });
  std::cout << std::format("the active pane is {} columns wide\n",
                           columns.value_or(-1));
  // #endregion compose

  // A pane running `sh`, whose prompt does not vary with the login shell.
  const auto shell_window =
      session.new_window({.name = "shell", .shell_command = "exec sh"});
  if (!shell_window.has_value()) {
    std::cerr << std::format("{}\n", shell_window.error());
    return 1;
  }
  const auto shell_panes = shell_window->panes();
  if (!shell_panes.has_value() || shell_panes->empty()) {
    std::cerr << "the shell window has no pane\n";
    return 1;
  }
  const libtmux::Pane& shell = shell_panes->at(0);

  // #region wait
  // Given: const libtmux::Pane& shell
  // Type a command, then wait for what it prints. The terminal echoes the typed
  // line too, so wait for text the answer has and the typed line lacks.
  const auto answered =
      shell.send_line("echo \"6 x 7 = $((6 * 7))\"").and_then([&shell] {
        return shell.wait_for_text("6 x 7 = 42", {.timeout = std::chrono::seconds{5}});
      });
  if (!answered.has_value()) {
    std::cerr << std::format("{}\n", answered.error());
    return 1;
  }
  if (!answered->matched()) {
    const std::string_view detail =
        answered->reason.has_value() && !answered->reason->empty()
            ? std::string_view{*answered->reason}
            : libtmux::to_string(answered->outcome);
    std::cerr << std::format("wait ended without a match: {}\n", detail);
    return 1;
  }
  std::cout << "the pane answered 6 x 7 = 42\n";
  // #endregion wait

  // Control mode needs tmux 3.7: earlier servers can crash when a client
  // attaches and leaves early, so the library refuses to attach to them.
  if (const auto running = server.tmux_version();
      running.has_value() && *running >= libtmux::Version{.major = 3, .minor = 7}) {
    // #region watch
    // Given: const libtmux::Server& server; const libtmux::Session& session
    // Hold one control connection open, then let tmux say what changed.
    auto connected = server.control(session.id());
    if (!connected.has_value()) {
      std::cerr << std::format("{}\n", connected.error().message);
      return 1;
    }
    auto connection = *std::move(connected);

    const auto watched = session.new_window({.name = "watched"});
    if (!watched.has_value()) {
      std::cerr << std::format("{}\n", watched.error());
      return 1;
    }

    std::string added;
    const auto wait = std::chrono::seconds{10};
    const auto deadline = std::chrono::steady_clock::now() + wait;
    for (const auto& event : connection.events(deadline)) {
      if (event.kind == libtmux::NotificationKind::window_add &&
          watched->id() == event.window) {
        added = std::string{event.window};
        break;
      }
    }
    if (added.empty()) {
      std::cerr << "tmux never reported the new window\n";
      return 1;
    }
    std::cout << std::format("window added: {}\n", added);
    // #endregion watch

    // #region over_control
    // Given: const libtmux::Server& server; const libtmux::Session& session
    // The same Server calls, sent over held-open control clients instead of
    // starting a tmux process for each one.
    const auto controlled = server.over_control(session.id());
    if (!controlled.has_value()) {
      std::cerr << std::format("{}\n", controlled.error());
      return 1;
    }
    const auto listed = controlled->sessions();
    if (!listed.has_value()) {
      std::cerr << std::format("{}\n", listed.error());
      return 1;
    }
    std::cout << std::format("{} session(s) listed over control\n", listed->size());
    // #endregion over_control
  } else {
    std::cout << "control mode needs tmux 3.7 or newer\n";
  }

  // #region submit
  // Given: const libtmux::Server& server
  // Submit one command to a bounded runtime, then wait for its result.
  const libtmux::CommandRuntimeConfig config{.capacity = 1U};
  auto started = libtmux::CommandRuntime::start(config);
  if (!started.has_value()) {
    std::cerr << std::format("{}\n", started.error());
    return 1;
  }
  auto pool = *std::move(started);

  auto job = server.try_submit(pool, {"display-message", "-p", "submitted"});
  if (!job.has_value()) { // Refused before admission.
    std::cerr << std::format("{}\n", job.error());
    return 1;
  }
  const auto reply = std::move(*job).wait();
  if (!reply.has_value()) { // Failed after admission.
    std::cerr << std::format("{}\n", reply.error());
    return 1;
  }
  std::cout << std::format("answered: {}", *reply);

  if (const auto shutdown = pool.close(); shutdown.failure.has_value()) {
    std::cerr << std::format("{}\n", *shutdown.failure);
    return 1;
  }
  // #endregion submit

  // #region async
  // Given: const libtmux::Server& server
  std::size_t observed = 0U;
  auto async_server = libtmux::Server::at_socket_path(
      server.socket_path(), [&observed](const libtmux::CommandReport&) { ++observed; });
  if (!async_server.has_value()) {
    std::cerr << std::format("{}\n", async_server.error());
    return 1;
  }

  auto started_runtime =
      libtmux::CommandRuntime::start(libtmux::CommandRuntimeConfig{.capacity = 1U});
  if (!started_runtime.has_value()) {
    std::cerr << std::format("{}\n", started_runtime.error());
    return 1;
  }
  auto runtime = *std::move(started_runtime);
  auto submitted =
      async_server->try_submit(runtime, {"display-message", "-p", "async result"});
  if (!submitted.has_value()) { // Refused before admission.
    std::cerr << std::format("{}\n", submitted.error());
    return 1;
  }
  const auto ready = submitted->wait_for(std::chrono::seconds{5});
  if (!ready.has_value() || !*ready) {
    // A wait timeout keeps the command alive. Cancellation is a separate choice.
    static_cast<void>(submitted->request_cancel());
  }
  auto result = std::move(*submitted).wait();
  if (!result.has_value()) { // Failed after admission.
    std::cerr << std::format("{}\n", result.error());
    return 1;
  }
  if (runtime.wait_ready_for(std::chrono::seconds{5}) != libtmux::ReadyStatus::ready) {
    return 1;
  }

  const auto held = runtime.snapshot();
  std::cout << std::format("{}/{} slot(s), {} observation(s) pending\n", held.in_flight,
                           held.capacity, held.pending_observers);
  std::cout << std::format("dispatched {} observation(s)\n", runtime.dispatch_ready());

  auto detached =
      async_server->try_submit(runtime, {"display-message", "-p", "detached"});
  if (!detached.has_value()) {
    std::cerr << std::format("{}\n", detached.error());
    return 1;
  }
  std::move(*detached).detach(); // Keep no result; the observation remains.
  if (runtime.wait_ready_for(std::chrono::seconds{5}) != libtmux::ReadyStatus::ready) {
    return 1;
  }
  std::cout << std::format("discarded {} observation(s)\n", runtime.discard_ready());

  const auto shutdown = runtime.close();
  if (shutdown.failure.has_value()) {
    std::cerr << std::format("{}\n", *shutdown.failure);
    return 1;
  }
  std::cout << std::format("runtime stopped: {}; safe to unload: {}; observed: {}\n",
                           shutdown.transports_stopped, shutdown.safe_to_unload,
                           observed);
  if (!shutdown.transports_stopped || !shutdown.safe_to_unload || observed != 1U) {
    return 1;
  }
  // #endregion async

  // #region escape
  // Given: const libtmux::Pane& pane; const libtmux::Server& server
  // Anything tmux knows and this library does not name yet: ask it directly,
  // with a format string expanded against a pane.
  const auto running = pane.expand("#{pane_current_command}");
  if (running.has_value()) {
    std::cout << std::format("running {}\n", *running);
  }

  // Or run a command and read its output; tmux's answer ends in a newline.
  const auto answer = server.run({"display-message", "-p", "#{version}"});
  if (answer.has_value()) {
    std::cout << std::format("tmux {}", *answer);
  }
  // #endregion escape

  // #region options
  // Given: const libtmux::Session& session
  // Options are read and written where tmux scopes them.
  if (const auto stored = session.set_option("@project", "libtmux");
      !stored.has_value()) {
    std::cerr << std::format("{}\n", stored.error());
    return 1;
  }

  const auto project = session.option("@project");
  if (project.has_value()) {
    std::cout << std::format("@project is {}\n", project->value);
  }
  // #endregion options

  // #region chain
  // A chain refuses a target it cannot address before reaching tmux at all,
  // so a malformed batch costs nothing.
  libtmux::Chain chain;
  chain.new_window("a:b", "unreachable");
  std::cout << std::format("chain valid: {}\n", chain.valid()); // false
  // #endregion chain

  // #region chain_run
  // Given: const libtmux::Server& server; const libtmux::Session& session
  // A chain that passes validation is one tmux process, its commands run in
  // order. tmux stops at the first one that fails, so a failed chain is
  // partly applied, not rolled back.
  const auto target = session.name();
  libtmux::Chain setup;
  setup.new_window(target, "chained").split_window(target, "chained");

  const auto applied = server.run_chain(setup);
  if (!applied.has_value()) {
    std::cerr << std::format("{}\n", applied.error());
    return 1;
  }
  const auto commands = setup.batch().size();
  std::cout << std::format("{} commands, one tmux process\n", commands);
  // #endregion chain_run

  // #region fixture
  // A private tmux for a suite of your own, gone when the scope ends.
  auto fixture = libtmux::test::ScopedTmuxServer::start(
      {.socket_namespace = libtmux::test::SocketNamespace::consumer("my-suite")});
  if (!fixture.has_value()) {
    std::cerr << std::format("{}\n", fixture.error());
    return 1;
  }
  const auto under_test =
      libtmux::Server::at_socket_path(fixture->socket_path().string());
  if (!under_test.has_value()) {
    std::cerr << std::format("{}\n", under_test.error());
    return 1;
  }
  const auto fixture_sessions = under_test->sessions();
  if (!fixture_sessions.has_value()) {
    std::cerr << std::format("{}\n", fixture_sessions.error());
    return 1;
  }
  std::cout << std::format("sessions on it: {}\n", fixture_sessions->size());
  // #endregion fixture

  // #region capabilities
  // Given: const libtmux::Server& server
  // Ask what this server promises before choosing a workflow. The answer comes
  // from the handle: it starts no process and cannot fail.
  const libtmux::ServerCapabilities capabilities = server.capabilities();
  const bool pane_io = capabilities.supports(libtmux::ServerFeature::pane_io);
  std::cout << std::format("{} over {}: pane input and output supported: {}\n",
                           libtmux::to_string(capabilities.implementation),
                           libtmux::to_string(capabilities.backend), pane_io);
  // #endregion capabilities

  // #region teardown
  // A private server, and the messages its teardown recorded.
  {
    const auto report = std::make_shared<libtmux::test::TeardownReport>();
    {
      auto scoped = libtmux::test::ScopedTmuxServer::start({
          .socket_namespace = libtmux::test::SocketNamespace::consumer("report"),
          .teardown_report = report,
      });
      if (!scoped.has_value()) {
        std::cerr << std::format("{}\n", scoped.error());
        return 1;
      }
    }
    for (const std::string& message : report->messages) {
      std::cout << std::format("teardown: {}\n", message);
    }
  }
  // #endregion teardown

  return 0;
}
