# Initial native application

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
