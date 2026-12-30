QT = core dbus testlib
CONFIG += console c++17 testcase
TARGET = orca-mobile-test
HEADERS += ../../ui/shell/MobileRadio.h ../../ui/shell/Fingerprint.h
SOURCES += mobile_bus.cpp
