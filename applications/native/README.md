# Initial native applications

Calculator is a separate C process using ORCA UI and ORCA Surface. Its bundle
metadata is `org.orca.calculator/application.conf`. ORCA Runtime reads that
metadata and launches `orca-calculator` without a shell.

The application implements immediate sequential arithmetic, decimal entry,
clear, delete, sign and percent. It does not implement expression precedence or
repeated-equals history. Division by zero and non-finite results display ERROR.
Clear resets that error. Input and formatted result lengths are bounded.

The compositor controls visibility and focus. The application fills the work
area and has no nested desktop window controls. The bottom Home gesture is
handled by the compositor. Linux key codes provide a development keyboard path,
with Escape exiting the app. Unicode input and an input method are unavailable.

The bundle and executable must satisfy ORCA Runtime ownership and permission
checks. Runtime limits and `no_new_privs` apply. Per-application identities,
filesystem isolation, permissions prompts and a production sandbox remain future
work.

## Terminal

Terminal runs a local /bin/sh through a POSIX PTY as the calling regular user.
Both the UI and backend reject root and mismatched real/effective identities.
There is no root opt-in, remote command service or environment-selected shell.
The bundle is org.orca.terminal and its executable is orca-terminal.

The keyboard supplies printable ASCII, Shift, symbols, Tab, arrows, Space,
Backspace, Enter, Ctrl-C and Ctrl-D. The display keeps at most 128 columns and
64 rows, with bounded read and write queues. It uses TERM=dumb and a limited
cursor/erase model. Unicode, scrollback, clipboard and a full VT emulator are
unavailable. Toolkit lowercase glyphs preserve case in shell commands.

The shell receives a new controlling PTY/session, a small environment,
no_new_privs and no inherited app descriptors. Closing Terminal signals its
foreground and discovered session groups, closes the PTY and reaps its direct
child. Cleanup examines at most 4096 proc entries and has a bounded wait.
Deliberately daemonized descendants can escape the session. This terminal
retains the user's file, network and device permissions and is not sandboxed.
No command text or shell output is written to diagnostic logs.

Host tests run the real shell and compositor, inject touch input, check the
rendered result, Ctrl-C/Ctrl-D, descriptor closure and child reaping. ARM64,
emulator and physical results are recorded separately in the integration log.
