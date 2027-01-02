"""The guards this port cannot afford to lose, and how to break each one.

Each entry names a guard that exists because tmux does something quiet:
accepts a target it cannot resolve, takes a `-e` with no `=`, prints a table
name it cannot read back.

An entry that stops matching is a non-result, not a pass.
"""

from __future__ import annotations

import typing as t

from mutate_runner import Mutation

CATALOGUE: t.Final = (
    Mutation(
        mutation_id="expand-identity-guard",
        path="src/acquire.hpp",
        find="  if (!answer.starts_with(opening)) {",
        replace="  if (answer.size() == 987654321U) {",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a format expanded against a target tmux cannot resolve is "
        "reported rather than answered with a blank",
    ),
    Mutation(
        mutation_id="expand-trailing-newline",
        path="src/acquire.hpp",
        find="  if (!text.empty() && text.back() == '\\n') {",
        replace="  while (!text.empty() && text.back() == '\\n') {",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="exactly one newline is removed, so a format that ends in one keeps it",
    ),
    Mutation(
        mutation_id="format-before-terminator",
        path="src/snapshot.cpp",
        find=(
            "    if (!arguments.empty()) {\n"
            "      formatted.push_back(arguments.front());\n"
            "    }\n"
            '    formatted.emplace_back("-F");\n'
            "    formatted.push_back(detail::format_request(fields));\n"
            "    for (std::size_t index = 1U; index < arguments.size(); ++index) {\n"
            "      formatted.push_back(arguments[index]);\n"
            "    }"
        ),
        replace=(
            "    for (const auto& argument : arguments) {\n"
            "      formatted.push_back(argument);\n"
            "    }\n"
            '    formatted.emplace_back("-F");\n'
            "    formatted.push_back(detail::format_request(fields));"
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a creation call carrying a shell command or a '--' flag value "
        "still places -F right after the subcommand",
    ),
    Mutation(
        mutation_id="environment-name-check",
        path="src/acquire.hpp",
        find="    if (name.empty() || name.find('=') != std::string::npos) {",
        replace="    if (name.size() == 987654321U) {",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a variable name tmux would take and silently ignore is refused",
    ),
    Mutation(
        mutation_id="key-table-whitespace",
        path="src/server_handles.cpp",
        find="  if (table.find_first_of("
        '" \\t\\n\\r\\f\\v"'
        ") != std::string_view::npos) {",
        replace="  if (table.size() == 987654321U) {",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a key table name that would make tmux's own listing ambiguous "
        "is refused",
    ),
    Mutation(
        mutation_id="buffer-new-file-mode",
        path="src/server_handles.cpp",
        find="O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600",
        replace="O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644",
        target="libtmux_buffer_test",
        test_regex=(
            r"^libtmux[.]buffer[.]Buffers[.]"
            r"(SavingCreatesOwnerOnlyFilesWithUsualUmask"
            r"|SavingCreatesThePrivateFileBeforeCallingTheExecutor)$"
        ),
        guards="new buffer files are owner-only before tmux starts writing",
    ),
    Mutation(
        mutation_id="buffer-existing-file-mode",
        path="src/server_handles.cpp",
        find=(
            "    file.descriptor =\n"
            "        ::open(destination.c_str(), "
            "O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);"
        ),
        replace=(
            "    file.descriptor =\n"
            "        ::open(destination.c_str(), "
            "O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);\n"
            "    if (file.descriptor >= 0) { ::fchmod(file.descriptor, 0600); }"
        ),
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"SavingPreservesTheExistingFileMode$",
        guards="saving a buffer preserves an existing regular file mode",
    ),
    Mutation(
        mutation_id="buffer-created-file-cleanup",
        path="src/server_handles.cpp",
        find="    if (created && ::fstat(file.descriptor, &held) == 0 &&",
        replace="    if (static_cast<void>(created); "
        "::fstat(file.descriptor, &held) == 0 &&",
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"AFailedSaveRemovesOnlyTheFileItCreated$",
        guards="a failed save keeps a file that the caller already owned",
    ),
    Mutation(
        mutation_id="buffer-definite-failure-cleanup",
        path="src/server_handles.cpp",
        find=(
            "  if (!saved.has_value() && "
            "(saved.error().delivery == DeliveryStatus::not_started ||\n"
            "                             "
            "saved.error().delivery == DeliveryStatus::replied)) {\n"
            "    discard_created();\n"
            "  }"
        ),
        replace=(
            "  if (!saved.has_value() && "
            "(saved.error().delivery == DeliveryStatus::not_started ||\n"
            "                             "
            "saved.error().delivery == DeliveryStatus::replied)) {\n"
            "    static_cast<void>(discard_created);\n"
            "  }"
        ),
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"AFailedSaveRemovesOnlyTheFileItCreated$",
        guards="a completed failed save removes its new private placeholder",
    ),
    Mutation(
        mutation_id="buffer-cleanup-file-identity",
        path="src/server_handles.cpp",
        find=(
            "        ::lstat(destination.c_str(), &present) == 0 && "
            "held.st_dev == present.st_dev &&\n"
            "        held.st_ino == present.st_ino) {"
        ),
        replace="        ::lstat(destination.c_str(), &present) == 0) {",
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"AFailedSaveKeepsAReplacementAtTheDestination$",
        guards="failure cleanup preserves a replacement at the destination",
    ),
    Mutation(
        mutation_id="buffer-uncertain-delivery",
        path="src/server_handles.cpp",
        find=(
            "  if (!saved.has_value() && "
            "(saved.error().delivery == DeliveryStatus::not_started ||\n"
            "                             "
            "saved.error().delivery == DeliveryStatus::replied)) {\n"
            "    discard_created();\n"
            "  }"
        ),
        replace="  if (!saved.has_value()) {\n    discard_created();\n  }",
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"AnUncertainSaveRetainsItsPrivateFile$",
        guards="a late tmux write cannot recreate an unlinked private destination",
    ),
    Mutation(
        mutation_id="buffer-literal-path",
        path="src/server_handles.cpp",
        find="escape_literal(destination.string())",
        replace="destination.string()",
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]SavingUsesLiteralLocalPaths$",
        guards="tmux writes the literal local path reserved by the library",
    ),
    Mutation(
        mutation_id="buffer-local-open-failure",
        path="src/server_handles.cpp",
        find=(
            '    return refuse("could not open the buffer destination: " +\n'
            "                  "
            "std::error_code{errno, std::generic_category()}.message());"
        ),
        replace=(
            '    return applied(run_with_policy(backend_, {"save-buffer", "-b", '
            'std::string{name}, "--", destination.string()}));'
        ),
        target="libtmux_buffer_test",
        test_regex=r"^libtmux[.]buffer[.]Buffers[.]"
        r"SavingRejectsUnprotectableLocalPathsBeforeDispatch$",
        guards="a destination that cannot be protected locally is refused "
        "before dispatch",
    ),
    Mutation(
        mutation_id="control-options-use-server-route",
        path="src/server.cpp",
        find="  options.socket_path = std::move(socket_path);",
        replace="  static_cast<void>(socket_path);",
        target="libtmux_client_test",
        test_regex=r"^libtmux[.]client[.]Client[.]"
        r"(AControlConnectionIsAClientTheServerReports"
        r"|AClientIsPointedAtAnotherSessionAndThenSentAway"
        r"|ASessionSendsEveryClientAway|AttachCommandOwnsItsPinnedRoute)$",
        guards="caller control policy is preserved while the Server's socket "
        "remains the route used by the connection",
    ),
    Mutation(
        mutation_id="subprocess-capabilities-identify-tmux",
        path="src/backend.hpp",
        find="    return {.implementation = ServerImplementation::tmux,\n"
        "            .backend = BackendKind::subprocess};",
        replace="    return {.implementation = ServerImplementation::unknown,\n"
        "            .backend = BackendKind::subprocess};",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a POSIX subprocess Server reports its local tmux capability "
        "contract without launching a process",
    ),
    Mutation(
        mutation_id="available-reads-the-release",
        path="src/server.cpp",
        find="    return support::capabilities::meets(\n"
        "        support::capabilities::CapabilityId::control_mode, *running);",
        replace="    static_cast<void>(running);\n    return true;",
        target="libtmux_support_versions_test",
        test_regex=r"^libtmux[.]support_versions[.]ControlModeRelease[.]",
        guards="Server::available answers false for control mode on a tmux below "
        "the release Connection::connect refuses",
    ),
    Mutation(
        mutation_id="tmux37-unnamed-break-guard",
        path="src/pane.cpp",
        find=(
            "      on_release_of(support::capabilities::WorkaroundId::"
            "break_pane_misnames_windows,\n"
            "                    true) +\n"
            '      "\' { " + native + " -n libtmux } { " + native + " }";'
        ),
        replace=(
            "      on_release_of(support::capabilities::WorkaroundId::"
            "break_pane_misnames_windows,\n"
            "                    false) +\n"
            '      "\' { " + native + " -n libtmux } { " + native + " }";'
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="raw tmux 3.7 receives a name before an unnamed multi-pane "
        "break can crash its server",
    ),
    Mutation(
        mutation_id="unnamed-only-pane-stays-put",
        path="src/pane.cpp",
        find=(
            '      "if-shell", "-F", "-t", target, '
            '"#{==:#{window_panes},1}", current, guarded};'
        ),
        replace=(
            '      "if-shell", "-F", "-t", target, '
            '"#{==:#{window_panes},0}", current, guarded};'
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="an only-pane unnamed break returns its existing window rather than "
        "moving it to tmux's implicit target session",
    ),
    Mutation(
        mutation_id="named-only-pane-stays-put",
        path="src/pane.cpp",
        find=(
            '      "if-shell", "-F", "-t", target, '
            '"#{==:#{window_panes},1}", retained, native};'
        ),
        replace=(
            '      "if-shell", "-F", "-t", target, '
            '"#{==:#{window_panes},0}", retained, native};'
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="naming an only-pane window renames it in place rather than moving "
        "it to tmux's implicit target session",
    ),
    Mutation(
        mutation_id="unnamed-break-report-keeps-source-session",
        path="src/pane.cpp",
        find="      created.session_id().str() != owner) {",
        replace="        false) {",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="an unnamed break rejects a window report from a session other than "
        "the explicit destination",
    ),
    Mutation(
        mutation_id="named-break-report-keeps-source-session",
        path="src/pane.cpp",
        find=(
            "  auto created =\n"
            "      named_break_report(executor, *std::move(broken), "
            "pane.id().str(), {}, owner);"
        ),
        replace=(
            "  auto created =\n"
            "      named_break_report(executor, *std::move(broken), pane.id().str());"
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a named break rejects a window report from a session other than "
        "the explicit destination",
    ),
    Mutation(
        mutation_id="tmux37-named-break-repair",
        path="src/pane.cpp",
        find=(
            "  const bool raw_tmux_37 = support::capabilities::affects(\n"
            "      support::capabilities::WorkaroundId::break_pane_misnames_windows,\n"
            "      created->version);"
        ),
        replace=(
            "  const bool raw_tmux_37 = support::capabilities::affects(\n"
            "      support::capabilities::WorkaroundId::break_pane_misnames_windows,\n"
            "      Version{.major = 3, .minor = 8});"
        ),
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="raw tmux 3.7 repairs an ignored requested window name by its "
        "stable identity",
    ),
    Mutation(
        mutation_id="notification-bound",
        path="src/notification_stream.hpp",
        find="inline constexpr std::size_t kMaximumNotifications = 4096U;",
        replace="inline constexpr std::size_t kMaximumNotifications = 100000000U;",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a caller that never drains gets a bounded buffer and a count "
        "of what was dropped",
    ),
    Mutation(
        mutation_id="operation-single-publication",
        path="src/operation_state.hpp",
        find=(
            "      if (outcome_) {\n"
            "        return false;\n"
            "      }\n"
            "      relay_->mark_outcome_published();\n"
            "      outcome_ = std::move(published_outcome);"
        ),
        replace=(
            "      if (false) {\n"
            "        return false;\n"
            "      }\n"
            "      relay_->mark_outcome_published();\n"
            "      outcome_ = std::move(published_outcome);"
        ),
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationState[.]"
            r"ConcurrentPublicationChoosesOneImmutableOutcome$"
        ),
        guards="exactly one racing terminal event fixes the owning result",
    ),
    Mutation(
        mutation_id="operation-cancellation-source-owned",
        path="src/operation_state.hpp",
        find=(
            "  [[nodiscard]] bool request_cancel() { return relay_->request_cancel(); }"
        ),
        replace=(
            "  [[nodiscard]] bool request_cancel() {\n"
            "    const bool requested = relay_->request_cancel();\n"
            "    auto abandoned = make_abandoned_outcome<T>();\n"
            "    static_cast<void>(publish(std::move(*abandoned)));\n"
            "    return requested;\n"
            "  }"
        ),
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationState[.]"
            r"CancellationIsOnlyARequestUntilTheSourcePublishes$"
        ),
        guards="caller cancellation wakes the source without publishing outcome",
    ),
    Mutation(
        mutation_id="operation-registration-recheck",
        path="src/operation_state.hpp",
        find=(
            "  if (registered && state->outcome_published()) {\n"
            "    static_cast<void>(mailbox.enqueue(token));\n"
            "  }\n"
        ),
        replace="  static_cast<void>(registered);\n",
        target="libtmux_completion_queue_fault_test",
        test_regex=(
            r"^libtmux[.]completion_queue[.]"
            r"PublicationDuringRegistrationRechecks$"
        ),
        guards="publication before callback registration still reaches its queue",
    ),
    Mutation(
        mutation_id="operation-source-retention",
        path="src/operation_state.hpp",
        find=(
            "  [[nodiscard]] bool publish(OperationResult<T>&& result) {\n"
            "    return state_ && state_->publish(std::move(result));\n"
            "  }"
        ),
        replace=(
            "  [[nodiscard]] bool publish(OperationResult<T>&& result) {\n"
            "    const bool published =\n"
            "        state_ && state_->publish(std::move(result));\n"
            "    if (published) {\n"
            "      state_.reset();\n"
            "    }\n"
            "    return published;\n"
            "  }"
        ),
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationState[.]"
            r"AdmissionReleasesAfterObserverAndTransportFinish$"
        ),
        guards="the source retains transport state through final retirement",
    ),
    Mutation(
        mutation_id="operation-source-publish-by-value",
        path="src/operation_state.hpp",
        find=(
            "  [[nodiscard]] bool publish(OperationResult<T>&& result) {\n"
            "    return state_ && state_->publish(std::move(result));\n"
            "  }"
        ),
        replace=(
            "  [[nodiscard]] bool publish(OperationResult<T> result) {\n"
            "    return state_ && state_->publish(std::move(result));\n"
            "  }"
        ),
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationState[.]"
            r"PublicationDoesNotMoveAWholeExpected$"
        ),
        guards="publication moves the active alternative, not its expected wrapper",
    ),
    Mutation(
        mutation_id="operation-retirement-publishes",
        path="src/operation_state.hpp",
        find="      if (!outcome_) {\n",
        replace="      if (false) {\n",
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationCallback[.]"
            r"SourceDestructionPublishesTransportFailure$"
        ),
        guards="retirement leaves every observer with a terminal outcome",
    ),
    Mutation(
        mutation_id="operation-retirement-notifies-blocking",
        path="src/operation_state.hpp",
        find=(
            "    if (outcome_published) {\n"
            "      outcome_changed_.notify_all();\n"
            "    }\n"
        ),
        replace="    static_cast<void>(outcome_published);\n",
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]OperationState[.]"
            r"RetirementWakesABlockedObserver$"
        ),
        guards="retirement wakes an observer that is already blocked for its outcome",
    ),
    Mutation(
        mutation_id="completion-detach-unlinks-ready",
        path="src/completion_queue.cpp",
        find=(
            "    if (record->second->enqueued) {\n"
            "      core->unlink_ready(token.value, *record->second);\n"
            "    }\n"
        ),
        replace="",
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]CompletionQueue[.]"
            r"EnqueueAndDetachOverlapLeaveNoReadyRecord$"
        ),
        guards="detaching ready work removes its queue link under the same lock",
    ),
    Mutation(
        mutation_id="completion-dispatch-claim",
        path="src/completion_queue.cpp",
        find=(
            "    bool available = false;\n"
            "    owns_ = dispatching_.compare_exchange_strong(\n"
            "        available, true, std::memory_order_acquire, "
            "std::memory_order_relaxed);\n"
        ),
        replace=(
            "    dispatching_.store(true, std::memory_order_release);\n"
            "    owns_ = true;\n"
        ),
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]CompletionQueue[.]"
            r"(CallbackReentry|CaptureDestruction)DoesNotOverlapDispatch$"
        ),
        guards="nested callback destruction cannot claim the active dispatcher",
    ),
    Mutation(
        mutation_id="completion-run-ready-cutoff",
        path="src/completion_queue.cpp",
        find="    cutoff_generation = core->last_ready_generation;",
        replace="    cutoff_generation = core->last_ready_generation + 1U;",
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]CompletionQueue[.]"
            r"RunReadyDefersWorkEnqueuedByTheCurrentBatch$"
        ),
        guards="one run_ready call dispatches only the records ready when it began",
    ),
    Mutation(
        mutation_id="legacy-empty-lookup",
        path="include/libtmux/legacy_lookup.hpp",
        find="    if (lookup.empty()) {\n"
        "      return unexpected(LookupParseError::unknown_lookup);\n"
        "    }",
        replace="",
        target="libtmux_legacy_lookup_test",
        test_regex=r"^libtmux[.]legacy[.]",
        guards="a key that asked for a lookup and named none is refused "
        "rather than read as equality",
    ),
    Mutation(
        mutation_id="mcp-batch-duplicate-preflight",
        path="apps/mcp/src/stdio_server.cpp",
        find="      if (occurrences.at(key) > 1U) {",
        replace="      if (occurrences.at(key) > requests.size()) {",
        target="mcp_protocol_test",
        executable="libtmux-mcp-server",
        test_regex=r"^consumer[.]mcp[.]protocol$",
        guards="a duplicate request ID rejects the whole legacy batch before any "
        "member can run",
    ),
    Mutation(
        mutation_id="mcp-pane-mode-exact-zero",
        path="apps/mcp/src/pane_preflight.cpp",
        find="    if (row->mode != 0U) {",
        replace="    if (false) {",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="pane input proceeds only when the authoritative mode count is zero",
    ),
    Mutation(
        mutation_id="mcp-pane-input-record-framing",
        path="apps/mcp/src/pane_preflight.cpp",
        find=(
            "  if (!canonical_id(source_pane_id, '%') || raw.empty() || "
            "raw.back() != '\\n' ||\n"
            "      raw.front() == '\\n' || raw.find(\"\\n\\n\") != "
            "std::string::npos) {"
        ),
        replace="  if (!canonical_id(source_pane_id, '%')) {",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="pane snapshots reject blank and unterminated records before parsing",
    ),
    Mutation(
        mutation_id="mcp-pane-input-canonical-identities",
        path="apps/mcp/src/pane_preflight.cpp",
        find=(
            "  return value.size() > 1U && value.front() == prefix &&\n"
            "         canonical_tmux_number(value.substr(1U));"
        ),
        replace="  return value.size() > 1U && value.front() == prefix;",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="pane and window identities are canonical bounded numeric IDs",
    ),
    Mutation(
        mutation_id="mcp-pane-input-nonempty-command",
        path="apps/mcp/src/pane_preflight.cpp",
        find="        values[10].empty()) {",
        replace="        false) {",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="every pane snapshot row names a foreground command",
    ),
    Mutation(
        mutation_id="mcp-pane-dead-exact-zero",
        path="apps/mcp/src/pane_preflight.cpp",
        find="    if (row->dead) {",
        replace="    if (false) {",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="configured pane input refuses a dead foreground process",
    ),
    Mutation(
        mutation_id="mcp-pane-shell-allowlist",
        path="apps/mcp/src/pane_preflight.cpp",
        find=(
            "    if (scope == PaneInputScope::singular_posix_shell &&\n"
            "        !supported_posix_shell(result.foreground_command)) {"
        ),
        replace=(
            "    if (scope == PaneInputScope::singular_posix_shell &&\n"
            "        !supported_posix_shell(result.foreground_command) && false) {"
        ),
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="shell commands enter only a supported singular POSIX shell",
    ),
    Mutation(
        mutation_id="mcp-pane-cohort-checks",
        path="apps/mcp/src/pane_preflight.cpp",
        find="      if (row.window_id == source->window_id && row.synchronized &&",
        replace="      if (row.window_id == source->window_id &&",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="only the source pane's effective synchronized cohort is configured",
    ),
    Mutation(
        mutation_id="mcp-shell-marker-collision-retry",
        path="apps/mcp/src/pane_preflight.cpp",
        find="    if (payload.text.find(payload.marker) == std::string::npos) {",
        replace="    if (true) {",
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="a marker candidate embedded anywhere in the complete payload is "
        "rejected before input is sent",
    ),
    Mutation(
        mutation_id="mcp-shell-frame-output-endpoint",
        path="apps/mcp/src/pane_preflight.cpp",
        find=(
            '  return shell_quote(tmux_executable) + " -N -S " + '
            "shell_quote(socket_path) +\n"
            '         " display-message -p " + std::string{message};'
        ),
        replace=(
            "  static_cast<void>(tmux_executable);\n"
            "  static_cast<void>(socket_path);\n"
            "  return \"printf '%s\\\\n' \" + std::string{message};"
        ),
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="completion records use the resolved exact tmux endpoint rather than "
        "a shadowable shell output command",
    ),
    Mutation(
        mutation_id="mcp-id-held-through-write",
        path="apps/mcp/src/stdio_server.cpp",
        find="      if (response.has_value()) {\n"
        "        writer.send(*response);\n"
        "      }\n"
        "      dispatcher.release(reserved);",
        replace="      dispatcher.release(reserved);\n"
        "      if (response.has_value()) {\n"
        "        writer.send(*response);\n"
        "      }",
        target="mcp_protocol_test",
        executable="libtmux-mcp-server",
        test_regex=r"^consumer[.]mcp[.]protocol$",
        guards="a request ID stays reserved until its response is delivered",
    ),
    Mutation(
        mutation_id="mcp-wait-shares-one-deadline",
        path="src/wait.cpp",
        find="  auto reply = wait.server.run(command, *remaining);",
        replace=(
            "  auto reply = wait.server.run(command, std::chrono::milliseconds{60000});"
        ),
        target="mcp_tools_test",
        test_regex=r"^consumer[.]mcp$",
        guards="lookup, capture, control setup, and polling share one wait deadline",
    ),
    Mutation(
        mutation_id="mcp-wait-omits-unresolved-pane",
        path="apps/mcp/src/wait_for_text.cpp",
        find="  if (pane_id.has_value() && !pane_id->empty()) {",
        replace="  if (true) {",
        target="mcp_schema_test",
        test_regex=r"^consumer[.]mcp[.]schema$",
        guards="a wait that expired before resolving a target omits pane_id "
        "rather than publishing an empty one its schema refuses",
    ),
    Mutation(
        mutation_id="buffer-load-names-it",
        path="src/server_handles.cpp",
        find=(
            '"load-buffer", "-b", std::string{name},\n'
            '                                            "--",'
        ),
        replace='"load-buffer", "--",',
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a file is loaded into the buffer the caller named",
    ),
    Mutation(
        mutation_id="windows-psmux-disables-warm-claiming",
        path="src/environment.hpp",
        find='      {"PSMUX_NO_WARM", "1"},',
        replace='      {"PSMUX_NO_WARM", "0"},',
        target="libtmux_windows_psmux_smoke",
        test_regex=r"^windows[.]psmux-smoke$",
        presets=("windows-psmux",),
        guards="every psmux child disables process warming before launch",
    ),
    Mutation(
        mutation_id="windows-psmux-clears-inherited-route",
        path="src/environment.hpp",
        find='      {"PSMUX_TARGET_SESSION", std::nullopt},',
        replace='      {"PSMUX_TARGET_SESSION", "outside"},',
        target="libtmux_windows_psmux_smoke",
        test_regex=r"^windows[.]psmux-smoke$",
        presets=("windows-psmux",),
        guards="a psmux child cannot inherit a caller's target session",
    ),
    Mutation(
        mutation_id="windows-psmux-rejects-rebound-snapshot",
        path="src/snapshot.cpp",
        find="      if (row[session_column] != session_id) {",
        replace="      if (row[session_column] == session_id) {",
        target="libtmux_windows_psmux_smoke",
        test_regex=r"^windows[.]psmux-smoke$",
        presets=("windows-psmux",),
        guards="a routed psmux snapshot cannot return rows from a replacement session",
    ),
    Mutation(
        mutation_id="windows-psmux-cleanup-reports-success",
        path="src/server.cpp",
        find="    found_any = true;",
        replace="    found_any = false;",
        target="libtmux_windows_psmux_smoke",
        test_regex=r"^windows[.]psmux-smoke$",
        presets=("windows-psmux",),
        guards="exact cleanup succeeds after removing its sessions while preserving a "
        "nested prefix",
    ),
    Mutation(
        mutation_id="engine-refusal-holds-no-slot",
        path="src/process_engine.cpp",
        find=(
            "    auto refused = make_operation<ProcessReply>("
            "std::make_shared<UnadmittedHooks>());"
        ),
        replace=(
            "    auto refused = make_operation<ProcessReply>("
            "std::make_shared<ChannelHooks>(channel_));"
        ),
        target="libtmux_process_engine_test",
        test_regex=r"^libtmux[.]process_engine[.]ProcessEngine[.]ARefusalDoesNotReturnASlotItNeverHeld$",
        guards="a refused submission gives back no admission, so the bound does "
        "not walk to zero under sustained overload",
    ),
    Mutation(
        mutation_id="engine-threads-own-nothing",
        path="src/process_engine.cpp",
        find=(
            "  engine->launcher_ = std::thread{[owner = engine.get()] { "
            "owner->launch_loop(); }};"
        ),
        replace=(
            "  engine->launcher_ = std::thread{[owner = engine] { "
            "owner->launch_loop(); }};"
        ),
        target="libtmux_process_engine_test",
        test_regex=r"^libtmux[.]process_engine[.]ProcessEngine[.]EndsWhenTheLastHolderLetsGo$",
        guards="the engine's own threads hold no reference to it, so it is "
        "destroyed when the last caller lets go",
    ),
    Mutation(
        mutation_id="engine-waits-for-its-launches",
        path="src/process_engine.cpp",
        find=(
            "      if ((stop_requested_ || failure_) && live.empty() && "
            "pending_.empty() &&\n          launching_ == 0U) {"
        ),
        replace=(
            "      if ((stop_requested_ || failure_) && live.empty() && "
            "pending_.empty()) {"
        ),
        target="libtmux_process_engine_test",
        test_regex=r"^libtmux[.]process_engine[.]ProcessEngine[.]ShutdownWaitsForALaunchAlreadyInFlight$",
        guards="the reactor waits for a launch in flight rather than returning "
        "and stranding the child it is about to be handed",
    ),
    Mutation(
        mutation_id="engine-shutdown-starts-nothing",
        path="src/process_engine.cpp",
        find="  if (withdrawn || stopping) {",
        replace="  if (withdrawn && stopping) {",
        target="libtmux_process_engine_test",
        test_regex=r"^libtmux[.]process_engine[.]ProcessEngine[.]ShutdownDoesNotStartWorkItIsAboutToEnd$",
        guards="closing does not start the commands it is about to end, which "
        "would run them against a real server for nothing",
    ),
    Mutation(
        mutation_id="submitted-command-keeps-its-bound",
        path="src/async.cpp",
        find="    const std::size_t allowed_bytes = request.capture_limit;",
        replace=("    std::size_t allowed_bytes = detail::default_capture_limit;"),
        target="libtmux_server_contract_test",
        test_regex=r"^libtmux[.]server_contract[.]ServerContract[.]ASubmissionTakesTheBoundTheCallerGaveIt$",
        guards="a truncation diagnostic names the bound the caller passed, not "
        "the one that was never in force",
    ),
    Mutation(
        mutation_id="send-line-submits",
        path="src/pane.cpp",
        find='  static_cast<void>(batch.add({"send-keys", "-t", target, "Enter"}));',
        replace="  static_cast<void>(target);",
        target="libtmux_entity_test",
        test_regex=r"^libtmux[.]entity[.]",
        guards="a line sent to a pane is submitted, not left typed",
    ),
    Mutation(
        mutation_id="entity-render-single-source",
        path="src/entities.cpp",
        find="  text += pane.command();",
        replace="  static_cast<void>(pane.command());",
        target="libtmux_value_semantics_test",
        test_regex=r"^libtmux[.]value_semantics[.]",
        guards="a pane renders with the id and the running command, which is "
        "the text the value-semantics suite pins for stream and format alike",
    ),
    Mutation(
        mutation_id="failure-text-exit-status",
        path="include/libtmux/command.hpp",
        find="  if (failure.delivery == DeliveryStatus::replied && "
        "failure.exit_code != 0 &&\n      failure.exit_code != -1) {",
        replace="  if (failure.exit_code != 0) {",
        target="libtmux_value_semantics_test",
        test_regex=r"^libtmux[.]value_semantics[.]",
        guards="a failure that never reached tmux prints no exit status, rather "
        "than reporting the backend's -1 as a code tmux returned",
    ),
    Mutation(
        mutation_id="failure-text-delivery",
        path="include/libtmux/command.hpp",
        find="  text += to_string(failure.delivery);",
        replace="  static_cast<void>(failure.delivery);",
        target="libtmux_value_semantics_test",
        test_regex=r"^libtmux[.]value_semantics[.]",
        guards="a formatted failure names how far the command got, which is "
        "what says whether repeating it is safe",
    ),
    # Per-test CMake timeouts turn both waiter deadlocks below into failures.
    Mutation(
        mutation_id="readiness-wait-drain",
        path="src/async.cpp",
        find="        FinishReadinessWaits finish_readiness_waits{*this};",
        replace="        static_cast<void>(0);",
        target="libtmux_server_contract_test",
        test_regex=(
            r"^libtmux[.]server_contract[.]ServerContract[.]"
            r"AThrowingCloseStillWakesABlockedWaiter$"
        ),
        guards="close() wakes and waits out every blocked wait_ready() caller "
        "before letting ~State run, even when a step it wraps throws",
    ),
    Mutation(
        mutation_id="completion-queue-finish-wakes-waiter",
        path="src/completion_queue.cpp",
        find="    core->finished = true;",
        replace="    static_cast<void>(core);",
        target="libtmux_operation_state_test",
        test_regex=(
            r"^libtmux[.]operation_state[.]CompletionQueue[.]"
            r"FinishWakesARunOneWaiterWithNoReadyRecord$"
        ),
        guards="finish() wakes a run_one() caller blocked with no ready record, "
        "not only wait_ready()'s own predicate",
    ),
    Mutation(
        mutation_id="resume-clears-mute-and-pause",
        path="src/connection.cpp",
        find=(
            "  ControlCommand refresh{\n"
            '      {"refresh-client", "-A", std::string{pane} + '
            '(deliver ? ":on" : ":off")}};\n'
            "  if (deliver) {\n"
            "    // tmux tracks muted and paused output separately; resume "
            "clears both.\n"
            '    refresh.argv.emplace_back("-A");\n'
            '    refresh.argv.emplace_back(std::string{pane} + ":continue");\n'
            "  }\n"
            "  request.group.push_back(std::move(refresh));\n"
        ),
        replace=(
            "  request.group.push_back(ControlCommand{\n"
            '      {"refresh-client", "-A", std::string{pane} + '
            '(deliver ? ":continue" : ":off")}});\n'
        ),
        target="libtmux_control_integration_test",
        test_regex=(
            r"^libtmux[.]control[.]integration[.]ControlModeConnection[.]"
            r"MutesOnePaneAndRefusesToWidenASilentConnection$"
        ),
        guards="resuming delivery clears tmux's separate pause flag as well as "
        "mute, so output paused before the mute is not left stuck silent",
    ),
    Mutation(
        mutation_id="cardinality-forward-range-peek",
        path="include/libtmux/cardinality.hpp",
        find=(
            "  if constexpr (std::ranges::forward_range<Range>) {\n"
            "    auto second = iterator;\n"
            "    if (++second != last) {\n"
            "      return unexpected(CardinalityError::several_matched);\n"
            "    }\n"
            "    return std::ranges::range_value_t<Range>(*iterator);\n"
            "  } else {\n"
            "    std::ranges::range_value_t<Range> only(*iterator);\n"
            "    if (++iterator != last) {\n"
            "      return unexpected(CardinalityError::several_matched);\n"
            "    }\n"
            "    return only;\n"
            "  }\n"
        ),
        replace=(
            "  std::ranges::range_value_t<Range> only(*iterator);\n"
            "  if (++iterator != last) {\n"
            "    return unexpected(CardinalityError::several_matched);\n"
            "  }\n"
            "  return only;\n"
        ),
        target="libtmux_cardinality_test",
        test_regex=(
            r"^libtmux[.]cardinality[.]Cardinality[.]"
            r"SeveralMatchedLeavesAMovingRangeUntouched$"
        ),
        guards="a forward range rules out a second element before the first is "
        "moved out, so a moving range's first element survives a "
        "several_matched error",
    ),
    Mutation(
        mutation_id="api-index-depth-tracking",
        path="scripts/docs/api_index.py",
        find=(
            "def _function_symbol(signature: str) -> str | None:\n"
            '    """Return the callable name from a declaration-like prefix."""\n'
            "    code = _code(signature)\n"
            "    depths = []\n"
            "    depth = 0\n"
            "    for char in code:\n"
            "        depths.append(depth)\n"
            '        if char in "([{":\n'
            "            depth += 1\n"
            '        elif char in ")]}":\n'
            "            depth = max(0, depth - 1)\n"
            "    operators = [\n"
            "        match for match in OPERATOR_NAME.finditer(code) "
            "if depths[match.start()] == 0\n"
            "    ]\n"
            "    if operators:\n"
            '        return "operator" + operators[-1].group("name").strip()\n'
            "    names = [\n"
            "        match for match in FUNCTION_NAME.finditer(code) "
            "if depths[match.start()] == 0\n"
            "    ]\n"
            "    if not names:\n"
        ),
        replace=(
            "def _function_symbol(signature: str) -> str | None:\n"
            '    """Return the callable name from a declaration-like prefix."""\n'
            "    operators = list(OPERATOR_NAME.finditer(signature))\n"
            "    if operators:\n"
            '        return "operator" + operators[-1].group("name").strip()\n'
            "    names = list(FUNCTION_NAME.finditer(signature))\n"
            "    if not names:\n"
        ),
        target="api_index",
        guards="a callable's name is read at bracket depth zero, so a default "
        "argument that calls another function cannot steal the enclosing "
        "method's index entry",
        python_test=(
            "scripts/docs/tests/test_api_index.py::ApiIndexTest::"
            "test_method_names_survive_defaults_and_deleted_function_reasons"
        ),
    ),
    Mutation(
        mutation_id="select-layout-rejects-unrecognised-value",
        path="src/layout.cpp",
        find="  if (auto error = layout_error(layout, minimum_panes))\n"
        "    return unexpected(invalid_layout(std::move(*error)));",
        replace="  if (auto error = layout_error(layout, minimum_panes);\n"
        "      error && minimum_panes == 987654321U)\n"
        "    return unexpected(invalid_layout(std::move(*error)));",
        target="libtmux_entity_test",
        test_regex=(
            r"^libtmux[.]entity[.]Entity[.]"
            r"SelectLayoutRefusesAnUnrecognisedValueWithoutCrashingTheServer$"
        ),
        guards="a layout value that is not a known preset, not shaped like a "
        "saved layout, and not (version-gated) JSON is refused before "
        "dispatch, rather than passed to tmux, which crashes its server "
        "outright on exactly that input on tmux 3.3 and 3.3a",
    ),
    Mutation(
        mutation_id="subscription-changed-typed-ids",
        path="src/control.cpp",
        find=(
            "    parsed.session = identity(fields[2], '$');\n"
            "    parsed.window = identity(fields[3], '@');\n"
            "    parsed.pane = identity(fields[5], '%');\n"
        ),
        replace="",
        target="libtmux_control_parser_test",
        test_regex=(
            r"^libtmux[.]control[.]parser[.]NotificationParse[.]"
            r"TypesTheIdsInASubscriptionChangedNotification$"
        ),
        guards="a %subscription-changed notification's own session, window and "
        "pane ids land in the typed fields the doc comment promises, rather "
        "than staying empty because the subscription's free-form name is "
        "the first argument",
    ),
    Mutation(
        mutation_id="notification-fields-allocate",
        path="src/control.cpp",
        find="  std::array<std::string_view, kSubscriptionFieldCount> values{};",
        replace="  std::vector<std::string_view> values{kSubscriptionFieldCount};",
        target="libtmux_control_allocation_test",
        test_regex=r"^libtmux[.]control[.]NotificationParseDoesNotAllocate$",
        guards="parsing prebuilt notifications makes no allocations for "
        "temporary fields",
    ),
    Mutation(
        mutation_id="extended-output-needs-delimiter",
        path="src/control.cpp",
        find='        " : ", static_cast<std::size_t>(digits.data() - line.data())',
        replace='        " :", static_cast<std::size_t>(digits.data() - line.data())',
        target="libtmux_control_parser_test",
        test_regex=(
            r"^libtmux[.]control[.]parser[.]NotificationParse[.]"
            r"LeavesPayloadEmptyWithoutItsSeparator$"
        ),
        guards="the payload of an extended output notification begins only "
        "after the complete delimiter",
    ),
    Mutation(
        mutation_id="rendered-command-utf8-boundary",
        path="src/backend.cpp",
        find="      rendered.resize(utf8_safe_cut(rendered, maximum));",
        replace="      rendered.resize(maximum);\n"
        "      static_cast<void>(utf8_safe_cut(rendered, maximum));",
        target="libtmux_backend_seam_test",
        test_regex=r"^libtmux[.]backend_seam$",
        guards="a diagnostic truncated at the byte budget backs up to a UTF-8 "
        "character boundary instead of cutting one in half",
    ),
    # tmux before 3.8 does not expose new-layouts in client_flags.
    # Observe the request because layout-output assertions skip those versions.
    Mutation(
        mutation_id="connect-requests-json-layouts",
        path="src/connection.cpp",
        find="    ControlRequest layout_request;\n"
        "    layout_request.group.push_back(\n"
        '        ControlCommand{{"refresh-client", "-f", "new-layouts"}});',
        replace="    ControlRequest layout_request;\n"
        "    static_cast<void>(layout_request);",
        target="libtmux_control_integration_test",
        test_regex=(
            r"^libtmux[.]control[.]integration[.]ControlModeConnection[.]"
            r"ConnectAsksForJsonLayoutsOnEveryVersion$"
        ),
        guards="Connection::connect asks tmux for JSON layouts, so a "
        "%layout-change this connection reads agrees with a plain Server "
        "snapshot's window_layout on tmux 3.8+ instead of carrying the "
        "classic, index-based form.",
    ),
    Mutation(
        mutation_id="pane-toggle-zoom-sends-flag",
        path="src/pane.cpp",
        find='  return effect(run({"resize-pane", "-Z", "-t", pane_target(*this)}));',
        replace='  return effect(run({"resize-pane", "-t", pane_target(*this)}));',
        target="libtmux_entity_test",
        test_regex=r"^libtmux[.]entity[.]Entity[.]ToggleZoomZoomsAndUnzoomsAPane$",
        guards="toggling zoom sends resize-pane's -Z flag rather than a bare "
        "resize-pane that changes nothing",
    ),
    Mutation(
        mutation_id="layout-contains-pane-needle",
        path="src/control.cpp",
        find='  const std::string needle = "\\"I\\":\\"" + std::string{pane_id} + '
        '"\\"";',
        replace='  const std::string needle = "\\"J\\":\\"" + std::string{pane_id} + '
        '"\\"";',
        target="libtmux_control_parser_test",
        test_regex=(
            r"^libtmux[.]control[.]parser[.]LayoutContainsPane[.]"
            r"AnswersFromJsonAndDeclinesFromClassic$"
        ),
        guards="layout_contains_pane looks for the JSON layout's own pane-id "
        "key, so it does not report every pane absent from a real layout",
    ),
    Mutation(
        mutation_id="startable-keeps-bootstrap-selector",
        path="src/backend.cpp",
        find="    endpoint->connection = connection;",
        replace='    endpoint->connection = {"-S", *resolved};',
        target="libtmux_server_identity_test",
        test_regex=(
            r"^libtmux[.]server[.]identity[.]ServerIdentity[.]"
            r"StartableAtSocketNameSucceedsUnderAFreshTmuxTmpdir$"
        ),
        guards="a startable server's first command keeps the caller's own "
        "-L/default selector, so tmux creates the tmux-<uid> directory a "
        "fresh socket lives under; pinning that first command to a bare "
        "-S <path> of our own skips the step that creates it",
    ),
    Mutation(
        mutation_id="wait-for-text-defers-active-row-match",
        path="include/libtmux/capture.hpp",
        find="  if (active_row.find(wanted) != std::string_view::npos &&\n"
        "      above.find(wanted) == std::string_view::npos) {",
        replace="  if (false && active_row.find(wanted) != std::string_view::npos &&\n"
        "      above.find(wanted) == std::string_view::npos) {",
        target="libtmux_value_semantics_test",
        test_regex=r"^libtmux[.]value_semantics[.]",
        guards="output_confirms does not report a match confined to the pane's "
        "active row, which is a caller's own just-submitted command echoed "
        "back rather than output the shell produced by running it",
    ),
    Mutation(
        mutation_id="wait-for-text-timeout-marks-an-unconfirmed-match",
        path="src/wait.cpp",
        find="  const bool present =\n"
        "      !wait.wanted.empty() && text.find(wait.wanted) != std::string::npos;",
        replace="  const bool present = false;",
        target="libtmux_pane_io_test",
        test_regex=r"^libtmux[.]pane[.]io[.]",
        guards="a timeout whose last capture still shows the wanted text says "
        "so in its mode, so a caller can tell text this server typed and the "
        "shell never ran apart from a pane that stayed silent",
    ),
    Mutation(
        mutation_id="wait-for-text-capture-joins-wrapped-lines",
        path="src/wait.cpp",
        find='{"capture-pane", "-p", "-J", "-t", wait.pane_id}',
        replace='{"capture-pane", "-p", "-t", wait.pane_id}',
        target="libtmux_pane_io_test",
        test_regex=r"^libtmux[.]pane[.]io[.]",
        guards="wait_for_text's capture rejoins a line tmux only wrapped for "
        "display (-J), so a wanted string straddling the pane's width still "
        "matches instead of being split by an inserted line break — found "
        "when a long CI hostname pushed a short prompt past 80 columns",
    ),
    Mutation(
        mutation_id="program-pane-outlives-its-program",
        path="src/program.cpp",
        find='"remain-on-exit", "on"});',
        replace='"remain-on-exit", "off"});',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProgramThatEndsAtOnceIsStillObserved$",
        guards="a program that ends before it is first read still reports how "
        "it ended, because tmux is told to keep its pane",
    ),
    Mutation(
        mutation_id="program-last-screen-is-its-own",
        path="src/program.cpp",
        find='"remain-on-exit-format", ""});',
        replace='"remain-on-exit-format", "Pane is dead"});',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"InputReachesItAndItsScreenOutlivesIt$",
        guards="tmux does not scroll a program's last screen to write its own "
        "line on it",
    ),
    Mutation(
        mutation_id="program-argv-follows-a-terminator",
        path="src/program.cpp",
        find='  command.emplace_back("--");\n  if (argv.size() == 1U) {',
        replace="  if (argv.size() == 1U) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AnExecutableNamedLikeAFlagIsNotReadAsOne$",
        guards="an executable named like a flag is run rather than read as one",
    ),
    Mutation(
        mutation_id="program-environment-holds-no-nul",
        path="src/program.cpp",
        find="return holds_nul(variable.first) || holds_nul(variable.second);",
        replace="return holds_nul(variable.first) && holds_nul(variable.second);",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRefusal[.]WhatCannotBeStartedIsRefusedBeforeAnythingIsSent$",
        guards="an environment tmux cannot be given is refused before anything is sent",
    ),
    Mutation(
        mutation_id="program-lone-word-is-not-a-command-line",
        path="src/program.cpp",
        find="  if (argv.size() == 1U) {\n    for (",
        replace="  if (argv.size() == 987654321U) {\n    for (",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProgramWithNoArgumentsIsNotReadByAShell$",
        guards="a program with no arguments is not handed to the user's shell "
        "as a command line",
    ),
    Mutation(
        mutation_id="program-start-failure-removes-its-pane",
        path="src/program.cpp",
        find='place, only_if(place, condition, "1"), [',
        replace='place, "0", [',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProgramTmuxCannotStartLeavesNoPaneBehind$",
        guards="a program tmux cannot start leaves no pane behind",
    ),
    Mutation(
        mutation_id="program-unforked-start-leaves-no-pane",
        path="src/program.cpp",
        find=(
            "  const bool unforked =\n"
            '      failure.diagnostic.find("respawn pane failed") != '
            "std::string::npos;\n"
        ),
        replace=("  const bool unforked = failure.diagnostic.empty();\n"),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProgramTmuxCannotForkLeavesNoPaneBehind$",
        guards="a program tmux has no process for leaves no pane behind",
    ),
    Mutation(
        mutation_id="program-start-finds-its-pane",
        path="src/program.cpp",
        find="      if (found.has_value()) {\n        there = *std::move(found);",
        replace=(
            "      if (found.has_value() && mark.empty()) {\n"
            "        there = *std::move(found);"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.](AStartFindsThePaneTmuxDidNotName|AStartThatRunsOutOfTimeLeavesNoPaneBehind)$",
        guards="a pane tmux made and did not name is found by the mark of its start",
    ),
    Mutation(
        mutation_id="program-start-believes-only-its-placeholder",
        path="src/program.cpp",
        find='if (!values.has_value() || values->back() != "1") {',
        replace="if (!values.has_value() || values->back().empty()) {",
        target="libtmux_program_test",
        test_regex=(
            r"^libtmux[.]program[.]ProgramRun[.]"
            r"(AHookThatPrintsAPaneWhileTmuxRefusesDoesNotHandItOver|AHooksCopyOfTheRecordDoesNotNameThePane)$"
        ),
        guards="a hook that prints the start's own record for another pane does "
        "not hand that pane over",
    ),
    Mutation(
        mutation_id="program-start-takes-the-first-placeholder",
        path="src/program.cpp",
        find="std::pair{place->pane.size(), place->pane} <",
        replace="std::pair{place->pane.size(), place->pane} >",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AHookThatRepeatsThePlaceholderKeepsItsPane$",
        guards="a pane a hook opened with the placeholder's command line is not "
        "taken for the one tmux made",
    ),
    Mutation(
        mutation_id="program-is-known-by-its-start",
        path="src/program.cpp",
        find='kept(mark.size()) + "," + mark +',
        replace='kept(mark.size()) + "," + kept(mark.size()) +',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]APaneWithTheMarkOfAnotherStartIsNotTheProgram$",
        guards="a pane that holds another start's program is not read as this one's",
    ),
    Mutation(
        mutation_id="program-signal-names-its-start",
        path="src/program.cpp",
        find='place.server + " " + place.mark;',
        replace='place.server + " " + kept(place.mark.size());',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]APaneWithTheMarkOfAnotherStartIsNotTheProgram$",
        guards="a program another start put in the pane is not signalled",
    ),
    Mutation(
        mutation_id="program-start-outlives-a-failed-hook",
        path="src/program.cpp",
        find="DeliveryStatus::replied) {\n      auto failed = abandoned(",
        replace="DeliveryStatus::not_started) {\n      auto failed = abandoned(",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.](AUsersHookThatFailsOrPrintsIsNotTheProgramsFailure|AUsersHookThatFailsTheFirstCommandLeavesTheServerUsable)$",
        guards="a hook that fails after the pane was made does not fail the start",
    ),
    Mutation(
        mutation_id="program-start-is-judged-by-its-answer",
        path="src/program.cpp",
        find="&& answer.failure->kind == FailureKind::timeout) {",
        replace="&& answer.failure->kind != FailureKind::missing) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AUsersHookThatFailsOrPrintsIsNotTheProgramsFailure$",
        guards="what tmux printed says whether the program runs, not the exit status",
    ),
    Mutation(
        mutation_id="program-reads-past-a-hook",
        path="src/program.cpp",
        find="while (!output.starts_with(opening)) {",
        replace="while (opening.empty()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartReadsPastWhatAHookPrints$",
        guards="what a user's hook prints is not read as tmux's answer",
    ),
    Mutation(
        mutation_id="program-read-differs-from-what-was-sent",
        path="src/program.cpp",
        find='std::string format{"#{l:" + mark + "}-"};',
        replace='std::string format{mark + "-"};',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AHookThatRepeatsTheReadIsNotItsAnswer$",
        guards="a format a user's hook prints unexpanded is not read as the answer",
    ),
    Mutation(
        mutation_id="program-start-changes-only-its-placeholder",
        path="src/program.cpp",
        find='only_if(*place, placeholder(mark), "1"),',
        replace='"1",',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProcessSomebodyElseStartsDuringTheStartIsNotTheProgram$",
        guards="a start changes its pane only while that holds the placeholder",
    ),
    Mutation(
        mutation_id="program-start-checks-before-the-first-option",
        path="src/program.cpp",
        find=(
            "    start.add(check);\n"
            '    start.add({"set-option", "-p", "-t", pane, "remain-on-exit", "on"});'
        ),
        replace=(
            '    start.add({"set-option", "-p", "-t", pane, "remain-on-exit", "on"});'
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartChangesNothingInAPaneThatWasTakenOver$",
        guards="a pane taken over before the start's first option does not keep it",
    ),
    Mutation(
        mutation_id="program-start-checks-before-the-second-option",
        path="src/program.cpp",
        find=(
            "    start.add(check);\n"
            '    start.add({"set-option", "-p", "-t", pane,'
            ' "remain-on-exit-format", ""});'
        ),
        replace=(
            '    start.add({"set-option", "-p", "-t", pane,'
            ' "remain-on-exit-format", ""});'
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartChangesNothingInAPaneThatWasTakenOver$",
        guards=(
            "a pane taken over between the start's two options does not get the second"
        ),
    ),
    Mutation(
        mutation_id="program-start-checks-before-the-respawn",
        path="src/program.cpp",
        find="    start.add(check);\n    start.add(std::move(launch));",
        replace="    start.add(std::move(launch));",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartChangesNothingInAPaneThatWasTakenOver$",
        guards=(
            "a process somebody else put in the pane is not ended by the "
            "start's own respawn"
        ),
    ),
    Mutation(
        mutation_id="program-start-says-it-may-have-run",
        path="src/program.cpp",
        find="} else if (unchecked && !seen->partial) {",
        replace="} else if (unchecked) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartThatLostItsProgramSaysThatItMayHaveRun$",
        guards="a start that lost a program it did start does not say that "
        "nothing was started",
    ),
    Mutation(
        mutation_id="program-start-names-its-process",
        path="src/program.cpp",
        find="if (!process.has_value() || *process < 2) {",
        replace="if (!process.has_value() || *process < -2) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartThatNamesNoProcessIsRefused$",
        guards="a program is not handed out without a process that can be signalled",
    ),
    Mutation(
        mutation_id="program-start-is-recorded-at-once",
        path="src/program.cpp",
        find=(
            "    start.add(record_start(*place));\n"
            "    start.add(pane_request(*place));\n"
        ),
        replace=(
            "    start.add(pane_request(*place));\n"
            "    start.add(record_start(*place));\n"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProcessSomebodyElseStartsDuringTheStartIsNotTheProgram$",
        guards="a process somebody starts beside a slow hook is not recorded as ours",
    ),
    Mutation(
        mutation_id="program-cut-record-is-made-again",
        path="src/program.cpp",
        find=("      again.add(record_start(place));\n"),
        replace="",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartTmuxCutShortIsAskedAgainAndLeavesNoPaneBehind$",
        guards="a command line tmux had no time to record is recorded again",
    ),
    Mutation(
        mutation_id="program-start-asks-past-an-empty-name",
        path="src/program.cpp",
        find="const bool unnamed =\n        answer.failure.has_value() &&",
        replace="const bool unnamed =\n        attempt == 0 &&",
        target="libtmux_program_test",
        test_regex=(
            r"^libtmux[.]program[.]ProgramRun[.]"
            r"(AStartTmuxCutShortIsAskedAgainAndLeavesNoPaneBehind|AStartThatTmuxDidNotRecordIsNotHandedOut)$"
        ),
        guards="a start tmux had no time for is asked for again or reported as that",
    ),
    Mutation(
        mutation_id="program-start-knows-a-process-without-blanks",
        path="src/program.cpp",
        find="static_cast<std::size_t>(*length) <=",
        replace="static_cast<std::size_t>(*length) ==",
        target="libtmux_program_test",
        test_regex=(
            r"^libtmux[.]program[.]ProgramRun[.]"
            r"(AStartTmuxCutShortIsAskedAgainAndLeavesNoPaneBehind|AStartThatTmuxDidNotRecordIsNotHandedOut)$"
        ),
        guards="a process id tmux had no time to pad is not read as a replacement",
    ),
    Mutation(
        mutation_id="program-cut-answer-is-not-read",
        path="src/program.cpp",
        find="const std::size_t end = output.find(closing);",
        replace=(
            "std::size_t end = closing.empty() ? 1U : 0U;\n"
            "  for (std::size_t field = 0;\n"
            "       field < fields && end != std::string_view::npos;\n"
            "       ++field) {\n"
            "    end = output.find(kFormatSeparator, end);\n"
            "    if (end != std::string_view::npos) {\n"
            "      end += kFormatSeparator.size();\n"
            "    }\n"
            "  }"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AStartTmuxCutShortIsAskedAgainAndLeavesNoPaneBehind$",
        guards="a record tmux cut short is not completed from the next line",
    ),
    Mutation(
        mutation_id="program-cut-answer-beside-a-failed-hook",
        path="src/program.cpp",
        find="answer.failure.has_value() && !begun ?",
        replace='answer.failure.has_value() && place.mark != (begun ? "1" : "") ?',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AHookThatFailsDoesNotHideThatAnAnswerWasCutShort$",
        guards="a hook that fails does not hide that tmux cut its answer short",
    ),
    Mutation(
        mutation_id="program-empty-answer-beside-a-failed-hook",
        path="src/program.cpp",
        find="(seen.error().kind == FailureKind::refused &&",
        replace="(seen.error().kind == FailureKind::cancelled &&",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AHookThatFailsDoesNotHideThatAnAnswerWasCutShort$",
        guards="an answer with nothing in it is asked for again beside a failed hook",
    ),
    Mutation(
        mutation_id="program-cut-pane-beside-a-failed-hook",
        path="src/program.cpp",
        find=(
            "    return unexpected(cut_short(place.pane));\n"
            "  }\n"
            "  std::string_view& shown"
        ),
        replace=(
            "    return unexpected(answer.failure.value_or(cut_short(place.pane)));\n"
            "  }\n"
            "  std::string_view& shown"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AHookThatFailsDoesNotHideThatAnAnswerWasCutShort$",
        guards="a start asks again for a pane tmux had no time to describe",
    ),
    Mutation(
        mutation_id="program-wait-outlasts-a-cut-answer",
        path="src/program.cpp",
        find="if (!current.has_value() && !is_cut_short(current.error())) {",
        replace="if (!current.has_value()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AnAnswerTmuxCutShortIsAskedAgainAndNeverReadAsAStatus$",
        guards="a wait goes on after an answer tmux gave up on",
    ),
    Mutation(
        mutation_id="program-close-removes-its-pane",
        path="src/program.cpp",
        find="'kill-window -t ",
        replace="'has-session -t ",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.](ClosingRemovesThePaneAndLeavesOtherSessionsAlone|TheOwnerClosesItAndAMoveHandsItOn)$",
        guards="closing a program, or dropping its owner, removes the pane it ran in",
    ),
    Mutation(
        mutation_id="program-failed-close-stays-owned",
        path="src/program.cpp",
        find="still.error().kind == FailureKind::missing ||",
        replace="!still.error().diagnostic.empty() ||",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AFailedCloseKeepsThePaneOwned$",
        guards="a close tmux did not carry out leaves the pane owned, so the "
        "call can be made again",
    ),
    Mutation(
        mutation_id="program-close-removes-only-its-program",
        path="src/program.cpp",
        find="origin_->holds(),",
        replace='only_if(origin_->place, "1", "1"),',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProcessSomebodyElseStartedInThePaneOutlivesTheOwner$",
        guards="closing leaves the pane when somebody else's process is in it",
    ),
    Mutation(
        mutation_id="program-close-outlasts-a-cut-answer",
        path="src/program.cpp",
        find="if (!ours(*still)) {",
        replace="if (!ours(*still) || !still->server.empty()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]ACloseTmuxCutShortIsAskedAgain$",
        guards="a close tmux ran out of time for does not give up the program's pane",
    ),
    Mutation(
        mutation_id="program-close-names-its-server",
        path="src/program.cpp",
        find='format += "," + place.pane + " " + place.server + " ";',
        replace='format += "," + place.pane + " #{pid} ";',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]APaneOfAnotherServerIsNotTakenForTheProgram$",
        guards="closing does not remove a pane that another server gave the same id",
    ),
    Mutation(
        mutation_id="program-close-after-its-server-ended",
        path="src/program.cpp",
        find='"no server running on "',
        replace='"no such server on "',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AServerThatEndedLeavesNothingToClose$",
        guards="a program whose tmux server has ended can be closed",
    ),
    Mutation(
        mutation_id="program-close-waits-for-no-hook",
        path="src/program.cpp",
        find="'#{==:#{window_panes},1}'",
        replace="'#{==:#{window_panes},none}'",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]ACallThatRunsOutOfTimeLeavesTheUsersServerRunning$",
        guards="a close cut off beside a user's hook does not end a tmux server",
    ),
    Mutation(
        mutation_id="program-moved-into-itself-stays-open",
        path="src/program.cpp",
        find="if (this != &other) {",
        replace="if (!pane_.id().str().empty()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]TheOwnerClosesItAndAMoveHandsItOn$",
        guards="a program assigned to itself keeps its pane",
    ),
    Mutation(
        mutation_id="program-needs-the-registry-release",
        path="src/program.cpp",
        find="detail::refuse_before(*backend_, owned.since.version,",
        replace="detail::refuse_before(*backend_, Version{},",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRefusal[.]"
        r"AnOlderDaemonIsRefusedAndNothingIsMade$",
        guards="a tmux that can close a pane with its program's output unread "
        "is refused before a pane is made",
    ),
    Mutation(
        mutation_id="program-signal-job-is-waited-for",
        path="src/program.cpp",
        find='const std::string job{"if-shell -t " + pane',
        replace='const std::string job{"if-shell -b -t " + pane',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"TerminatingWaitsForTheJobThatSignals$",
        guards="a signal has been sent when terminate() returns",
    ),
    Mutation(
        mutation_id="program-failed-signal-is-reported",
        path="src/program.cpp",
        find=(
            'const std::string job{"if-shell -t " + pane + " -- \'" + command +'
            " \"' '' \" +\n"
            '                          "\'display-message -p " + '
            'std::string{kNotSignalled} + "\'"};'
        ),
        replace=(
            'const std::string job{"if-shell -t " + pane + " -- \'" + command +'
            " \"' '' ''\"};"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]ASignalThatCouldNotBeSentIsReported$",
        guards="a signal that nothing was sent is a failure",
    ),
    Mutation(
        mutation_id="program-failed-signal-spares-the-server",
        path="src/program.cpp",
        find=('"\'display-message -p " + std::string{kNotSignalled} + "\'"};'),
        replace='"\'" + std::string{kNotSignalled} + "\'"};',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]ACallThatRunsOutOfTimeLeavesTheUsersServerRunning$",
        guards="a signal job that fails late does not end a tmux server before 3.8",
    ),
    Mutation(
        mutation_id="program-signal-names-its-pane-and-process",
        path="src/program.cpp",
        find=(
            '    const std::string job{"if-shell -t " + pane + " -- \'" + command +'
            " \"' '' \" +\n"
            '                          "\'display-message -p " + '
            'std::string{kNotSignalled} + "\'"};\n'
            "    const auto asked = ask(*origin_->place.backend,\n"
            '                           {"if-shell", "-F", "-t", pane, "--",\n'
            '                            "#{==:" + origin_->signalled(shown) + "," +'
            ' process + "}",\n'
            '                            job, "display-message -p " +'
            " std::string{kNotSignalled}});"
        ),
        replace=(
            '    const std::string job{"if-shell -t " + pane + " -- \'kill -s " +\n'
            '                          std::string{kill_name(signal)} + " #{pane_pid}"'
            " + \"' '' \" +\n"
            '                          "\'display-message -p " + '
            'std::string{kNotSignalled} + "\'"};\n'
            "    const auto asked = ask(*origin_->place.backend,\n"
            '                           {"if-shell", "-F", "-t", pane, "--", "1",\n'
            '                            job, "display-message -p " +'
            " std::string{kNotSignalled}});"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"(TerminatingAProgramWhosePaneIsGoneSignalsNothingElse"
        r"|AProcessSomebodyElseStartedInThePaneIsNotSignalled)$",
        guards="terminating signals the process this started in the pane this "
        "made, not whatever tmux finds at a target that has gone or been "
        "respawned",
    ),
    Mutation(
        mutation_id="program-signal-checks-format-before-job",
        path="src/program.cpp",
        find='"#{==:" + origin_->signalled(shown) + "," + process + "}"',
        replace='"1"',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"TerminateFailsWhenTmuxDropsTheSignalFormat$",
        guards="an empty format expansion from tmux does not cause terminate() "
        "to report success",
    ),
    Mutation(
        mutation_id="program-end-needs-no-dead-pane",
        path="src/program.cpp",
        find='if (seen.dead == "0" && !over) {',
        replace='if (seen.dead == "0") {',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProcessLeftOnTheTerminalDoesNotHideTheEnd$",
        guards="a program that ended is not read as running while another process "
        "holds its terminal",
    ),
    Mutation(
        mutation_id="program-wait-lets-tmux-read-the-rest",
        path="src/program.cpp",
        find="if (last.expired()) {",
        replace="if (rest.has_value()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProcessLeftOnTheTerminalDoesNotHideTheEnd$",
        guards="a wait that ends with the terminal open gives tmux the time to read "
        "the last output",
    ),
    Mutation(
        mutation_id="program-wait-stops-beside-a-writer",
        path="src/program.cpp",
        find="if (last.expired()) {",
        replace="if (last.expired() && known->running()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProcessThatNeverStopsWritingDoesNotHoldUpTheWait$",
        guards="a process that goes on writing does not hold up the wait",
    ),
    Mutation(
        mutation_id="program-wait-keeps-a-known-end",
        path="src/program.cpp",
        find=(
            "return known.has_value() ? *known : std::move(current);\n"
            "    }\n"
            "    if (current.has_value()"
        ),
        replace="return current;\n    }\n    if (current.has_value()",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AnEndThatWasReadIsReportedWhateverComesNext$",
        guards="an end the wait has read is reported when the pane goes, changes "
        "hands or is not answered for",
    ),
    Mutation(
        mutation_id="program-deadline-keeps-a-known-end",
        path="src/program.cpp",
        find=(
            "return known.has_value() ? *known : std::move(current);\n"
            "    }\n"
            "    std::this_thread"
        ),
        replace="return current;\n    }\n    std::this_thread",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AnEndThatWasReadIsReportedWhateverComesNext$",
        guards="an end the wait has read is reported when its deadline passes "
        "after an answer tmux cut short",
    ),
    Mutation(
        mutation_id="program-wait-lets-a-pipe-finish",
        path="src/program.cpp",
        find='piped = seen->pipe == "1";',
        replace='piped = seen->pipe == "none";',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AUsersPipeGetsTheWholeOutput$",
        guards="a log a user's pipe is still writing is not cut off by the close",
    ),
    Mutation(
        mutation_id="program-signal-needs-a-running-program",
        path="src/program.cpp",
        find='" #{pane_dead_status}#{pane_dead_signal},"',
        replace='" ,"',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProgramThatHasEndedIsNotSignalledByItsNumber$",
        guards="the number of a program that has ended, which tmux 3.7 still "
        "prints, is not signalled",
    ),
    Mutation(
        mutation_id="program-signal-needs-no-terminal",
        path="src/program.cpp",
        find="    if (seen->process.empty()) {",
        replace="    if (seen->process.empty() && attempt > kAttempts) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProgramThatClosedItsTerminalIsStillReadAndSignalled$",
        guards="a live program that closed its terminal is signalled, though "
        "tmux 3.8 prints no process id for it",
    ),
    Mutation(
        mutation_id="program-signal-needs-the-servers-child",
        path="src/program.cpp",
        find='      command = "test \\"$(ps -o ppid= -p " + process + ")\\" -eq " +',
        replace='      command = "test " +',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProcessThatIsNotTheServersIsNotSignalledForAnEmptyPane$",
        guards="a process id tmux no longer prints is signalled only while the "
        "process is a child of the tmux server",
    ),
    Mutation(
        mutation_id="program-signal-needs-an-open-owner",
        path="src/program.cpp",
        find="  if (!open_) {\n    return unexpected(",
        replace="  if (pane.empty()) {\n    return unexpected(",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AClosedOrMovedFromOwnerSignalsNothing$",
        guards="an owner that was closed or moved from does not signal the "
        "program another owner now holds",
    ),
    Mutation(
        mutation_id="program-status-names-its-process",
        path="src/program.cpp",
        find='"},#{?#{pane_pid}," +',
        replace='"},#{?0," +',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProcessSomebodyElseStartedInThePaneOutlivesTheOwner$",
        guards="the same command line started again is another process while it runs",
    ),
    Mutation(
        mutation_id="program-status-names-its-command",
        path="src/program.cpp",
        find=(
            '#{==:#{" + std::string{kOption} + "},#{?#{pane_pid}," + '
            "kept(mark.size()) +\n"
            '         "#{p10:pane_pid}," + kept(mark.size() + kProcessWidth) +\n'
            '         "}#{pane_start_command}}}"'
        ),
        replace=(
            '#{==:" + kept(mark.size() + kProcessWidth) + ",#{?#{pane_pid}," + '
            "kept(mark.size()) +\n"
            '         "#{p10:pane_pid}," + kept(mark.size() + kProcessWidth) +\n'
            '         "}}}"'
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AReplacementWithNoProcessIdIsNotReadAsTheProgram$",
        guards="a replacement whose process tmux does not show is not the program",
    ),
    Mutation(
        mutation_id="program-replaced-stays-replaced",
        path="src/program.cpp",
        find=("      lost_ = replaced(place, process, now);\n"),
        replace=("      return replaced(place, process, now);\n"),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AProgramThatWasReplacedStaysReplaced$",
        guards="a program that was replaced is not read from the same pane later",
    ),
    Mutation(
        mutation_id="program-status-notices-an-emptied-pane",
        path="src/program.cpp",
        find='"#{&&:#{?#{pane_tty},1,0},',
        replace='"#{&&:1,',
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]APaneThatNamesNoTerminalNoLongerHoldsTheProgram$",
        guards="a pane somebody emptied is not read as the program",
    ),
    Mutation(
        mutation_id="program-capture-names-its-process",
        path="src/program.cpp",
        find="  if (const auto seen = origin_->seen(); !seen.has_value()) {\n"
        "    return unexpected(seen.error());\n  }\n  return screen;",
        replace="  return screen;",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AProcessSomebodyElseStartedInThePaneIsNotReadAsTheProgram$",
        guards="capture() does not hand back the screen of a process somebody "
        "else started in the pane",
    ),
    Mutation(
        mutation_id="program-throwing-observer-cleans-up",
        path="src/program.cpp",
        find="      if (owned_place.has_value()) {",
        replace="      if (false && owned_place.has_value()) {",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]"
        r"AThrowingObserverLeavesNoPaneBehind$",
        guards="a throwing CommandObserver during start removes the pane it made",
    ),
    Mutation(
        mutation_id="program-capture-gone-pane-is-missing",
        path="src/program.cpp",
        find=(
            "    if (screen.error().kind == FailureKind::refused) {\n"
            "      if (const auto seen = origin_->seen(); !seen.has_value()) {\n"
            "        return unexpected(seen.error());\n"
            "      }\n"
            "    }\n"
        ),
        replace="",
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]CaptureOnAGonePaneIsMissing$",
        guards="capture() on a gone pane reports FailureKind::missing",
    ),
    Mutation(
        mutation_id="program-capture-asks-after-the-screen",
        path="src/program.cpp",
        find=(
            "  auto screen = pane_.capture(std::move(options));\n"
            "  if (!screen.has_value()) {\n"
            "    if (screen.error().kind == FailureKind::refused) {\n"
            "      if (const auto seen = origin_->seen(); !seen.has_value()) {\n"
            "        return unexpected(seen.error());\n"
            "      }\n"
            "    }\n"
            "    return screen;\n"
            "  }\n"
        ),
        replace=(
            "  const auto early = origin_->seen();\n"
            "  auto screen = pane_.capture(std::move(options));\n"
            "  if (!screen.has_value() || early.has_value()) {\n"
            "    return screen;\n"
            "  }\n"
        ),
        target="libtmux_program_test",
        test_regex=r"^libtmux[.]program[.]ProgramRun[.]AScreenThatChangedHandsIsNotReturned$",
        guards="a screen read after somebody took the pane over is not the program's",
    ),
)
