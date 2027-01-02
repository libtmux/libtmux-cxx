program
=======

``Server::run_program`` starts a program from an argument vector in a pane of
its own and returns a move-only ``Program``. It requires tmux 3.7 or newer;
older servers return ``FailureKind::unsupported`` before creating a pane.

For a compiled, executed program, see ``examples/api/run-program.cpp``. For
task-level usage, see ``docs/pages/topics/waiting-and-retry.md``.

Failure kinds by method
-----------------------

.. list-table::
   :header-rows: 1

   * - Method
     - Typical failure kinds
     - Meaning
   * - ``Server::run_program``
     - ``validation``, ``unsupported``, ``missing``, ``refused``, ``timeout``
     - Bad options or NUL bytes; tmux < 3.7 or psmux; pane replaced during start or ``destroy-unattached on``; tmux refused creation; timeout or cut-off record.
   * - ``Program::status``
     - ``missing``, ``refused``, ``timeout``
     - Pane gone or replaced; server gone or malformed status; tmux cut the format short on all retries.
   * - ``Program::wait``
     - ``cancelled``, ``missing``, ``refused``, ``timeout``
     - Cancellation token requested; pane gone or replaced before exit was read; server gone; command timeout. A wait deadline that expires returns ``ProgramState::running`` as a value.
   * - ``Program::capture``
     - ``missing``, ``truncated``, ``refused``, ``timeout``
     - Pane gone or replaced; screen exceeds ``output_limit``; user hook or tmux refused capture; command timeout.
   * - ``Program::terminate``
     - ``missing``, ``refused``, ``timeout``
     - Closed/moved-from owner, or pane gone or replaced; ``kill`` failed or format expansion timed out; command timeout.
   * - ``Program::close``
     - ``refused``, ``timeout``
     - Unable to confirm removal. A gone pane, ended server, or replaced pane succeeds and releases ownership.

Defaults and limits
-------------------

.. list-table::
   :header-rows: 1

   * - Topic
     - Behaviour
   * - Terminal size
     - An absent ``width`` or ``height`` uses tmux's ``default-size`` option (80x24 unless configured otherwise).
   * - ``PATH``
     - tmux replaces ``PATH`` with the unattached client's ``PATH``. Pass an absolute executable path, or invoke ``/usr/bin/env PATH=...``.
   * - Environment visibility
     - Pairs passed in ``environment`` appear in the ``tmux`` client process arguments and in ``tmux show-messages``. Do not pass secrets.
   * - ``poll_interval`` and timeout
     - ``poll_interval`` controls sleep between reads (minimum 1 ms). A stalled read can still take up to the server's command timeout.
   * - ``capture()`` bytes
     - Returns tmux's UTF-8 screen with ``TERM`` interpreted by tmux. Wide and combining characters stay intact; invalid UTF-8 bytes become U+FFFD; CR overwrites the current line; ANSI/VT escapes are stripped unless ``with_escape_sequences`` is requested. Output written just before exit can be dropped from 3.7 onward; resize shrinking drops rows below the cursor.
   * - ``SIGHUP``-ignoring programs
     - ``close()`` and the destructor hang up the terminal without sending ``SIGTERM`` or ``SIGKILL``. Call ``terminate(ProgramSignal::kill)`` and ``wait()`` first if the program must exit.
   * - ``destroy-unattached on``
     - tmux destroys the detached session before ``Server::run_program`` claims it. The call fails with ``FailureKind::missing`` and leaves no pane.
   * - Signal names
     - tmux signal names on macOS and BSDs are handled from tmux source reading and simulated tests on Linux; they have not been run on macOS or BSD.
   * - tmux 3.5 to 3.7c server crash
     - Ending a client (via caller timeout, cancellation, or process exit) while a user hook (such as ``after-display-message``, ``after-capture-pane``, ``after-kill-pane``, or ``command-error``) or ``run-shell`` job still has to print or exit non-zero can end the server. This applies to every command.
   * - Thread safety
     - Const methods may run concurrently across threads. ``close()``, moves, and the destructor change ownership and require exclusive access.
   * - Control transport
     - ``Program`` runs over the subprocess transport; control-transport test coverage is tracked in issue 296.

API reference
-------------

.. doxygenfile:: libtmux/program.hpp
   :project: cxx
