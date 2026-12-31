#pragma once

#include <QFile>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QStringList>
#include <QVariantMap>
#if QT_CONFIG(opengl)
#include <QOpenGLContext>
#endif
#include <atomic>
#include <memory>
#include <sys/utsname.h>

// Read only public model/build fields. Never expose a serial, fingerprint or the kernel command line.
namespace SystemInfo {
inline QVariantMap graphicsStatus(const QString &api, const QString &vendor = {},
                                  const QString &renderer = {}, const QString &version = {})
{
    const auto clean = [](QString text) {
        return text.remove(QRegularExpression(QStringLiteral("[\\p{Cc}\\p{Cf}]"))).left(160).simplified();
    };
    const auto name = clean(renderer);
    const auto lower = name.toLower();
    const bool cpu = api == "software" || lower.contains("llvmpipe") || lower.contains("softpipe")
        || lower.contains("swrast") || lower.contains("software rasterizer")
        || lower.contains("swiftshader") || lower.contains("lavapipe");
    return {{"api", api}, {"vendor", clean(vendor)}, {"renderer", name}, {"version", clean(version)},
            {"acceleration", cpu ? "cpu" : "unknown"},
            {"message", cpu ? QObject::tr("Rendering CPU. Akselerasi GPU tidak digunakan.")
                            : QObject::tr("Akselerasi GPU belum diverifikasi pada target.")}};
}

inline void observeGraphics(QQuickWindow *window)
{
    window->setProperty("graphicsInfo", graphicsStatus(QStringLiteral("unknown")));
    const auto platform = QGuiApplication::platformName();
    const auto presentation = QString::fromLatin1(qgetenv("ORCA_DISPLAY_BACKEND").left(32))
        .remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")));
    const auto refresh = window->screen() ? window->screen()->refreshRate() : 0.0;
    const auto pending = std::make_shared<std::atomic_bool>(true);
    QObject::connect(window, &QQuickWindow::beforeRendering, window, [window, platform, presentation, refresh, pending] {
        if (!pending->exchange(false)) return;
        const auto api = window->rendererInterface()->graphicsApi();
        const auto name = api == QSGRendererInterface::OpenGL ? QStringLiteral("OpenGL")
                        : api == QSGRendererInterface::Vulkan ? QStringLiteral("Vulkan")
                        : api == QSGRendererInterface::Software ? QStringLiteral("software")
                        : QStringLiteral("unknown");
        QString vendor, renderer, version;
#if QT_CONFIG(opengl)
        if (api == QSGRendererInterface::OpenGL) {
            // The scene graph's GL context is current on this render thread.
            auto *context = QOpenGLContext::currentContext();
            using GetString = const unsigned char *(*)(unsigned int);
            const auto getString = context ? reinterpret_cast<GetString>(context->getProcAddress("glGetString")) : nullptr;
            if (getString) {
                const auto text = [getString](unsigned int field) {
                    const auto *value = getString(field);
                    return value ? QString::fromLatin1(reinterpret_cast<const char *>(value)) : QString{};
                };
                vendor = text(0x1f00); renderer = text(0x1f01); version = text(0x1f02);
            }
        }
#endif
        auto info = graphicsStatus(name, vendor, renderer, version);
        info["platform"] = platform;
        info["presentation"] = presentation;
        qInfo("ORCA graphics: Qt Quick %s, reported refresh %.2f Hz, presentation %s, platform %s",
              qPrintable(name), refresh, qPrintable(presentation), qPrintable(platform));
        if (!renderer.isEmpty())
            qInfo("ORCA graphics: GL vendor %s, renderer %s, version %s", qPrintable(info["vendor"].toString()),
                  qPrintable(info["renderer"].toString()), qPrintable(info["version"].toString()));
        QMetaObject::invokeMethod(window, [window, info] { window->setProperty("graphicsInfo", info); }, Qt::QueuedConnection);
    }, Qt::DirectConnection);
    QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, window, [window, pending] {
        *pending = true;
        window->setProperty("graphicsInfo", graphicsStatus(QStringLiteral("unknown")));
    });
}

inline QString read(const QString &path, int limit = 256)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(limit + 1);
    if (bytes.size() > limit)
        return {};
    return QString::fromUtf8(bytes).trimmed();
}

inline QString firstProperty(const QString &root, const QStringList &paths, const QString &name)
{
    for (const auto &path : paths) {
        const QStringList lines = read(root + path, 131072).split('\n');
        for (const auto &line : lines) {
            if (!line.startsWith(name + '='))
                continue;
            auto value = line.mid(name.size() + 1).trimmed();
            if (value.length() >= 2 && value.startsWith('"') && value.endsWith('"'))
                value = value.mid(1, value.length() - 2);
            if (!value.isEmpty() && value.size() <= 128 && !value.contains(QChar::Null))
                return value;
        }
    }
    return {};
}

inline QVariantMap collect(const QString &root = {})
{
    const auto field = [&root](const QStringList &paths) {
        for (const auto &path : paths) {
            auto value = read(root + path).section(QChar::Null, 0, 0).simplified();
            if (!value.isEmpty() && value != "Not Specified" && value != "Default string"
                && value != "To Be Filled By O.E.M.")
                return value;
        }
        return QString();
    };
    const QStringList props = {"/product/etc/build.prop", "/system/build.prop", "/vendor/build.prop",
                               "/vendor/etc/build.prop"};
    const auto property = [&](const QString &name) { return firstProperty(root, props, name); };
    const QString dt = "/sys/firmware/devicetree/base/";
    const auto compatible = field({dt + "compatible", "/proc/device-tree/compatible"});
    const bool virt = compatible == "linux,dummy-virt";
    auto model = field({dt + "model", "/proc/device-tree/model", "/sys/class/dmi/id/product_name"});
    auto board = field({dt + "qcom,board-platform", "/sys/class/dmi/id/board_name"});
    auto soc = field({"/sys/devices/soc0/machine", "/sys/bus/soc/devices/soc0/machine"});
    if (virt) {
        if (model.isEmpty() || model == compatible)
            model = "QEMU virt";
        board = compatible;
    } else {
        auto product = property("ro.product.model");
        if (product.isEmpty())
            product = property("ro.product.product.model");
        if (product.isEmpty())
            product = property("ro.product.vendor.model");
        if (!product.isEmpty())
            model = product;
        if (board.isEmpty())
            board = property("ro.board.platform");
        if (board.isEmpty()) {
            for (const auto &path : {dt + "compatible", QStringLiteral("/proc/device-tree/compatible")}) {
                const auto list = read(root + path).split(QChar::Null);
                if (list.contains("qcom,bengal")) {
                    board = "bengal";
                    break;
                }
            }
        }
        if (board.isEmpty())
            board = compatible;
        if (soc.isEmpty())
            soc = property("ro.soc.model");
    }
    struct utsname os {};
    const bool known = uname(&os) == 0;
    QString shellBuild;
#ifdef ORCA_BUILD_ID
    shellBuild = QStringLiteral(QT_STRINGIFY(ORCA_BUILD_ID));
#endif
    return {{"model", model}, {"board", board}, {"soc", soc},
            {"kernel", known ? QString::fromLocal8Bit(os.sysname) + ' ' + QString::fromLocal8Bit(os.release) : QString()},
            {"arch", known ? QString::fromLocal8Bit(os.machine) : QString()},
            {"os", firstProperty(root, {"/etc/os-release", "/usr/lib/os-release"}, "PRETTY_NAME")},
            {"version", field({"/etc/orca-release"})}, {"build", shellBuild},
            {"qt", QString::fromLatin1(qVersion())}, {"bootLog", read(root + "/run/orca/boot.log", 4096)},
            {"cpuOnline", field({"/sys/devices/system/cpu/online"})},
            {"cpuPossible", field({"/sys/devices/system/cpu/possible"})},
            {"debugStatus", read(root + "/run/orca/device-status", 4096)},
            {"inputStatus", read(root + "/run/orca/input-status", 512)}};
}
} // namespace SystemInfo
