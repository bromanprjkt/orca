# Native UI development

This directory contains the experimental C++20 UI Toolkit and System UI with
a public C API. The
toolkit draws into an ORCA Graphics RGBA surface. System UI uses ORCA Surface
IPC, ORCA Core power readings, and ORCA Runtime process management.

The initial interface provides an unauthenticated preview lock, Home, read-only
battery settings, and separate full-screen Calculator and Terminal processes. The preview
lock displays its authentication limit on screen. It does not protect secrets or
provide a PIN boundary. The compositor owns input focus and the bottom Home
gesture. No radio or audio state is fabricated.

Text currently uses original 5×7 glyphs authored in `toolkit.cpp`. It supports
printable ASCII with distinct lowercase glyphs and has no shaping or Unicode fallback. This is a small initial interface with fixed pages. It does
not preserve the Qt interface's styling, accessibility, animations, or application
catalogue.

## Host build

Use absolute output paths. Build Core, Graphics, Runtime and Surface first.

```sh
BUILD_ROOT=$(mktemp -d /var/tmp/orca-native-ui.XXXXXXXX)
make -C core BUILD_DIR="$BUILD_ROOT/core"
make -C graphics BUILD_DIR="$BUILD_ROOT/graphics"
make -C runtime BUILD_DIR="$BUILD_ROOT/runtime"
make -C graphics/native BUILD_DIR="$BUILD_ROOT/surface"
make -C ui/native BUILD_DIR="$BUILD_ROOT/ui" \
  CORE_DIR="$BUILD_ROOT/core" GRAPHICS_DIR="$BUILD_ROOT/graphics" \
  RUNTIME_DIR="$BUILD_ROOT/runtime" SURFACE_DIR="$BUILD_ROOT/surface"
make -C applications/native BUILD_DIR="$BUILD_ROOT/applications" \
  UI_DIR="$BUILD_ROOT/ui" GRAPHICS_DIR="$BUILD_ROOT/graphics" \
  SURFACE_DIR="$BUILD_ROOT/surface"
```

Cross-compilation uses the same Makefiles with `CXX`, `AR`, `CPPFLAGS`, `CXXFLAGS`
and `LDFLAGS` supplied by the source build. C++ sources disable exceptions and
RTTI, retain errno results at the C API, and own descriptors, mappings, and the
power worker with RAII. Applications remain C consumers and link `libstdc++`.
The build outputs are
`liborca-ui.a`, `orca-system-ui`, and the Calculator and Terminal application bundles.

System UI requires a compositor-inherited descriptor. Starting it as an ordinary
application is rejected. The compositor launches it using `--shell`, passes
`ORCA_SURFACE_FD`, and publishes the private socket through `ORCA_DISPLAY`.
System UI removes the inherited descriptor variable before launching apps.

The default bundle path is `/usr/lib/orca/applications`. The power reader uses
`/sys/class/power_supply`. Development options `--applications` and
`--power-sysfs` select explicit fixture directories. Apps run as the current
identity. Root launch requires `--lab-allow-root`, reserved for an isolated VM.
Terminal always rejects root and has no lab bypass. The initial launcher keeps
one application process. Selecting the other application terminates and reaps
the previous process. Home alone preserves the running application.
The runtime and socket isolation remain experimental. This is not a production
application security boundary.

## Tests

```sh
python3 -B -m unittest discover -s tests/unit -p test_native_ui.py
python3 -B -m unittest discover -s tests/unit -p test_native_surface.py
```

The host integration test runs the actual compositor, System UI, Runtime and
Calculator, injects explicit test input through a pipe, and checks the rendered
RGBA frame. It checks distinct process IDs, touch and key input, arithmetic,
Home, lock, resume, process exit, and honest available or absent power data.
`ORCA_NATIVE_UI_EVIDENCE` selects a directory for retained build and process logs.
Surface tests check descriptor consumption on failed adoption, repeated invalid
configuration packets, and descriptor and mmap ownership across moves and scope
exit.

Markers `ORCA_NATIVE_SYSTEM_UI frame=locked`, `frame=home`, `frame=settings`,
`ORCA_NATIVE_APP_READY` and `ORCA_NATIVE_CALCULATOR` follow successful real
surface presentation. They support CI evidence and do not prove physical display
operation or GPU acceleration. The host test uses a headless output file.

The VM lab starts the fbdev compositor with `--tty /dev/tty0` to keep fbcon's
cursor and text from overwriting its frames. This explicit option checks the
console device, saves its mode, selects KD_GRAPHICS and restores the saved mode
on cleanup. The Topaz session helper already owns that console transition.
Headless output rejects this option and host tests never access a real console.
The ARM64 screenshot harness waits for the expected page pixels within a bounded
deadline, including the rendered Calculator result. Serial frame markers can
precede deferred framebuffer updates.

Evdev discovery reads the advertised absolute-axis bitmap before selecting a
complete multitouch or single-touch coordinate pair. EVIOCGABS may return an
empty record successfully for an unsupported axis. Advertised coordinate pairs
require increasing ranges. Relative pointers and keyboards can have no absolute
coordinates. Host fixtures cover discovery and actual input translation without
opening a hardware device.

For a 720×1600 canvas, tap centers are Open `(360,1118)`, Calculator `(360,585)`,
Settings `(360,721)`, Terminal `(360,857)` and Lock or Home `(360,1468)`. A bottom gesture at
`(360,1595)` returns to Home.
