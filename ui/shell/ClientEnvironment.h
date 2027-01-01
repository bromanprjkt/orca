#pragma once

#include <QProcessEnvironment>

inline QProcessEnvironment waylandClientEnvironment(const QByteArray &display)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    if (display.isEmpty()) return environment;
    const QStringList privateNames{"QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH", "FONTCONFIG_FILE",
        "ICU_DATA", "QT_QPA_GENERIC_PLUGINS", "QT_QUICK_BACKEND", "QSG_RHI_BACKEND", "QSG_RENDER_LOOP",
        "QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_FONT_DPI",
        "GBM_BACKENDS_PATH", "LIBGL_DRIVERS_PATH", "GBM_BACKEND", "ORCA_KMS_CARD",
        "QT_WAYLAND_HARDWARE_INTEGRATION", "QT_WAYLAND_CLIENT_BUFFER_INTEGRATION",
        "QT_WAYLAND_IGNORE_BIND_DISPLAY", "ORCA_DISPLAY_BACKEND", "ORCA_KEY_DEVICES", "DISPLAY"};
    for (const auto &name : environment.keys()) {
        if (privateNames.contains(name) || name.startsWith("QT_QPA_EGLFS_")
            || name.startsWith("QT_QPA_FB_") || name.startsWith("QT_QPA_EVDEV_")
            || name.startsWith("QT_QPA_LIBINPUT_") || name.startsWith("QT_WAYLAND_SERVER_")
            || (name.startsWith("MOZ_DISABLE_") && name.endsWith("_SANDBOX")))
            environment.remove(name);
    }
    if (environment.value("LD_LIBRARY_PATH").contains("/opt/orca")) environment.remove("LD_LIBRARY_PATH");
    environment.insert("WAYLAND_DISPLAY", QString::fromUtf8(display));
    environment.insert("QT_QPA_PLATFORM", "wayland");
    environment.insert("GDK_BACKEND", "wayland");
    environment.insert("GTK_IM_MODULE", "wayland");
    environment.insert("XDG_SESSION_TYPE", "wayland");
    return environment;
}
