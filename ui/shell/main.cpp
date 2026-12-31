#include "AppServices.h"
#include "Battery.h"
#include "Connectivity.h"
#include "CpuAffinity.h"
#include "DeviceKeys.h"
#include "DisplayBrightness.h"
#include "FrameTiming.h"
#include "SystemInfo.h"
#include "Inventory.h"
#include "ScreenLock.h"
#include "ZoneClock.h"
#include "Memory.h"
#include "PackageOps.h"
#include "Terminal.h"
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QLibrary>
#include <csignal>
#ifdef ORCA_TOPAZ_GPU
#include "TopazDisplay.h"
#endif

int main(int argc, char **argv)
{
#ifdef ORCA_TOPAZ_GPU
    TopazDisplay display;
    const bool adreno = qgetenv("ORCA_DISPLAY_BACKEND") == "adreno-simpledrm";
    if (adreno) {
        // Bound initialization even if the EGL platform plugin never returns.
        alarm(20);
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(3, 0);
        QSurfaceFormat::setDefaultFormat(format);
    }
#endif
    QGuiApplication app(argc, argv);
    app.setOrganizationName("ORCA");
    app.setApplicationName("ORCA Shell");
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"boot", "Show the boot screen during startup"});
    parser.addOption({"performance-cores", "Use the highest scheduler-capacity CPUs allowed to the GUI thread"});
    parser.addOption({"preview-network", "Enable the isolated QEMU virtual Ethernet control"});
    parser.addOption({"terminal", "Enable local commands on this computer as the current user"});
    parser.addOption({"files", "Directory to browse", "path",
                      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)});
    parser.addOption({"database", "Alpine installed database", "path", "/lib/apk/db/installed"});
    parser.addOption({"package-root", "Manage an offline, disposable Alpine ARM64 tree", "path"});
    parser.process(app);
    if (parser.isSet("performance-cores")) CpuAffinity::apply();
    if (parser.isSet("terminal") && geteuid() == 0) {
        qCritical("Terminal requires a non-root user.");
        return 1;
    }
    const auto root = PackageOps::packageRoot(parser.value("package-root"));
    const auto apk = root.isEmpty() ? QString{} : QStandardPaths::findExecutable("apk");
    if (parser.isSet("package-root") && (geteuid() == 0 || parser.isSet("database")
                                         || root.isEmpty() || apk.isEmpty())) {
        qCritical("Use --package-root with a writable Alpine copy and apk as a regular user, without --database.");
        return 1;
    }
    Battery battery;
    const bool previewNetwork = parser.isSet("preview-network");
    if (previewNetwork)
        std::signal(SIGPIPE, SIG_IGN);
    Connectivity connectivity(previewNetwork ? QStringLiteral("/run/orca-network") : QString{});
    if (!parser.isSet("files") && !parser.value("files").isEmpty())
        QDir().mkpath(parser.value("files"));
    Inventory inventory(parser.value("files"), root.isEmpty() ? parser.value("database")
                                                            : root + "/lib/apk/db/installed");
    AppServices services(inventory);
    Memory memory;
    PackageOps packages(60000, apk, root);
    Terminal terminal;
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    ScreenLock screenLock(config.isEmpty() ? QString{} : config + "/security", 180000, QFile::exists("/etc/orca-topaz"));
    // Install the lock before any QML window can show a first frame.
    screenLock.lock();
    ZoneClock zones;
    app.installEventFilter(&screenLock);
    const auto platform = QGuiApplication::platformName();
    DeviceKeys deviceKeys(platform == "linuxfb" || platform == "eglfs", qEnvironmentVariable("ORCA_KEY_DEVICES"));
    DisplayBrightness displayBrightness(platform == "linuxfb" || platform == "eglfs");
    QObject::connect(&deviceKeys, &DeviceKeys::powerPressed, &screenLock, &ScreenLock::toggleScreen);
    app.installEventFilter(&deviceKeys);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &screenLock,
                     [&screenLock](Qt::ApplicationState state) {
        if (state == Qt::ApplicationSuspended || state == Qt::ApplicationHidden) screenLock.lock();
    });
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"systemInfo", SystemInfo::collect()},
                                 {"zones", QVariant::fromValue(&zones)},
                                 {"booting", parser.isSet("boot")},
                                 {"inventory", QVariant::fromValue(&inventory)},
                                 {"battery", QVariant::fromValue(&battery)},
                                 {"screenLock", QVariant::fromValue(&screenLock)},
                                 {"deviceKeys", QVariant::fromValue(&deviceKeys)},
                                 {"displayBrightness", QVariant::fromValue(&displayBrightness)},
                                 {"appServices", QVariant::fromValue(&services)},
                                 {"connectivity", QVariant::fromValue(&connectivity)},
                                 {"memory", QVariant::fromValue(&memory)},
                                 {"packageOps", QVariant::fromValue(root.isEmpty() ? nullptr : &packages)},
                                 {"terminal", QVariant::fromValue(parser.isSet("terminal") ? &terminal : nullptr)}});
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
#ifdef ORCA_TOPAZ_GPU
        if (adreno) display.attach(window);
#endif
        window->setProperty("frameTiming", QVariant::fromValue(new FrameTiming(window)));
        const auto refresh = window->screen() ? window->screen()->refreshRate() : 0.0;
        QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window, [window, refresh] {
            const auto api = window->rendererInterface()->graphicsApi();
            const char *renderer = api == QSGRendererInterface::OpenGL ? "OpenGL"
                                 : api == QSGRendererInterface::Vulkan ? "Vulkan"
                                 : api == QSGRendererInterface::Software ? "software" : "other";
            qInfo("ORCA graphics: Qt Quick %s, reported refresh %.2f Hz, presentation %s",
                  renderer, refresh, qgetenv("ORCA_DISPLAY_BACKEND").left(32).constData());
            if (api == QSGRendererInterface::OpenGL) {
                // Query the active GLES implementation on the render thread.
                // Loading is conditional so the CPU-only payload stays unchanged.
                QLibrary gles(QStringLiteral("GLESv2"), 2);
                using GetString = const unsigned char *(*)(unsigned int);
                const auto getString = reinterpret_cast<GetString>(gles.resolve("glGetString"));
                if (getString) {
                    const auto text = [getString](unsigned int field) {
                        const auto *value = getString(field);
                        return QByteArray(reinterpret_cast<const char *>(value)).left(160)
                            .replace('\n', ' ').replace('\r', ' ');
                    };
                    qInfo("ORCA graphics: GL vendor %s, renderer %s, version %s",
                          text(0x1f00).constData(), text(0x1f01).constData(), text(0x1f02).constData());
                }
            }
        }, Qt::DirectConnection);
    }
    if (parser.isSet("boot"))
        qInfo("ORCA Qt shell loaded");
    return app.exec();
}
