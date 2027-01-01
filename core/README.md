# ORCA Core

Power telemetry is implemented in Rust with the version 1 C ABI declared in
`framework/include/orca/power.h`. The `orca-power` diagnostic remains a C
consumer. No Cargo packages are used.

Build with a Rust compiler and C compiler for the same Linux target. The
Makefile accepts `RUSTC`, `RUSTFLAGS`, `RUST_TARGET`, `CC`, `CFLAGS`, `LDFLAGS`
and `RUST_LINK_LIBS`. An empty `RUST_TARGET` selects the Rust compiler host.
ARM64 builds set `RUST_TARGET=aarch64-unknown-linux-musl` with the matching
source-built musl C toolchain.

The archive contains the Rust standard library. Rust 1.99.1 on the Linux
x86_64 GNU host reports `-lgcc_s -lutil -lrt -lpthread -lm -ldl -lc` through
`--print native-static-libs`. `RUST_LINK_LIBS` defaults to
`-lutil -lrt -lpthread -lm -ldl`, while the C compiler supplies libgcc and libc.
C and C++ consumers use these libraries after the archive. Cross builds can
override `RUST_LINK_LIBS` for their target toolchain. `liborca-core.so` is an
additional host test target for the Python ctypes tests.

Rust is built with `panic=abort` to prevent unwinding through the C ABI. An
unexpected Rust panic terminates the calling process. Ordinary filesystem
errors return negative Linux errno values and leave a cleared snapshot.

The small libc interface covers directory iteration, `openat` and thread-local
errno. Its supported ABI is Linux LP64 on x86_64 and AArch64 with glibc or musl.
The directory record prefix matches `struct dirent` in musl's
`arch/generic/bits/dirent.h` and glibc's `bits/dirent.h`. Only the returned record
length is borrowed, capped at 256 name bytes. File descriptors are owned by
Rust `File` or the directory wrapper.

The open flags follow Linux `asm-generic/fcntl.h` and the AArch64 overrides in
`arch/arm64/include/uapi/asm/fcntl.h`. `O_DIRECTORY` and `O_NOFOLLOW` have separate
values for each architecture. Filesystem access remains relative to the opened
inventory directory, follows sysfs class links and refuses attribute links or
special files.

Host checks cover the C and C++ ABI, bounded filesystem fixtures and the C CLI.
They do not establish ARM64 execution or physical power telemetry.
