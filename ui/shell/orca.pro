QT += quick qml dbus waylandcompositor
HEADERS += ZoneClock.h MobileRadio.h Fingerprint.h DisplayBrightness.h
CONFIG += c++17
TARGET = orca-shell
HEADERS += SystemInfo.h Battery.h Connectivity.h CpuAffinity.h DeviceKeys.h FrameTiming.h Inventory.h Memory.h PackageOps.h Terminal.h ScreenLock.h AppServices.h WaylandHost.h ClientEnvironment.h
RESOURCES += shell.qrc
contains(CONFIG, check_ui) {
    QT += testlib
    TARGET = orca-shell-test
    SOURCES += ../../tests/ui/shell_test.cpp
} else {
    SOURCES += main.cpp
}
