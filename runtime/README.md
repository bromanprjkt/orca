# Native application runtime

The runtime implements the experimental C ABI in
`framework/include/orca/application.h`. `application.rs` parses bounded metadata,
prepares literal argument and environment vectors, owns pinned descriptors, and
tracks each child through a pidfd. It uses fixed arrays and one fallible libc
allocation for the opaque process handle. No external Rust crates are required.

`platform.c` adapts libc structures and Linux constants. It provides descriptor,
signal, poll and wait operations. The child remains in C from `fork()` through
`execveat()`, using the vectors prepared before the fork. This path resets signal
state, establishes the session and working directory, maps descriptors, applies
the existing resource limits and reports setup errors through a close-on-exec
pipe. The account-wide `RLIMIT_NPROC` remains inherited.

Build the host library with `make -C runtime BUILD_DIR=/var/tmp/orca-runtime`.
`RUSTC` selects the compiler and `RUST_TARGET` selects an optional target triple.
Cross compilation also requires the matching C compiler and archiver through
`CC` and `AR`. The Makefile enforces Rust edition 2021, position-independent
code and `panic=abort`. The library uses Rust's standard panic runtime, shared
with ORCA Core when linked together. An internal panic terminates the process
without unwinding across the C ABI. Static C/C++ consumers link with
`-ldl -lpthread -lm` through `RUST_LINK_LIBS`. The library exposes the same seven
application functions and requires callers to serialize handle access and own
child reaping.

Run the host contract tests with
`python3 -B -m unittest discover -s tests/unit -p test_native_runtime.py`. They
exercise the C ABI, real child processes, pidfd signaling, bounded waits,
environment filtering, descriptor ownership and the C++ consumer. Host results
do not establish ARM64 execution, application sandboxing or physical-device
behavior.
