#pragma once

#include <QFile>
#include <QStringList>
#include <QVariantMap>
#include <sys/utsname.h>

// Read only public model/build fields. Never expose a serial, fingerprint or the kernel command line.
namespace SystemInfo {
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
