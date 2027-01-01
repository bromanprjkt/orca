#include "../../ui/shell/Battery.h"
#include "../../ui/shell/AppServices.h"
#include "../../ui/shell/Connectivity.h"
#include "../../ui/shell/CpuAffinity.h"
#include "../../ui/shell/DeviceKeys.h"
#include "../../ui/shell/DisplayBrightness.h"
#include "../../ui/shell/FrameTiming.h"
#include "../../ui/shell/Inventory.h"
#include "../../ui/shell/Memory.h"
#include "../../ui/shell/SystemInfo.h"
#include "../../ui/shell/PackageOps.h"
#include "../../ui/shell/ScreenLock.h"
#include "../../ui/shell/ZoneClock.h"
#include "../../ui/shell/Terminal.h"
#include "wayland_fixture.h"
#include <QElapsedTimer>
#include <QClipboard>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJSValue>
#include <QMutex>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

class VolumeFixture : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int volumePercent MEMBER value NOTIFY volumeChanged)
    Q_PROPERTY(bool volumeHeld MEMBER held NOTIFY volumeHeldChanged)
    Q_PROPERTY(bool volumeBusy MEMBER busy NOTIFY volumeChanged)
    Q_PROPERTY(QString volumeMessage MEMBER message NOTIFY volumeMessageChanged)
    Q_PROPERTY(QString volumeStatus MEMBER status NOTIFY volumeChanged)
public:
    int value = 45, refreshes = 0;
    bool held = false, busy = false;
    QString message, status;
    Q_INVOKABLE void refreshVolume() { ++refreshes; }
    Q_INVOKABLE void setVolume(int level) { value = level; emit volumeChanged(); }
signals:
    void volumeChanged();
    void volumeHeldChanged();
    void volumeMessageChanged();
    void volumeRequested(int direction);
};

class ShellTest : public QObject
{
    Q_OBJECT
    QQuickWindow *window = nullptr;
    QTemporaryDir temp;
    Battery battery{temp.filePath("power_supply")};
    Memory memory;
    ZoneClock zones;
    Connectivity connectivity{temp.filePath("preview"), temp.filePath("sys/class")};

    bool start(QQmlApplicationEngine &engine, Inventory &inventory, Terminal *terminal = nullptr,
               PackageOps *packageOps = nullptr, ScreenLock *lock = nullptr, AppServices *apps = nullptr,
               QObject *keys = nullptr, bool boot = false, DisplayBrightness *brightness = nullptr,
               WaylandHost *wayland = nullptr)
    {
        engine.setInitialProperties({{"systemInfo", SystemInfo::collect()},
                                     {"booting", boot},
                                     {"zones", QVariant::fromValue(&zones)},
                                     {"inventory", QVariant::fromValue(&inventory)},
                                     {"battery", QVariant::fromValue(&battery)},
                                     {"connectivity", QVariant::fromValue(&connectivity)},
                                     {"memory", QVariant::fromValue(&memory)},
                                     {"packageOps", QVariant::fromValue(packageOps)},
                                     {"terminal", QVariant::fromValue(terminal)},
                                     {"screenLock", QVariant::fromValue(lock)},
                                     {"deviceKeys", QVariant::fromValue(keys)},
                                     {"displayBrightness", QVariant::fromValue(brightness)},
                                     {"appServices", QVariant::fromValue(apps)},
                                     {"waylandHost", QVariant::fromValue(wayland)}});
        engine.load(QUrl("qrc:/Main.qml"));
        if (engine.rootObjects().size() != 1)
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (window) {
            if (wayland) wayland->setOutputWindow(window);
            SystemInfo::observeGraphics(window);
            window->setProperty("frameTiming", QVariant::fromValue(new FrameTiming(window)));
        }
        return window && QTest::qWaitForWindowExposed(window);
    }

    QQuickItem *lookup(QQuickItem *parent, const QString &name)
    {
        if (parent->objectName() == name && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *found = lookup(child, name))
                return found;
        }
        return nullptr;
    }

    QQuickItem *item(const QString &name) { return lookup(window->contentItem(), name); }

    void settle()
    {
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("animating").toBool(), 2000);
    }

    void click(const QString &name, bool wait = true)
    {
        settle();
        QTRY_VERIFY2(item(name) && item(name)->width() >= 44 && item(name)->height() >= 44, qPrintable(name));
        const auto *button = item(name);
        // Scroll the target into its viewport before sending a pointer click.
        for (auto *view = button->parentItem(); view; view = view->parentItem()) {
            if (!view->property("contentY").isValid()) continue;
            const auto top = button->mapToItem(view, QPointF{}).y();
            const auto offset = top < 0 ? top : std::max(qreal(0), top + button->height() - view->height());
            const auto limit = std::max(qreal(0), view->property("contentHeight").toReal() - view->height());
            view->setProperty("contentY", qBound(qreal(0), view->property("contentY").toReal() + offset, limit));
            const auto left = button->mapToItem(view, QPointF{}).x();
            const auto horizontal = left < 0 ? left : std::max(qreal(0), left + button->width() - view->width());
            const auto maximum = std::max(qreal(0), view->property("contentWidth").toReal() - view->width());
            view->setProperty("contentX", qBound(qreal(0), view->property("contentX").toReal() + horizontal, maximum));
        }
        const auto point = button->mapToScene(button->boundingRect().center()).toPoint();
        QVERIFY2(window->contentItem()->boundingRect().contains(point), qPrintable(name));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        if (wait)
            QTest::qWait(50);
    }

    void tapKeyboardKey(const QString &name)
    {
        settle();
        const auto *key = item(QStringLiteral("key-") + name);
        QVERIFY2(key && key->width() >= 24 && key->height() >= 44, qPrintable(name));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          key->mapToScene(key->boundingRect().center()).toPoint());
    }

    void typeLetters(const QString &text)
    {
        for (const auto letter : text)
            tapKeyboardKey(letter);
    }

    void capture(const QString &name)
    {
        settle();
        QTest::qWait(80);
        const auto output = qEnvironmentVariable("ORCA_CAPTURES");
        if (!output.isEmpty()) {
            const auto image = window->grabWindow();
            QVERIFY(!image.isNull());
            QVERIFY(image.save(output + "/" + name + ".png"));
        }
    }

    void swipe(QPoint from, QPoint to, int hold = 0)
    {
        settle();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(window, (from + to) / 2, 15);
        QTest::mouseMove(window, to, 15);
        if (hold)
            QTest::qWait(hold);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        settle();
    }

    void dismissSystemPanel()
    {
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(window->property("panel").toString(), QString{});
        settle();
    }

    void openRecentApps()
    {
        const QPoint bottom(window->width() / 2, window->height() - 12);
        swipe(bottom, bottom - QPoint(0, 155), 355);
        QTRY_COMPARE(window->property("panel").toString(), QStringLiteral("recent"));
    }

    void swipeNotificationAway()
    {
        auto *notice = item("notice-0");
        QVERIFY(notice);
        const int y = notice->mapToScene(notice->boundingRect().center()).toPoint().y();
        swipe({window->width() - 86, y}, {22, y});
    }

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        qputenv("XDG_CONFIG_HOME", temp.path().toLocal8Bit());
        QCoreApplication::setOrganizationName("ORCA-test");
        QCoreApplication::setApplicationName("Shell-test");
        qInfo() << QGuiApplication::platformName() << qVersion();
    }

    void rejectInvalidInputs()
    {
        const auto bad = temp.filePath("invalid");
        QFile db(bad);
        QVERIFY(db.open(QIODevice::WriteOnly));
        db.write("P:missing-version\n\n");
        db.close();
        Inventory inv(temp.filePath("missing"), bad);
        inv.showFiles();
        QTRY_VERIFY(!inv.fileError().isEmpty());
        QVERIFY(!inv.navigate(".."));
        inv.showPackages();
        QTRY_VERIFY(!inv.packageError().isEmpty());
        QVERIFY(inv.packages().isEmpty() && inv.entries().isEmpty());
        QVERIFY(!inv.navigate(".."));
    }

    void workingSet()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QFile database(temp.filePath("many"));
        QVERIFY(database.open(QIODevice::WriteOnly));
        for (int i = 0; i < 2 * Inventory::pageSize + 1; ++i) {
            QFile file(folder.filePath(QString::number(i)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            database.write("P:test" + QByteArray::number(i) + "\nV:1\n\n");
        }
        database.close();
        Inventory inv(folder.path(), database.fileName());
        QVERIFY(inv.entries().isEmpty() && inv.packages().isEmpty() && !inv.loading());
        inv.showFiles();
        QTRY_COMPARE(inv.entries().size(), Inventory::pageSize);
        QVERIFY(inv.hasNext());
        QSet<QString> names;
        for (int i = 0; i < 3; ++i) {
            if (i > 0)
                inv.turn(1);
            QTRY_VERIFY(!inv.loading());
            QCOMPARE(inv.pageIndex(), i);
            const auto files = inv.entries();
            for (const auto &file : files)
                names.insert(file.toMap()["name"].toString());
        }
        QCOMPARE(names.size(), 2 * Inventory::pageSize + 1);
        QVERIFY(!inv.hasNext());
        inv.turn(-1);
        QTRY_COMPARE(inv.entries().size(), Inventory::pageSize);
        inv.showPackages();
        QVERIFY(inv.entries().isEmpty());
        QTRY_COMPARE(inv.packages().size(), Inventory::pageSize);
        inv.turn(1);
        QTRY_COMPARE(inv.packages().size(), Inventory::pageSize);
        QCOMPARE(inv.packages().first().toMap()["P"].toString(), "test64");
        inv.turn(1);
        QTRY_COMPARE(inv.packages().size(), 1);
        QVERIFY(!inv.hasNext());
        QVERIFY(database.open(QIODevice::Append));
        database.write("P:incomplete\n");
        database.close();
        inv.refresh();
        QTRY_VERIFY(!inv.packageError().isEmpty());
        QVERIFY(inv.packages().isEmpty());
        for (int i = 0; i < 20; ++i) {
            inv.showPackages();
            inv.showFiles();
            inv.unload();
        }
        QTest::qWait(80);
        QVERIFY(!inv.loading() && inv.entries().isEmpty() && inv.packages().isEmpty());
    }

    void memoryPressure()
    {
        Memory data;
        data.update("MemTotal: 4194304 kB\nMemAvailable: 245760 kB\n", "VmRSS:\t40960 kB\n");
        QCOMPARE(data.totalMiB(), 4096);
        QCOMPARE(data.availableMiB(), 240);
        QCOMPARE(data.rssMiB(), 40);
        QVERIFY(data.low());
        data.update("MemTotal: 4194304 kB\nMemAvailable: 307200 kB\n", {});
        QVERIFY(data.low());
        data.update("MemTotal: 4194304 kB\nMemAvailable: 327680 kB\n", {});
        QVERIFY(!data.low());
        data.update("MemAvailable: bad kB\n", {});
        QVERIFY(!data.low() && data.availableMiB() == -1 && data.rssMiB() == -1);
    }

    void batteryTelemetry()
    {
        QDir supplies(temp.filePath("power_supply"));
        QVERIFY(supplies.mkpath("cell"));
        QVERIFY(supplies.mkpath("mouse"));
        const auto write = [&](const QString &path, const QByteArray &value) {
            QFile file(supplies.filePath(path));
            QVERIFY(file.open(QFile::WriteOnly));
            QCOMPARE(file.write(value + '\n'), value.size() + 1);
        };
        write("mouse/type", "Battery");
        write("mouse/scope", "Device");
        write("mouse/capacity", "8");
        write("cell/type", "Battery");
        write("cell/capacity", "100");
        write("cell/status", "Charging");
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        window->resize(300, 380);
        QTRY_COMPARE(battery.percent(), 100);
        QTRY_VERIFY(item("batteryLevel"));
        auto *level = item("batteryLevel");
        QCOMPARE(level->property("text").toString(), "100%");
        QVERIFY(level->x() > 110 && level->x() + level->width() < item("batteryIcon")->x());
        capture("battery-fixture");
        QSignalSpy done(&battery, &Battery::sampled);
        const auto refresh = [&] {
            done.clear();
            battery.sample();
            QTRY_VERIFY(!done.isEmpty());
        };
        write("cell/capacity", "0");
        QVERIFY(supplies.remove("cell/status"));
        refresh();
        QVERIFY(!battery.charging());
        QVERIFY(supplies.mkpath("topaz-usb"));
        write("topaz-usb/type", "USB");
        write("topaz-usb/online", "1");
        write("topaz-usb/status", "Not charging");
        write("cell/voltage_now", "4143012");
        write("cell/cycle_count", "104");
        refresh();
        QVERIFY(!battery.charging());
        QCOMPARE(battery.millivolts(), 4143);
        QCOMPARE(battery.cycles(), 104);
        write("topaz-usb/status", "Charging");
        refresh();
        QVERIFY(battery.charging());
        write("topaz-usb/online", "0");
        refresh();
        QVERIFY(!battery.charging());
        QVERIFY(supplies.remove("topaz-usb/type"));
        QCOMPARE(level->property("text").toString(), "0%");
        QCOMPARE(window->property("unread").toInt(), 1);
        click("openNotifications");
        QTRY_VERIFY(item("notice-0"));
        capture("battery-notification");
        click("notice-0");
        QCOMPARE(window->property("panel").toString(), "controls");
        dismissSystemPanel();
        for (const auto value : {"-1", "101", "12%", "", "+9"}) {
            write("cell/capacity", value);
            refresh();
            QVERIFY(!item("batteryLevel"));
        }
        write("cell/capacity", "35");
        write("cell/present", "0");
        refresh();
        QVERIFY(!item("batteryLevel"));
        write("cell/present", "1");
        write("mouse/scope", "System");
        refresh();
        QVERIFY(!item("batteryLevel"));
        QVERIFY(supplies.remove("mouse/type"));
        refresh();
        QCOMPARE(battery.percent(), 35);
        QVERIFY(supplies.remove("cell/capacity"));
        refresh();
        QVERIFY(!item("batteryLevel"));
        QVERIFY(!battery.message().isEmpty());
        QVERIFY(supplies.remove("cell/type"));
        write("topaz-usb/type", "USB");
        write("topaz-usb/online", "1");
        write("topaz-usb/status", "Charging");
        refresh();
        QCOMPARE(battery.percent(), -1);
        QVERIFY(!battery.charging());
        QVERIFY(battery.message().contains("belum terdeteksi"));
        QVERIFY(!battery.busy());
    }

    void commandLimits()
    {
        Terminal terminal;
        QVERIFY(!terminal.run("  "));
        QVERIFY(!terminal.run(QString(1025, 'a')));
        QVERIFY(terminal.history().isEmpty());
        QVERIFY(terminal.run("printf 'uji' >&2; exit 7"));
        QVERIFY(!terminal.run("printf 'kedua'"));
        QTRY_VERIFY(!terminal.busy());
        auto result = terminal.history().last().toMap();
        QCOMPARE(result["output"].toString(), "uji");
        QCOMPARE(result["code"].toInt(), 7);
        QVERIFY(result["failed"].toBool());
        QVERIFY(terminal.run("printf '%20000s' x"));
        QTRY_VERIFY(!terminal.busy());
        result = terminal.history().last().toMap();
        QCOMPARE(result["output"].toString().size(), 16384);
        QVERIFY(result["problem"].toString().contains("16 KiB"));
        Terminal timed(200);
        QVERIFY(timed.run("sleep 4"));
        QTRY_VERIFY_WITH_TIMEOUT(!timed.busy(), 3000);
        QCOMPARE(timed.history().last().toMap()["problem"].toString(), "Waktu habis");
    }

    void terminalLifecycle()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        ScreenLock lock(home.filePath("security"));
        QVERIFY(lock.ready() && !lock.locked());
        Terminal terminal;
        Inventory inventory(home.path(), {});
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, &terminal, nullptr, &lock));
        click("Terminal");
        QTRY_VERIFY(item("command"));
        QCOMPARE(window->property("recents").value<QJSValue>().toVariant().toList().size(), 1);
        const auto childPath = home.filePath("child.pid");
        item("command")->setProperty("text",
            "sleep 30 | sh -c 'printf %s \"$$\" > \"" + childPath + "\"; cat'");
        click("submitCommand");
        QTRY_VERIFY(QFileInfo(childPath).size() > 0);
        QFile child(childPath);
        QVERIFY(child.open(QIODevice::ReadOnly));
        bool valid = false;
        const auto pid = child.readAll().toLongLong(&valid);
        QVERIFY(valid && pid > 1);
        const auto running = [pid] {
            QFile status(QStringLiteral("/proc/%1/stat").arg(pid));
            if (!status.open(QIODevice::ReadOnly)) return false;
            const auto data = status.readAll();
            const auto end = data.lastIndexOf(')');
            return end < 0 || data.mid(end + 2, 1) != "Z";
        };
        QVERIFY(terminal.busy() && running());
        lock.lock();
        QTRY_VERIFY(!terminal.busy());
        QTRY_VERIFY(!running());
        QCOMPARE(terminal.history().last().toMap()["problem"].toString(), "Dibatalkan");
        QVERIFY(window->property("page").toString().isEmpty());
        QVERIFY(window->property("recents").value<QJSValue>().toVariant().toList().isEmpty());
        QVERIFY(!item("command"));
        lock.dismiss();
        QTRY_VERIFY(!lock.locked());
        click("Terminal");
        QTRY_VERIFY(item("command"));
        item("command")->setProperty("text", "printf fresh");
        click("submitCommand");
        QTRY_VERIFY(!terminal.busy());
        QCOMPARE(terminal.history().last().toMap()["output"].toString(), "fresh");
        click("terminalKeyboard");
        QTRY_VERIFY(item("key-p"));
        item("command")->setProperty("text", "");
        typeLetters("pwd");
        QCOMPARE(item("command")->property("text").toString(), "pwd");
        click("key-Selesai");
        QTRY_VERIFY(!terminal.busy());
        QCOMPARE(terminal.history().last().toMap()["code"].toInt(), 0);
        lock.lock();
        QTRY_VERIFY(!item("keyboardPanel"));
    }

    void waylandSession()
    {
        QTemporaryDir runtime;
        const auto previousRuntime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        const auto restore = qScopeGuard([previousRuntime] {
            if (previousRuntime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", previousRuntime);
        });
        QVERIFY(WaylandHost::privateRuntime());
        ScreenLock lock(runtime.filePath("security"));
        lock.setup("123456", "123456");
        QTRY_VERIFY(!lock.busy());
        QVERIFY(lock.configured());
        WaylandHost compositor(lock);
        compositor.setSocketName("orca-selftest");
        compositor.create();
        QVERIFY(compositor.isCreated());
        Inventory inventory(runtime.path(), {});
        AppServices services(inventory, true, {}, QStringLiteral("/bin/true"), &compositor);
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, &lock, &services, nullptr, false, nullptr, &compositor));
        click("Firefox");
        QTRY_VERIFY(compositor.inputAllowed());
        QProcess client;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("QT_QPA_PLATFORM", "wayland");
        environment.insert("QT_QPA_PLATFORMTHEME", "generic");
        environment.insert("QT_IM_MODULE", "compose");
        environment.insert("WAYLAND_DISPLAY", QStringLiteral("orca-selftest"));
        environment.insert("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1");
        environment.insert("ORCA_WAYLAND_FIXTURE", "client");
        client.setProcessEnvironment(environment);
        client.setProcessChannelMode(QProcess::MergedChannels);
        client.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY(client.waitForStarted());
        const auto stop = qScopeGuard([&client] { client.kill(); client.waitForFinished(2000); });
        const auto receive = [&] {
            // Qt Test polls events without entering the application event loop.
            // Flush queued Wayland events before waiting for the client reply.
            compositor.processWaylandEvents();
            return client.readAll();
        };
        QTRY_COMPARE(compositor.toplevels().size(), 1);
        QTRY_VERIFY(item("waylandClient"));
        auto *surfaceItem = qobject_cast<QWaylandQuickItem *>(item("waylandClient"));
        QVERIFY(surfaceItem);
        QCOMPARE(compositor.defaultOutput()->scaleFactor(), qMax(1, qRound(window->devicePixelRatio())));
        QVERIFY(qobject_cast<QWaylandQuickOutput *>(compositor.defaultOutput()));
        QCOMPARE(item("waylandViewport")->width(), qreal(window->width()));
        QCOMPARE(item("waylandViewport")->height(), qreal(window->height() - 48 - 34));
        QVERIFY(!item("home"));
        QVERIFY(!item("browserKeyboard"));
        QVERIFY(!item("browserText"));
        QVERIFY(!item("browserBackspace"));
        QVERIFY(!item("browserEnter"));
        QTRY_VERIFY(surfaceItem->surface() && surfaceItem->surface()->hasContent());
        QTRY_COMPARE(compositor.defaultSeat()->keyboardFocus(), surfaceItem->surface());
        settle();
        const auto center = surfaceItem->mapToScene(QPointF(100, 100)).toPoint();
        QTRY_COMPARE(window->grabWindow().pixelColor(center), QColor("#32b56f"));
        QTest::keyPress(window, Qt::Key_A);
        QByteArray received;
        QTRY_VERIFY((received += receive()).contains("KEY DOWN 65"));
        QTest::mouseMove(window, center);
        QTRY_COMPARE(compositor.defaultSeat()->mouseFocus(), surfaceItem->view());
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, center);
        QTRY_VERIFY((received += receive()).contains("POINTER DOWN"));
        auto *seat = compositor.defaultSeat();
        seat->sendTouchPointPressed(surfaceItem->surface(), 7, QPointF(80, 80));
        seat->sendTouchFrameEvent(surfaceItem->surface()->client());
        window->setProperty("page", "");
        QVERIFY(!compositor.inputAllowed());
        QVERIFY(!seat->keyboardFocus());
        QVERIFY(!seat->mouseFocus());
        QVERIFY(!seat->pointer()->isButtonPressed());
        QTRY_VERIFY(!item("waylandClient"));
        QTRY_VERIFY((received += receive()).contains("KEY UP 65"));
        QTRY_VERIFY((received += receive()).contains("POINTER UP"));
        QTRY_VERIFY((received += receive()).contains("TOUCH " + QByteArray::number(QEvent::TouchCancel)));
        click("Firefox");
        QTRY_VERIFY(compositor.inputAllowed());
        QTRY_VERIFY(item("waylandClient"));
        received.clear();
        seat->sendKeyEvent(Qt::Key_C, true);
        seat->sendMousePressEvent(Qt::LeftButton);
        QTRY_VERIFY((received += receive()).contains("KEY DOWN 67"));
        QVERIFY(seat->pointer()->isButtonPressed());
        lock.lock();
        QVERIFY(!compositor.inputAllowed());
        QVERIFY(!seat->keyboardFocus());
        QVERIFY(!seat->mouseFocus());
        QVERIFY(!seat->pointer()->isButtonPressed());
        QTRY_COMPARE(client.state(), QProcess::NotRunning);
        QTRY_VERIFY(compositor.toplevels().isEmpty());
        const int count = received.count("KEY DOWN");
        seat->sendKeyEvent(Qt::Key_B, true);
        seat->sendMousePressEvent(Qt::LeftButton);
        QVERIFY(!compositor.sendText("123456"));
        QTest::keyClick(window, Qt::Key_9);
        QTest::qWait(80);
        received += receive();
        QCOMPARE(received.count("KEY DOWN"), count);
        QVERIFY(window->grabWindow().pixelColor(center) != QColor("#32b56f"));
        lock.unlock("123456");
        QTRY_VERIFY(!lock.busy());
        QVERIFY(!lock.locked());
        QVERIFY(!compositor.inputAllowed());
        click("Firefox");
        QTRY_VERIFY(compositor.inputAllowed());
        received.clear();
        environment.insert("ORCA_WAYLAND_FIXTURE", "wide-client");
        client.setProcessEnvironment(environment);
        client.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY(client.waitForStarted());
        QTRY_VERIFY(item("waylandClient"));
        auto *textSurface = qobject_cast<QWaylandQuickItem *>(item("waylandClient"));
        QVERIFY(textSurface);
        QTRY_VERIFY(textSurface->surface() && textSurface->surface()->hasContent());
        QCOMPARE(textSurface->surface()->client()->textInputProtocols(), QWaylandClient::TextInputProtocols{});
        QTRY_VERIFY(textSurface->width() >= 552);
        QVERIFY(textSurface->scale() < 1);
        const auto fitted = textSurface->mapRectToItem(item("waylandViewport"), textSurface->boundingRect());
        QVERIFY(fitted.left() >= -1 && fitted.right() <= item("waylandViewport")->width() + 1);
        QVERIFY(fitted.top() >= -1 && fitted.bottom() <= item("waylandViewport")->height() + 1);
        QVERIFY(!compositor.sendText("a_b"));
        QVERIFY(!compositor.sendText("a:b"));
        QVERIFY(!compositor.sendText("A"));
        QVERIFY(compositor.sendText("z.example/a-b"));
        const QList<int> expectedKeys{Qt::Key_Z, Qt::Key_Period, Qt::Key_E, Qt::Key_X,
            Qt::Key_A, Qt::Key_M, Qt::Key_P, Qt::Key_L, Qt::Key_E, Qt::Key_Slash,
            Qt::Key_A, Qt::Key_Minus, Qt::Key_B};
        const auto keyPresses = [&] {
            received += receive();
            QList<int> pressed;
            for (const auto &line : received.split('\n'))
                if (line.startsWith("KEY DOWN ")) pressed.append(line.mid(9).toInt());
            return pressed;
        };
        QTRY_COMPARE(keyPresses(), expectedKeys);
        swipe(QPoint(window->width() / 2, window->height() - 16),
              QPoint(window->width() / 2, window->height() - 170));
        QVERIFY(!compositor.inputAllowed());
        QVERIFY(!seat->keyboardFocus());
        QVERIFY(!item("waylandClient"));
    }

    void waylandKeyboard()
    {
        QTemporaryDir runtime;
        const auto previousRuntime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        const auto restore = qScopeGuard([previousRuntime] {
            if (previousRuntime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", previousRuntime);
        });
        ScreenLock lock(runtime.filePath("security"));
        WaylandHost compositor(lock);
        compositor.setSocketName("orca-keyboard-test");
        compositor.create();
        QVERIFY(compositor.isCreated());
        Inventory inventory(runtime.path(), {});
        AppServices services(inventory, true, {}, QStringLiteral("/bin/true"), &compositor);
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, &lock, &services, nullptr, false, nullptr, &compositor));
        click("Firefox");
        QProcess client;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("QT_QPA_PLATFORM", "wayland");
        environment.insert("QT_QPA_PLATFORMTHEME", "generic");
        environment.remove("QT_IM_MODULE");
        environment.insert("QT_WAYLAND_TEXT_INPUT_PROTOCOL", "zwp_text_input_v3");
        environment.insert("WAYLAND_DISPLAY", compositor.socketName());
        environment.insert("ORCA_WAYLAND_FIXTURE", "text-client");
        client.setProcessEnvironment(environment);
        client.setProcessChannelMode(QProcess::MergedChannels);
        client.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY(client.waitForStarted());
        const auto stop = qScopeGuard([&client] { client.kill(); client.waitForFinished(2000); });
        QByteArray received;
        const auto receive = [&] { compositor.processWaylandEvents(); received += client.readAll(); return received; };
        QTRY_VERIFY(item("waylandClient"));
        QTRY_VERIFY2((receive(), compositor.keyboardRequested()), received.constData());
        QTRY_VERIFY(receive().count("CLIENT_FRAME") >= 4);
        QTRY_VERIFY(item("key-q"));
        QVERIFY(!item("browserText"));
        QVERIFY(!item("keyboardSelectAll"));
        QVERIFY(!item("keyboardPaste"));
        tapKeyboardKey("q");
        QTRY_VERIFY2(receive().contains("CLIENT_TEXT q"), received.constData());
        tapKeyboardKey("Hapus");
        QTRY_VERIFY2(receive().contains("CLIENT_TEXT \n"), received.constData());
        QVERIFY(compositor.sendText(QString::fromUtf8("é𐐀")));
        QTRY_VERIFY2(receive().contains(QString::fromUtf8("CLIENT_TEXT é𐐀").toUtf8()), received.constData());
        tapKeyboardKey("Selesai");
        QTRY_VERIFY(receive().contains("CLIENT_ENTER"));
        click("hideKeyboard");
        QVERIFY(!compositor.keyboardRequested());
        const auto point = item("waylandClient")->mapToScene(QPointF(40, 40)).toPoint();
        const std::unique_ptr<QPointingDevice> touchDevice(QTest::createTouchDevice());
        QTest::touchEvent(window, touchDevice.get()).press(0, point, window).commit();
        QTest::touchEvent(window, touchDevice.get()).release(0, point, window).commit();
        QTRY_VERIFY2((receive(), compositor.keyboardRequested()), received.constData());
        capture("native-wayland-keyboard");
        window->resize(320, 568);
        settle();
        QTRY_VERIFY(item("hideKeyboard"));
        QVERIFY(item("key-q")->height() >= 44);
        QVERIFY(item("waylandViewport")->height() > 0);
        lock.lock();
        QVERIFY(!compositor.keyboardRequested());
        QVERIFY(!compositor.sendText("private"));
        QTRY_VERIFY(!item("key-q"));
        QTRY_COMPARE(client.state(), QProcess::NotRunning);
    }

    void waylandCompositorFailure()
    {
        QTemporaryDir runtime;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("XDG_RUNTIME_DIR", runtime.path());
        environment.insert("WAYLAND_DISPLAY", "orca-failure");
        environment.insert("QT_QPA_PLATFORM", "offscreen");
        environment.insert("QT_QUICK_BACKEND", "software");
        environment.insert("ORCA_WAYLAND_FIXTURE", "server");
        QProcess compositor, client;
        compositor.setProcessEnvironment(environment);
        compositor.setProcessChannelMode(QProcess::MergedChannels);
        compositor.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY(compositor.waitForStarted());
        const auto stop = qScopeGuard([&] {
            client.kill(); client.waitForFinished(1000);
            compositor.kill(); compositor.waitForFinished(1000);
        });
        QTRY_VERIFY(QFileInfo::exists(runtime.filePath("orca-failure")));
        environment.insert("QT_QPA_PLATFORM", "wayland");
        environment.insert("QT_QPA_PLATFORMTHEME", "generic");
        environment.insert("ORCA_WAYLAND_FIXTURE", "client");
        client.setProcessEnvironment(environment);
        client.setProcessChannelMode(QProcess::MergedChannels);
        client.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY(client.waitForStarted());
        QByteArray received;
        QTRY_VERIFY((received += compositor.readAll()).contains("TOPLEVEL 1"));
        compositor.kill();
        QVERIFY(compositor.waitForFinished(2000));
        QTRY_COMPARE(client.state(), QProcess::NotRunning);
        QVERIFY(client.exitStatus() == QProcess::CrashExit || client.exitCode() != 0);
    }

    void clientEnvironment()
    {
        const QMap<QByteArray, QByteArray> injected{{"QT_QPA_PLATFORM", "eglfs"},
            {"QT_QPA_EGLFS_INTEGRATION", "eglfs_kms"}, {"QT_QPA_FB_DRM", "1"},
            {"QT_PLUGIN_PATH", "/opt/orca/lib/qt6/plugins"}, {"QML_IMPORT_PATH", "/opt/orca/lib/qt6/qml"},
            {"FONTCONFIG_FILE", "/opt/orca/fonts.conf"}, {"ICU_DATA", "/opt/orca/icu"},
            {"QT_QUICK_BACKEND", "software"}, {"MOZ_DISABLE_CONTENT_SANDBOX", "1"},
            {"MOZ_DISABLE_RDD_SANDBOX", "1"}, {"MOZ_DISABLE_SOCKET_PROCESS_SANDBOX", "1"},
            {"MOZ_SANDBOX_LOGGING", "1"}, {"GBM_BACKENDS_PATH", "/opt/orca/lib/gbm"},
            {"LIBGL_DRIVERS_PATH", "/opt/orca/lib/dri"}, {"GBM_BACKEND", "dri"},
            {"ORCA_KMS_CARD", "/dev/dri/card0"}, {"QT_WAYLAND_HARDWARE_INTEGRATION", "wayland-egl"},
            {"QT_WAYLAND_CLIENT_BUFFER_INTEGRATION", "linux-dmabuf-v1"},
            {"QT_WAYLAND_IGNORE_BIND_DISPLAY", "1"},
            {"QT_SCALE_FACTOR", "3"}, {"QT_SCREEN_SCALE_FACTORS", "3"}, {"QT_FONT_DPI", "288"},
            {"ORCA_WINDOW_SYSTEM", "wayland"}, {"WAYLAND_DISPLAY", "orca-client-test"}};
        QMap<QByteArray, QByteArray> previous;
        for (auto entry = injected.cbegin(); entry != injected.cend(); ++entry) {
            previous.insert(entry.key(), qgetenv(entry.key().constData()));
            qputenv(entry.key().constData(), entry.value());
        }
        const auto restore = qScopeGuard([previous] {
            for (auto entry = previous.cbegin(); entry != previous.cend(); ++entry) {
                if (entry.value().isNull()) qunsetenv(entry.key().constData());
                else qputenv(entry.key().constData(), entry.value());
            }
        });
        const auto environment = waylandClientEnvironment("orca-client-test");
        QCOMPARE(environment.value("QT_QPA_PLATFORM"), "wayland");
        QCOMPARE(environment.value("GTK_IM_MODULE"), "wayland");
        QCOMPARE(environment.value("WAYLAND_DISPLAY"), "orca-client-test");
        QCOMPARE(environment.value("MOZ_SANDBOX_LOGGING"), "1");
        for (const auto *name : {"QT_QPA_EGLFS_INTEGRATION", "QT_QPA_FB_DRM", "QT_PLUGIN_PATH",
                                 "QML_IMPORT_PATH", "FONTCONFIG_FILE", "ICU_DATA", "QT_QUICK_BACKEND",
                                 "MOZ_DISABLE_CONTENT_SANDBOX", "MOZ_DISABLE_RDD_SANDBOX",
                                 "MOZ_DISABLE_SOCKET_PROCESS_SANDBOX", "GBM_BACKENDS_PATH",
                                 "LIBGL_DRIVERS_PATH", "GBM_BACKEND", "ORCA_KMS_CARD",
                                 "QT_WAYLAND_HARDWARE_INTEGRATION", "QT_WAYLAND_CLIENT_BUFFER_INTEGRATION",
                                 "QT_WAYLAND_IGNORE_BIND_DISPLAY", "QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_FONT_DPI"})
            QVERIFY2(!environment.contains(name), name);
        Terminal terminal;
        QVERIFY(terminal.run("printf '%s/%s/%s' \"$QT_QPA_PLATFORM\" \"$WAYLAND_DISPLAY\" \"${QT_PLUGIN_PATH-unset}\""));
        QTRY_VERIFY(!terminal.busy());
        QCOMPARE(terminal.history().last().toMap()["output"].toString(), "wayland/orca-client-test/unset");
    }

    void browserDiagnostics_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::addColumn<QByteArray>("category");
        QTest::newRow("empty") << QByteArray{} << QByteArray("none");
        QTest::newRow("private-input") << QByteArray("https://private.invalid/page body") << QByteArray("unclassified");
        QTest::newRow("namespace") << QByteArray("Sandbox: CanCreateUserNamespace EPERM https://private.invalid") << QByteArray("sandbox");
        QTest::newRow("sandbox") << QByteArray("Sandbox: seccomp failure") << QByteArray("sandbox");
        QTest::newRow("library") << QByteArray("Error loading shared library libwayland-client.so.0") << QByteArray("libraries");
        QTest::newRow("relocation") << QByteArray("Error relocating libxul.so: missing: symbol not found") << QByteArray("libraries");
        QTest::newRow("xpcom") << QByteArray("XPCOMGlueLoad error for file /private/profile/libxul.so") << QByteArray("libraries");
        QTest::newRow("xpcom-startup") << QByteArray("Couldn't load XPCOM.") << QByteArray("libraries");
        QTest::newRow("memory") << QByteArray("out of memory") << QByteArray("memory");
        QTest::newRow("allocation") << QByteArray("Cannot allocate memory") << QByteArray("memory");
        QTest::newRow("allocation-failure") << QByteArray("Failed to allocate a buffer") << QByteArray("memory");
        QTest::newRow("profile") << QByteArray("Your Firefox profile cannot be loaded.") << QByteArray("profile");
        QTest::newRow("profile-missing") << QByteArray("Profile is missing or inaccessible.") << QByteArray("profile");
        QTest::newRow("profile-busy") << QByteArray("Firefox is already running, but is not responding.") << QByteArray("profile");
        QTest::newRow("profile-lock") << QByteArray("Failed to lock profile /private/profile") << QByteArray("profile");
        QTest::newRow("wayland") << QByteArray("Failed to connect to Wayland display") << QByteArray("wayland");
        QTest::newRow("display") << QByteArray("wl_display error") << QByteArray("wayland");
        QTest::newRow("egl") << QByteArray("EGL initialization failed") << QByteArray("graphics");
        QTest::newRow("glxtest") << QByteArray("glxtest: failed") << QByteArray("graphics");
        QTest::newRow("compositor") << QByteArray("RenderCompositor failed") << QByteArray("graphics");
        QTest::newRow("webrender") << QByteArray("WebRender initialization failed") << QByteArray("graphics");
        QTest::newRow("renderer") << QByteArray("wr_renderer failed") << QByteArray("graphics");
        QTest::newRow("dump") << QByteArray("ExceptionHandler::GenerateDump attempting /private/minidump") << QByteArray("crash-handler");
        QTest::newRow("reporter") << QByteArray("CrashReporter failed") << QByteArray("crash-handler");
        QTest::newRow("minidump") << QByteArray("minidump unavailable") << QByteArray("crash-handler");
    }

    void browserDiagnostics()
    {
        QFETCH(QByteArray, data);
        QFETCH(QByteArray, category);
        QCOMPARE(QByteArray(AppServices::browserDiagnostic(data)), category);
    }

    void browserStderrLifecycle()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto display = qgetenv("WAYLAND_DISPLAY");
        qputenv("WAYLAND_DISPLAY", "orca-browser-stub");
        const auto restore = qScopeGuard([display] {
            if (display.isNull()) qunsetenv("WAYLAND_DISPLAY");
            else qputenv("WAYLAND_DISPLAY", display);
        });
        const auto script = directory.filePath("firefox-stub");
        QFile executable(script);
        QVERIFY(executable.open(QIODevice::WriteOnly));
        const QByteArray command = "#!/bin/sh\n"
            "[ \"$MOZ_ENABLE_WAYLAND\" = 1 ] && [ \"$GDK_BACKEND\" = wayland ] || exit 99\n"
            "[ -z \"${MOZ_DISABLE_CONTENT_SANDBOX+x}\" ] || exit 98\n"
            "cat \"$0.stderr\" >&2\nexit 23\n";
        QCOMPARE(executable.write(command), command.size());
        executable.close();
        QVERIFY(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        Inventory inventory(directory.path(), {});
        AppServices services(inventory, true, {}, script);
        QVERIFY(services.browserAvailable());
        const auto run = [&](const QByteArray &data, const QByteArray &category) {
            QFile stderrFile(script + ".stderr");
            QVERIFY(stderrFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(stderrFile.write(data), data.size());
            stderrFile.close();
            const auto expected = QByteArray("ORCA Firefox exit status=normal code=23 stderr-bytes=")
                + QByteArray::number(data.size()) + " category=" + category;
            QTest::ignoreMessage(QtInfoMsg, expected.constData());
            QSignalSpy changed(&services, &AppServices::browserChanged);
            QVERIFY(services.openBrowser());
            QTRY_VERIFY(!services.browserRunning());
            QVERIFY(changed.size() >= 2);
            QCOMPARE(services.browserMessage(), "Firefox berhenti. Coba buka kembali.");
        };
        run("ExceptionHandler::GenerateDump attempting /private/profile https://private.invalid\n", "crash-handler");
        // Count all stderr bytes while retaining at most the first 16 KiB.
        run(QByteArray(16384, 'x') + "CanCreateUserNamespace", "unclassified");
        // Starting again clears the earlier diagnostic and byte count.
        run({}, "none");
    }

    void packageOperations()
    {
        QTemporaryDir stubs;
        QVERIFY(stubs.isValid());
        const auto writeStub = [&](const QString &path, const QString &body) {
            QFile script(path);
            QVERIFY(script.open(QIODevice::WriteOnly));
            const QByteArray bytes = body.toUtf8();
            QVERIFY(script.write(bytes) == bytes.size());
            script.close();
            QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                          | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                          | QFileDevice::ExeGroup));
        };
        const QString apk = stubs.filePath("apk-stub");
        writeStub(apk, "#!/bin/sh\n"
            "echo \"stub $1 $2\"\n"
            "if [ \"$2\" = \"failpkg\" ]; then exit 4; fi\n"
            "exit 0\n");
        const QString slow = stubs.filePath("apk-slow");
        const QString marker = stubs.filePath("slow-marker");
        writeStub(slow, "#!/bin/sh\n"
            "echo started > \"" + marker + "-$2\"\n"
            "case \"$2\" in\n"
            "  longrun) sleep 3 ;;\n"
            "  *) sleep 0.2 ;;\n"
            "esac\n"
            "echo finished >> \"" + marker + "-$2\"\n"
            "exit 0\n");
        PackageOps ops(5000, apk);
        QVERIFY(PackageOps::packageRoot("/").isEmpty());
        QVERIFY(PackageOps::packageRoot(stubs.path()).isEmpty());
        QVERIFY(QDir(stubs.path()).mkpath("lib/apk/db"));
        QVERIFY(QDir(stubs.path()).mkpath("etc/apk"));
        writeStub(stubs.filePath("etc/apk/world"), "musl\n");
        writeStub(stubs.filePath("lib/apk/db/installed"), "P:musl\n");
        const auto target = PackageOps::packageRoot(stubs.path());
        QCOMPARE(target, QDir(stubs.path()).canonicalPath());
        const auto trace = stubs.filePath("apk-args");
        writeStub(trace, "#!/bin/sh\nprintf '%s\\n' \"$@\"\n");
        PackageOps rooted(5000, trace, target);
        QVERIFY(rooted.install("jq"));
        QTRY_VERIFY(!rooted.busy());
        const auto prefix = "--root\n" + target + "\n--arch\naarch64\n--no-network\n--no-scripts\n--no-commit-hooks\n--no-logfile\n";
        QCOMPARE(rooted.last()["output"].toString(), prefix + "add\n--usermode\njq\n");
        QVERIFY(rooted.remove("jq"));
        QTRY_VERIFY(!rooted.busy());
        QCOMPARE(rooted.last()["output"].toString(), prefix + "del\njq\n");
        QVERIFY(ops.last().isEmpty());
        QVERIFY(!ops.busy());
        // Names that cannot reach apk as a single safe argv entry are rejected.
        QVERIFY(!ops.install(""));
        QVERIFY(!ops.install("   "));
        QVERIFY(!ops.install("two words"));
        QVERIFY(!ops.install("foo;rm -rf /"));
        QVERIFY(!ops.install("-leading"));
        QVERIFY(!ops.install(QString(200, 'a')));
        QVERIFY(ops.last().isEmpty() && !ops.busy());
        QVERIFY(ops.install("jq"));
        QVERIFY(ops.busy());
        QVERIFY(!ops.install("oniguruma"));
        QTRY_VERIFY_WITH_TIMEOUT(!ops.busy(), 5000);
        QCOMPARE(ops.last()["action"].toString(), "add");
        QCOMPARE(ops.last()["package"].toString(), "jq");
        QCOMPARE(ops.last()["code"].toInt(), 0);
        QVERIFY(!ops.last()["failed"].toBool());
        QVERIFY(ops.last()["output"].toString().contains("stub add jq"));
        QVERIFY(ops.remove("failpkg"));
        QTRY_VERIFY_WITH_TIMEOUT(!ops.busy(), 5000);
        QCOMPARE(ops.last()["action"].toString(), "del");
        QCOMPARE(ops.last()["package"].toString(), "failpkg");
        QCOMPARE(ops.last()["code"].toInt(), 4);
        QVERIFY(ops.last()["failed"].toBool());
        QVERIFY(ops.install("musl>=1.2"));
        QTRY_VERIFY_WITH_TIMEOUT(!ops.busy(), 5000);
        QCOMPARE(ops.last()["package"].toString(), "musl>=1.2");
        QVERIFY(!ops.last()["failed"].toBool());
        PackageOps slowOps(10000, slow);
        QVERIFY(slowOps.install("sleepy"));
        QVERIFY(slowOps.busy());
        slowOps.cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!slowOps.busy(), 5000);
        QCOMPARE(slowOps.last()["problem"].toString(), "Dibatalkan");
        QVERIFY(slowOps.last()["failed"].toBool());
        // A timeout must kill the running transaction, not merely report it.
        PackageOps timedOps(400, slow);
        QVERIFY(timedOps.install("longrun"));
        QTRY_VERIFY_WITH_TIMEOUT(!timedOps.busy(), 5000);
        QCOMPARE(timedOps.last()["problem"].toString(), "Waktu habis");
        QVERIFY(timedOps.last()["failed"].toBool());
        QFile trailFile(marker + "-longrun");
        QVERIFY(trailFile.open(QIODevice::ReadOnly));
        const QByteArray trail = trailFile.readAll();
        trailFile.close();
        QVERIFY(trail.contains("started"));
        QVERIFY(!trail.contains("finished"));
        QVERIFY(timedOps.install("next"));
        QTRY_VERIFY_WITH_TIMEOUT(!timedOps.busy(), 5000);
        QCOMPARE(timedOps.last()["code"].toInt(), 0);
        QVERIFY(!timedOps.last()["failed"].toBool());
    }

    void previewWithoutTerminal()
    {
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        AppServices services(inventory, false);
        const QFileInfo destination(inventory.newPhotoPath());
        QCOMPARE(destination.absolutePath(), temp.path());
        QCOMPARE(destination.suffix(), "jpg");
        QVERIFY(destination.filePath() != inventory.newPhotoPath());
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, nullptr, &services));
        QTRY_VERIFY(item("Berkas"));
        QTRY_VERIFY(item("wallpaper"));
        QTRY_COMPARE(item("wallpaper")->property("status").toInt(), 1); // Image.Ready
        const auto imageSize = item("wallpaper")->property("sourceSize").toSize();
        QCOMPARE(imageSize.width(), qCeil(item("wallpaper")->width()));
        QCOMPARE(imageSize.height(), qCeil(item("wallpaper")->height()));
        QVERIFY(!item("Terminal"));
        QVERIFY(!item("Paket Alpine"));
        capture("preview");
        click("Kamera");
        QTRY_VERIFY(item("cameraPage"));
        if (services.cameraAvailable()) {
            QTRY_VERIFY(item("cameraCapture"));
            click("openControls");
            QTRY_VERIFY(!item("cameraCapture"));
            click("openControls");
            QTRY_VERIFY(item("cameraCapture"));
        }
        capture("camera");
    }

    void fileActions()
    {
        QTemporaryDir dir;
        Inventory inventory(dir.path(), qEnvironmentVariable("ORCA_DATABASE"));
        AppServices services(inventory, false);
        QVERIFY(!services.androidAvailable() && !services.browserAvailable());
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, nullptr, &services));
        click("Berkas");
        QTRY_VERIFY(!inventory.loading());
        QVERIFY(!inventory.createFolder("../escape"));
        QVERIFY(!inventory.createFolder("."));
        QVERIFY(!inventory.createFolder("/"));
        QVERIFY(!inventory.createFolder("   "));
        click("newFolder");
        typeLetters("abc");
        click("key-Selesai");
        QTRY_VERIFY(QFileInfo(dir.filePath("abc")).isDir());
        QVERIFY(!inventory.createFolder("abc"));
        for (int i = 0; i < 68; ++i) {
            QFile sample(dir.filePath(QString::number(i) + ".txt"));
            QVERIFY(sample.open(QIODevice::WriteOnly));
        }
        QFile sample(dir.filePath("Program.apk"));
        QVERIFY(sample.open(QIODevice::WriteOnly));
        sample.write("This is not a ZIP or an Android package");
        sample.close();
        QFile source;
        QVERIFY(!inventory.openAndroidPackage("Program.apk", source));
        QVERIFY(sample.open(QIODevice::WriteOnly));
        sample.write("PK\x03\x04" + QByteArray(25, 'x'));
        sample.close();
        QVERIFY(sample.link(dir.filePath("shortcut.apk")));
        QVERIFY(!inventory.openAndroidPackage("shortcut.apk", source));
        QVERIFY(!inventory.openAndroidPackage("../Program.apk", source));
        QVERIFY(inventory.openAndroidPackage("Program.apk", source));
        click("refresh");
        QTRY_VERIFY(inventory.hasNext());
        item("fileSearch")->setProperty("text", "pRoG");
        QTRY_COMPARE(inventory.entries().size(), 1);
        QCOMPARE(inventory.entries().first().toMap()["name"].toString(), "Program.apk");
        click("file-0");
        QVERIFY(!item("installApk"));
        capture("apk-unavailable");
        click("clearFilesSearch");
        QTRY_VERIFY(inventory.hasNext());
    }

    void keyboardEditing()
    {
        QTemporaryDir dir;
        for (const auto *name : {"catatan.txt", "foto.png"}) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        Inventory inventory(dir.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        window->resize(390, 844);
        click("Berkas");
        QTRY_COMPARE(inventory.entries().size(), 2);
        click("fileSearch");
        QTRY_VERIFY(item("searchKeys"));
        QVERIFY(item("searchKeys")->height() <= 260);
        QVERIFY(item("browser") && item("browser")->height() >= 64);
        auto *field = item("fileSearch");
        typeLetters("cat");
        QCOMPARE(field->property("text").toString(), "cat");
        QTRY_COMPARE(inventory.entries().size(), 1);
        QVERIFY(item("searchKeys") && field->hasActiveFocus());
        capture("keyboard-files-search");
        tapKeyboardKey("123");
        tapKeyboardKey("1");
        QCOMPARE(field->property("text").toString(), "cat1");
        tapKeyboardKey("Hapus");
        tapKeyboardKey("ABC");
        field->setProperty("text", "catatan");
        QVERIFY(QMetaObject::invokeMethod(field, "select", Q_ARG(int, 1), Q_ARG(int, 4)));
        typeLetters("o");
        QCOMPARE(field->property("text").toString(), "cotan");
        QVERIFY(QMetaObject::invokeMethod(field, "clear"));
        tapKeyboardKey("Shift");
        typeLetters("A");
        typeLetters("b");
        QCOMPARE(field->property("text").toString(), "Ab");
        field->setProperty("text", QString::fromUtf8("file🐋"));
        field->setProperty("cursorPosition", field->property("text").toString().size());
        tapKeyboardKey("Hapus");
        QCOMPARE(field->property("text").toString(), "file");
        field->setProperty("text", "abcdefghij");
        field->setProperty("cursorPosition", 10);
        const auto erase = item("key-Hapus")->mapToScene(item("key-Hapus")->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, erase);
        QTest::qWait(650);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, erase);
        QVERIFY(field->property("text").toString().size() <= 8);
        QGuiApplication::clipboard()->setText("dokumen 2026.txt");
        click("keyboardSelectAll");
        click("keyboardPaste");
        QCOMPARE(field->property("text").toString(), "dokumen 2026.txt");
        QVERIFY(field->hasActiveFocus() && item("searchKeys"));
        click("clearFilesSearch");
        QCOMPARE(field->property("text").toString(), QString{});
        QVERIFY(field->hasActiveFocus() && item("searchKeys"));
        field->setProperty("maximumLength", 5);
        field->setProperty("text", "12345");
        QVERIFY(QMetaObject::invokeMethod(field, "select", Q_ARG(int, 1), Q_ARG(int, 4)));
        typeLetters("a");
        QCOMPARE(field->property("text").toString(), "1a5");
        field->setProperty("readOnly", true);
        QVERIFY(!item("key-q")->isEnabled());
        typeLetters("q");
        QCOMPARE(field->property("text").toString(), "1a5");
        field->setProperty("readOnly", false);
        field->setProperty("maximumLength", 96);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("searchKeys"));
        QCOMPARE(window->property("page").toString(), "Berkas");
        for (const auto &size : {QSize(300, 380), QSize(360, 640), QSize(390, 844), QSize(430, 932)}) {
            window->resize(size);
            QVERIFY(QMetaObject::invokeMethod(field, "clear"));
            click("fileSearch");
            QTRY_VERIFY(item("searchKeys"));
            settle();
            auto *keys = item("searchKeys");
            QVERIFY(keys->height() >= 176 && keys->height() <= 260);
            const auto fieldBottom = field->mapToScene(QPointF(0, field->height())).y();
            QVERIFY(fieldBottom <= keys->mapToScene(QPointF{}).y());
            for (const auto *name : {"key-q", "key-p", "key-Hapus", "key-Selesai"}) {
                auto *key = item(name);
                QVERIFY(key && key->height() >= 44);
                const auto bounds = key->mapRectToScene(key->boundingRect());
                QVERIFY2(window->contentItem()->boundingRect().contains(bounds), name);
            }
            typeLetters("abc");
            capture(QStringLiteral("keyboard-files-%1x%2").arg(size.width()).arg(size.height()));
            tapKeyboardKey("Selesai");
            QTRY_VERIFY(!item("searchKeys"));
            QTRY_COMPARE(inventory.search(), QStringLiteral("abc"));
        }
        window->resize(390, 844);
        click("newFolder");
        typeLetters("baru");
        tapKeyboardKey("Selesai");
        QTRY_VERIFY(QFileInfo(dir.filePath("baru")).isDir());
        QTRY_VERIFY(!item("searchKeys"));
        window->resize(300, 380);
        QTest::qWait(60);
        click("newFolder");
        typeLetters("baru");
        tapKeyboardKey("Selesai");
        QTRY_VERIFY(item("searchKeys"));
        QVERIFY(item("folderError"));
        const auto failedInputBottom = item("fileSearch")->mapToScene(QPointF(0, item("fileSearch")->height())).y();
        QVERIFY(failedInputBottom <= item("searchKeys")->mapToScene(QPointF{}).y());
        capture("keyboard-folder-error");
        QVERIFY(item("key-Selesai")->property("text").toString() == "Buat");
        window->resize(390, 844);
        typeLetters("lagi");
        click("hideKeyboard");
        QVERIFY(!QFileInfo(dir.filePath("barulagi")).exists());
        click("newFolder");
        QTRY_VERIFY(!item("searchKeys"));
        QVERIFY(QMetaObject::invokeMethod(item("fileSearch"), "clear"));
        click("fileSearch");
        typeLetters("baru");
        tapKeyboardKey("Selesai");
        click("newFolder");
        typeLetters("batal");
        click("newFolder");
        QCOMPARE(item("fileSearch")->property("text").toString(), "baru");
        QCOMPARE(inventory.search(), "baru");
        QTRY_VERIFY(!item("searchKeys"));
        click("home");
        QVERIFY(!item("recentApps"));
        openRecentApps();
        QTRY_VERIFY(item("recent-Berkas"));
        dismissSystemPanel();
        click("Pengaturan");
        for (const auto &size : {QSize(300, 380), QSize(390, 844)}) {
            window->resize(size);
            click("settingsSearch");
            QTRY_VERIFY(item("searchKeys"));
            const auto inputBottom = item("settingsSearch")->mapToScene(QPointF(0, item("settingsSearch")->height())).y();
            QVERIFY(inputBottom <= item("searchKeys")->mapToScene(QPointF{}).y());
            typeLetters("jam");
            capture(QStringLiteral("keyboard-settings-%1x%2").arg(size.width()).arg(size.height()));
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!item("searchKeys"));
            QVERIFY(QMetaObject::invokeMethod(item("settingsSearch"), "clear"));
        }
    }

    void androidDispatch()
    {
        QTemporaryDir dir;
        QTemporaryDir tools;
        const auto display = qgetenv("WAYLAND_DISPLAY");
        if (display.isEmpty()) qputenv("WAYLAND_DISPLAY", "orca-selftest");
        const auto restore = qScopeGuard([display] {
            if (display.isNull()) qunsetenv("WAYLAND_DISPLAY");
            else qputenv("WAYLAND_DISPLAY", display);
        });
        const QByteArray status = "Session:\tRUNNING\nContainer:\tFROZEN\nSession user:\torca("
            + QByteArray::number(geteuid()) + ")\nWayland display:\t" + qgetenv("WAYLAND_DISPLAY") + "\n";
        QVERIFY(AppServices::runningHere(status, geteuid(), qgetenv("WAYLAND_DISPLAY")));
        QVERIFY(!AppServices::runningHere(status, geteuid() + 1, qgetenv("WAYLAND_DISPLAY")));
        QVERIFY(!AppServices::runningHere(status, geteuid(), "other-display"));
        QVERIFY(!AppServices::runningHere("Session: STOPPED\n", geteuid(), "orca-selftest"));
        const auto script = tools.filePath("waydroid");
        QFile tool(script);
        QVERIFY(tool.open(QIODevice::WriteOnly));
        tool.write("#!/bin/sh\nset -eu\nif [ \"$1\" = status ]; then\ncat <<'END'\n" + status
                   + "END\nexit 0\nfi\n[ \"$1\" = app ] && [ \"$2\" = install ] && [ \"$#\" -eq 3 ] || exit 5\n"
                     "cat \"$3\" > \"$0.received\"\n");
        tool.close();
        QVERIFY(tool.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const QByteArray example = "PK\x03\x04" + QByteArray(40, 'x');
        QFile file(dir.filePath("Example 1.apk"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(example);
        file.close();
        Inventory inventory(dir.path(), {});
        AppServices services(inventory, true, script, script);
        QVERIFY(services.androidAvailable() && services.browserAvailable());
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, nullptr, &services));
        QVERIFY(item("Firefox"));
        click("Berkas");
        QTRY_VERIFY(item("file-0"));
        click("file-0");
        click("installApk");
        QFile result(script + ".received");
        QVERIFY(!services.androidBusy() && !result.exists());
        click("confirmApk");
        QTRY_VERIFY(!services.androidBusy());
        QVERIFY2(result.open(QIODevice::ReadOnly), qPrintable(services.androidMessage()));
        QCOMPARE(result.readAll(), example);
        QVERIFY(services.androidMessage().contains("Permintaan dikirim"));
        services.installApk("Example 1.apk");
        QVERIFY(services.androidBusy());
        QVERIFY(file.rename(dir.filePath("Renamed.apk")));
        QTRY_VERIFY(!services.androidBusy());
        QVERIFY(services.androidMessage().contains("berubah"));
    }

    void bootLockAndZones()
    {
        QTemporaryDir home;
        ScreenLock lock(home.filePath("security"));
        lock.lock();
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, &lock, nullptr, nullptr, true));
        QVERIFY(!item("Pengaturan") && !item("openControls"));
        window->setProperty("booting", false);
        QTRY_VERIFY(item("lockScreen") && item("lockTime") && !item("statusStrip"));
        lock.setup("675420", "675420");
        lock.scanFinger();
        QVERIFY(lock.locked() && !lock.configured() && !lock.biometricUnlock());
        if (QGuiApplication::platformName() == "offscreen") window->resize(300, 380);
        capture("locked-compact");
        swipe({150, 110}, {150, 225});
        QVERIFY(lock.locked());
        swipe({150, 325}, {150, 175});
        QTRY_VERIFY(!lock.locked() && item("statusTime"));
        const auto winter = QDateTime::fromString("2026-01-01T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
        const auto summer = QDateTime::fromString("2026-07-01T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
        QCOMPARE(zones.format(winter, "Asia/Kathmandu", "HH:mm"), "05:45");
        QCOMPARE(zones.format(winter, "UTC-03:30", "HH:mm"), "20:30");
        QCOMPARE(zones.format(winter, "+0545", "HH:mm"), "05:45");
        QCOMPARE(zones.format(winter, "America/New_York", "HH:mm"), "19:00");
        QCOMPARE(zones.format(summer, "America/New_York", "h:mm AP"), "8:00 PM");
        QCOMPARE(zones.format(winter, "Asia/Jakarta", "offset"), "UTC+07:00");
        QVERIFY(!zones.zone("UTC+14:15").isValid() && !zones.zone("UTC+02:65").isValid());
        QVERIFY(zones.search("new york").contains("America/New_York"));
        QVERIFY(zones.search("jakarta").contains("Asia/Jakarta"));
        if (QGuiApplication::platformName() == "offscreen") window->resize(360, 800);
        click("Pengaturan");
        QTRY_VERIFY(item("settingsSearch"));
        item("settingsSearch")->setProperty("text", "zona");
        click("zoneSettings");
        QTRY_VERIFY(item("zoneSearch"));
        capture("zones");
        item("zoneSearch")->setProperty("text", "katHmandu");
        click("zone-Asia/Kathmandu");
        QTRY_COMPARE(window->property("timezone").toString(), "Asia/Kathmandu");
        QCOMPARE(QSettings().value("display/timezone").toString(), "Asia/Kathmandu");
        lock.lock();
        QTRY_VERIFY(item("lockTime"));
        QCOMPARE(item("lockTime")->property("text").toString(), window->property("clock").toString());
        capture("locked-topaz");
    }

    void radioProtocol()
    {
        QVERIFY(!Connectivity::simStatus("modem.generic.state : registered").second);
        const auto sim = QByteArray("modem.generic.sim : /org/freedesktop/ModemManager1/SIM/0\n");
        QVERIFY(Connectivity::simStatus(sim + "modem.generic.state : registered").second);
        QVERIFY(!Connectivity::simStatus(sim + "modem.generic.unlock-required : sim-puk").second);
        QVERIFY(!Connectivity::simStatus(sim + "modem.generic.state-failed-reason : sim-missing").second);
        QVERIFY(!Connectivity::simStatus(sim + "modem.generic.unlock-required : ph-net-pin\nmodem.generic.state : registered").second);
        QVERIFY(!Connectivity::simStatus("modem.generic.sim : /org/freedesktop/ModemManager1/SIM/\nmodem.generic.state : registered").second);
        QCOMPARE(MobileRadio::security(1, 0x100, 0), "wpa-psk");
        QCOMPARE(MobileRadio::security(1, 0x500, 0), "sae");
        QCOMPARE(MobileRadio::security(1, 0x200, 0), "unsupported");
        QCOMPARE(MobileRadio::security(0, 0, 0), "open");
        QVERIFY(!MobileRadio::validKey("wpa-psk", "short"));
        QVERIFY(!MobileRadio::validKey("open", "nonempty"));
        QVERIFY(!MobileRadio::validKey("unsupported", ""));
        QVERIFY(MobileRadio::validKey("wpa-psk", QString(8, 'x')));
        MobileRadio disabled(false);
        disabled.inspect(true);
        disabled.power("cell", true);
        disabled.accessory(-1);
        disabled.scan(true);
        disabled.join({});
        QVERIFY(disabled.state().isEmpty() && !disabled.busy());
    }

    void screenPin()
    {
        QTemporaryDir dir;
        const auto storage = dir.filePath("secret");
        const auto pin = QStringLiteral("085372");
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        {
            ScreenLock lock(storage);
            QVERIFY(lock.ready() && !lock.configured() && !lock.locked());
            ScreenLock other(storage);
            QVERIFY(!other.ready() && other.locked());
            lock.setup("12345", "12345");
            lock.setup("123456", "123457");
            QVERIFY(!lock.busy() && !lock.configured());
            QQmlApplicationEngine engine;
            QVERIFY(start(engine, inventory, nullptr, nullptr, &lock));
            click("Pengaturan");
            capture("security");
            click("pinSettingsLink");
            QTRY_VERIFY(item("pinInput") && item("pinConfirm"));
            for (const auto digit : pin) click(QStringLiteral("pin-") + digit);
            click("pin-Lanjut");
            for (const auto digit : pin) click(QStringLiteral("pin-") + digit);
            click("pinSubmit");
            QTRY_VERIFY_WITH_TIMEOUT(lock.configured() && !lock.busy(), 30000);
            QVERIFY(!lock.locked());
            QFile file(storage + "/pin");
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(!file.readAll().contains(pin.toUtf8()));
            QVERIFY(!(file.permissions() & (QFileDevice::ReadOther | QFileDevice::ReadGroup)));
            click("openControls");
            click("lockToggle");
            QTRY_VERIFY(item("lockScreen") && !item("statusStrip"));
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::keyClick(window, Qt::Key_N, Qt::AltModifier);
            QVERIFY(lock.locked() && window->property("panel").toString().isEmpty());
            capture("locked");
            swipe({160, 470}, {160, 240});
            QTRY_VERIFY(item("pinInput"));
            capture("locked-pad");
            item("pinInput")->setProperty("text", "372058");
            click("pinSubmit");
            QTRY_VERIFY_WITH_TIMEOUT(!lock.busy(), 30000);
            QVERIFY(lock.locked() && lock.message().contains("salah"));
        }
        {
            ScreenLock restarted(storage, 200);
            QVERIFY(restarted.configured() && restarted.ready() && restarted.locked());
            QTRY_COMPARE_WITH_TIMEOUT(restarted.remaining(), 0, 3000);
            restarted.unlock(pin);
            restarted.lock();
            QTRY_VERIFY_WITH_TIMEOUT(!restarted.busy(), 30000);
            QVERIFY(restarted.locked());
            restarted.unlock(pin);
            QTRY_VERIFY_WITH_TIMEOUT(!restarted.busy(), 30000);
            QVERIFY(!restarted.locked());
            QTRY_VERIFY(restarted.locked());
        }
        QFile invalid(storage + "/pin");
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("broken");
        invalid.close();
        ScreenLock closed(storage);
        QVERIFY(!closed.ready() && closed.locked());
        closed.setup(pin, pin);
        QVERIFY(closed.locked() && !closed.busy());
    }

    void deviceKeys()
    {
        QTemporaryDir dir;
        ScreenLock lock(dir.filePath("security"));
        DeviceKeys keys;
        qApp->installEventFilter(&lock);
        qApp->installEventFilter(&keys);
        connect(&keys, &DeviceKeys::powerPressed, &lock, &ScreenLock::toggleScreen);
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, &lock, nullptr, &keys));
        QSignalSpy volume(&keys, &DeviceKeys::volumeRequested);
        click("Pengaturan");
        QTest::keyClick(window, Qt::Key_PowerOff);
        QVERIFY(lock.screenOff() && lock.locked());
        QTRY_VERIFY(item("screenBlank"));
        QVERIFY(window->property("page").toString().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(lock.screenOff() && lock.locked());
        QTest::keyClick(window, Qt::Key_PowerOff);
        QVERIFY(!lock.screenOff() && lock.locked());
        QTRY_VERIFY(item("lockScreen") && !item("pinInput"));
        click("unlockAction");
        QVERIFY(!lock.locked() && !lock.configured());
        QTest::keyClick(window, Qt::Key_VolumeUp);
        QTest::keyClick(window, Qt::Key_VolumeDown);
        QCOMPARE(volume.size(), 2);
        QCOMPARE(volume.at(0).at(0).toInt(), 1);
        QCOMPARE(volume.at(1).at(0).toInt(), -1);
        QVERIFY(keys.volumeMessage().contains("belum tersedia"));
        QCOMPARE(keys.volumePercent(), -1);
        QVERIFY(!keys.volumeHeld());
        QTRY_VERIFY(item("volumeNotice"));
        QTest::qWait(1700);
        QTRY_VERIFY(!item("volumeNotice"));
        // A slow mixer completion must refresh the feedback after the key timer.
        QVERIFY(QMetaObject::invokeMethod(&keys, "volumeMessageChanged"));
        QTRY_VERIFY(item("volumeNotice"));
        QTest::qWait(1900);
        QTest::keyPress(window, Qt::Key_VolumeUp);
        QVERIFY(keys.volumeHeld());
        QTRY_VERIFY(item("volumeNotice") && item("volumeNotice")->property("compact").toBool());
        QTest::qWait(330);
        QVERIFY(item("volumeNotice")->width() <= 15);
        QVERIFY(item("volumeUnavailableMessage"));
        QVERIFY(item("volumeUnavailableMessage")->property("text").toString().contains("Pengendali volume"));
        QTest::keyRelease(window, Qt::Key_VolumeUp);
        QVERIFY(!keys.volumeHeld());
        capture("volume-slim");
        QTest::qWait(1900);
        lock.setup("837205", "837205");
        QTRY_VERIFY_WITH_TIMEOUT(!lock.busy() && lock.configured(), 30000);
        QTest::keyClick(window, Qt::Key_PowerOff);
        QTest::keyClick(window, Qt::Key_PowerOff);
        QVERIFY(lock.locked() && !lock.screenOff());
        lock.dismiss();
        QVERIFY(lock.locked());
        click("unlockAction");
        QTRY_VERIFY(item("pinInput"));
    }

    void displayControls()
    {
        QTemporaryDir backlight;
        QVERIFY(QDir(backlight.path()).mkdir("panel"));
        const auto write = [&](const QString &name, const QByteArray &data) {
            QFile file(backlight.filePath("panel/" + name));
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(write("max_brightness", "1000\n"));
        QVERIFY(write("brightness", "250\n"));
        DisplayBrightness disabled(false, backlight.path());
        QCOMPARE(disabled.percent(), -1);
        QVERIFY(!disabled.writable());
        disabled.setPercent(80);
        DisplayBrightness brightness(true, backlight.path());
        QCOMPARE(brightness.percent(), 25);
        QVERIFY(brightness.writable());
        QVERIFY(brightness.message().isEmpty());
        brightness.setPercent(0);
        QCOMPARE(brightness.percent(), 0);
        brightness.setPercent(25);
        brightness.setPercent(-1);
        brightness.setPercent(101);
        QCOMPARE(brightness.percent(), 25);
        VolumeFixture keys;
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, nullptr, nullptr, &keys, false, &brightness));
        click("openControls");
        QTRY_VERIFY(keys.refreshes > 0);
        auto *light = item("brightnessControlSlider");
        auto *sound = item("volumeControlSlider");
        QVERIFY(light && sound && light->isEnabled() && sound->isEnabled());
        QVERIFY(light->width() >= 44 && light->height() > light->width());
        QVERIFY(qAbs(light->mapToScene(QPointF{}).y() - sound->mapToScene(QPointF{}).y()) < 1);
        QCOMPARE(light->property("value").toInt(), 25);
        QCOMPARE(sound->property("value").toInt(), 45);
        light->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(brightness.percent(), 26);
        sound->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(keys.value, 46);
        const auto top = light->mapToScene(QPointF(light->width() / 2, 5)).toPoint();
        const auto bottom = light->mapToScene(QPointF(light->width() / 2, light->height() - 5)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, bottom);
        QTest::mouseMove(window, top, 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, top);
        QVERIFY(brightness.percent() > 90);
        capture("control-levels");
        QVERIFY(QFile::remove(backlight.filePath("panel/brightness")));
        brightness.setPercent(60);
        QCOMPARE(brightness.percent(), -1);
        QVERIFY(!brightness.writable());
        QVERIFY(!QFile::exists(backlight.filePath("panel/brightness")));
        QVERIFY(!brightness.message().isEmpty());
        QTRY_VERIFY(!light->isEnabled());
        QTRY_VERIFY(item("brightnessMessage"));
        QVERIFY(item("brightnessMessage")->property("text").toString().contains("tidak dapat diubah"));
        keys.value = -1;
        keys.status = "Audio belum tersedia. Pustaka ALSA tidak dapat dimuat.";
        emit keys.volumeChanged();
        QTRY_VERIFY(!sound->isEnabled());
        QTRY_VERIFY(item("volumeMessage"));
        QVERIFY(item("volumeMessage")->property("text").toString().contains("ALSA"));
        capture("control-unavailable");
        dismissSystemPanel();
        keys.value = 45;
        emit keys.volumeChanged();
        emit keys.volumeRequested(1);
        QTRY_VERIFY(item("volumeNotice"));
        capture("volume-glass");
        QCOMPARE(item("volumeNotice")->property("percent").toInt(), 45);
        emit keys.volumeRequested(1);
        emit keys.volumeRequested(1);
        emit keys.volumeRequested(1);
        QTRY_VERIFY(item("volumeNotice")->property("compact").toBool());
        settle();
        QCOMPARE(item("volumeNotice")->width(), qreal(14));
        capture("volume-level-slim");
        QTest::qWait(1900);
        if (QGuiApplication::platformName() == "offscreen") window->resize(300, 380);
        QTRY_COMPARE(item("statusStrip")->width(), qreal(window->width()));
        click("openControls");
        click("settingsToggle");
        QVERIFY(window->property("panel").toString().isEmpty());
        QVERIFY(write("max_brightness", "0\n"));
        QVERIFY(write("brightness", "0\n"));
        brightness.refresh();
        QCOMPARE(brightness.percent(), -1);
        QVERIFY(!brightness.writable());
        QVERIFY(write("max_brightness", "200\n"));
        QVERIFY(write("brightness", "100\n"));
        brightness.refresh();
        QCOMPARE(brightness.percent(), 50);
        brightness.setPercent(75);
        QCOMPARE(brightness.percent(), 75);
        QVERIFY(write("brightness", "+9\n"));
        brightness.refresh();
        QCOMPARE(brightness.percent(), -1);
        QVERIFY(!brightness.writable());
        QVERIFY(write("brightness", "100\n"));
        if (geteuid() != 0) {
            QVERIFY(QFile::setPermissions(backlight.filePath("panel/brightness"), QFileDevice::ReadOwner));
            brightness.refresh();
            QCOMPARE(brightness.percent(), 50);
            QVERIFY(!brightness.writable());
            brightness.setPercent(10);
            QCOMPARE(brightness.percent(), 50);
            QVERIFY(!brightness.message().isEmpty());
        }
    }

    void missingAlsa()
    {
        DeviceKeys keys(true, {}, nullptr, temp.filePath("missing-alsa"));
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, nullptr, nullptr, &keys));
        qApp->installEventFilter(&keys);
        keys.refreshVolume();
        QTRY_VERIFY(!keys.volumeBusy());
        QCOMPARE(keys.volumePercent(), -1);
        QVERIFY(keys.volumeStatus().contains("ALSA"));
        QTest::keyPress(window, Qt::Key_VolumeUp);
        QTRY_VERIFY(!keys.volumeBusy());
        QTRY_VERIFY(item("volumeUnavailableMessage"));
        QVERIFY(item("volumeUnavailableMessage")->property("text").toString().contains("ALSA"));
        QTRY_VERIFY(item("volumeNotice")->property("compact").toBool());
        settle();
        QVERIFY(item("volumeUnavailableMessage"));
        capture("volume-alsa-unavailable");
        QTest::keyRelease(window, Qt::Key_VolumeUp);
        click("openControls");
        QTRY_VERIFY(!keys.volumeBusy());
        QVERIFY(item("volumeControlSlider") && !item("volumeControlSlider")->isEnabled());
        QVERIFY(item("volumeMessage")->property("text").toString().contains("ALSA"));
        QVERIFY(item("wifiQuickPower") && !item("wifiQuickPower")->isEnabled());
        QVERIFY(item("btQuickPower") && !item("btQuickPower")->isEnabled());
        keys.setVolume(10);
        keys.setVolume(90);
        QTRY_VERIFY(!keys.volumeBusy());
        QCOMPARE(keys.volumePercent(), -1);
        QVERIFY(keys.volumeStatus().contains("ALSA"));
    }

    void animationsUnderPressure()
    {
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        const auto restore = qScopeGuard([this] { memory.sample(); });
        memory.update("MemTotal: 4194304 kB\nMemAvailable: 32768 kB\n", "VmRSS: 131072 kB\n");
        QVERIFY(memory.low());
        QVERIFY(window->property("opaque").toBool());
        QVERIFY(!window->property("reduced").toBool());
        click("Pengaturan", false);
        QVERIFY(window->property("animating").toBool());
        settle();
        QCOMPARE(window->property("reveal").toReal(), qreal(1));
        click("home");
        settle();
        QCOMPARE(window->property("reveal").toReal(), qreal(0));
    }

    void motionChoreography()
    {
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        const bool wasReduced = window->property("motionSetting").toBool();
        if (wasReduced)
            QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("motion"))));
        const auto api = window->rendererInterface()->graphicsApi();
        QCOMPARE(window->property("spatialMotion").toBool(), api != QSGRendererInterface::Software && api != QSGRendererInterface::Unknown);
        QSignalSpy reveal(window, SIGNAL(revealChanged()));
        click("Berkas", false);
        QVERIFY(window->property("iconTransition").toBool());
        QVERIFY(window->property("animating").toBool());
        const auto origin = window->property("launchBounds").toRectF();
        QVERIFY(origin.width() > 40 && origin.width() <= 80 && origin.height() > 40);
        QTest::qWait(100);
        auto *surface = item("appSurface");
        QVERIFY(surface);
        QCOMPARE(surface->x(), std::round(surface->x()));
        QCOMPARE(surface->y(), std::round(surface->y()));
        const auto captures = qEnvironmentVariable("ORCA_CAPTURES");
        if (!captures.isEmpty())
            QVERIFY(window->grabWindow().save(captures + "/motion-app-opening.png"));
        settle();
        QVERIFY(reveal.size() > 1);
        QCOMPARE(surface->property("scaleX").toReal(), qreal(1));
        QCOMPARE(surface->property("scaleY").toReal(), qreal(1));
        QCOMPARE(surface->x(), qreal(0));
        QCOMPARE(surface->y(), qreal(0));
        click("home", false);
        QVERIFY(window->property("animating").toBool());
        settle();
        QVERIFY(!item("appSurface"));
        click("homeSearch", false);
        QTRY_VERIFY(window->property("keyboardAnimating").toBool());
        settle();
        QVERIFY(item("keyboardPanel") && item("searchKeys"));
        QCOMPARE(item("keyboardPanel")->property("progress").toReal(), qreal(1));
        tapKeyboardKey("Selesai");
        QTRY_VERIFY(!item("searchKeys"));
        QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("motion"))));
        QVERIFY(window->property("reduced").toBool());
        click("Berkas", false);
        QVERIFY(!window->property("animating").toBool());
        QCOMPARE(window->property("reveal").toReal(), qreal(1));
        click("home");
        click("homeSearch");
        QVERIFY(!window->property("keyboardAnimating").toBool());
        QCOMPARE(item("keyboardPanel")->property("progress").toReal(), qreal(1));
        tapKeyboardKey("Selesai");
        QTRY_VERIFY(!item("searchKeys"));
        if (!wasReduced)
            QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("motion"))));
    }

    void gestures()
    {
        QTemporaryDir root;
        QVERIFY(QDir(root.path()).mkdir("sub"));
        Inventory inventory(root.path(), qEnvironmentVariable("ORCA_DATABASE"));
        PackageOps ops(5000, {});
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, &ops));
        const int w = window->width(), h = window->height();
        const QPoint bottom(w / 2, h - 12), up(w / 2, h - 165);
        const auto page = [this] { return window->property("page").toString(); };
        const auto panel = [this] { return window->property("panel").toString(); };
        openRecentApps();
        QCOMPARE(panel(), "recent");
        dismissSystemPanel();
        click("Berkas");
        click("file-0");
        QCOMPARE(inventory.folder(), "sub");
        swipe({4, h / 2}, {w / 2, h / 2});
        QCOMPARE(inventory.folder(), ".");
        QCOMPARE(page(), "Berkas");
        swipe(bottom, bottom - QPoint(0, 17));
        QCOMPARE(page(), "Berkas");
        auto *touch = QTest::createTouchDevice();
        QSignalSpy lifted(window, SIGNAL(liftChanged()));
        QVERIFY(lifted.isValid());
        QTest::touchEvent(window, touch).press(0, bottom, window);
        // Queue release with the move so a slow renderer cannot turn this swipe into a hold.
        auto drag = QTest::touchEvent(window, touch, false);
        drag.move(0, up, window).commit(false);
        drag.release(0, up, window).commit();
        QTRY_COMPARE(page(), QString());
        QVERIFY(!lifted.isEmpty());
        settle();
        QVERIFY(inventory.entries().isEmpty());
        click("Paket Alpine");
        QTRY_COMPARE(inventory.packages().size(), 22);
        swipe(bottom, bottom + QPoint(124, 0));
        QCOMPARE(page(), "Berkas");
        QVERIFY(inventory.packages().isEmpty());
        swipe(bottom, bottom - QPoint(124, 0));
        QCOMPARE(page(), "Paket Alpine");
        swipe(bottom, up, 355);
        QCOMPARE(panel(), "recent");
        dismissSystemPanel();
        QCOMPARE(page(), "Paket Alpine");
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, bottom);
        QTest::mouseMove(window, up, 15);
        QTRY_VERIFY(window->property("lift").toReal() > 0);
        QTest::qSleep(320); // No frame can deliver the QML hold timer before release.
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, up, 0);
        settle();
        QCOMPARE(panel(), "recent");
        capture("recent");
        click("recent-Berkas");
        QCOMPARE(page(), "Berkas");
        swipe({4, h / 2}, {w / 2, h / 2});
        QCOMPARE(page(), QString());
        swipe({w - 30, 16}, {w - 32, 48});
        QCOMPARE(panel(), QString());
        swipe({w - 30, 16}, {w - 32, 168});
        QCOMPARE(panel(), "controls");
        QVERIFY(!item("availableRam"));
        capture("controls");
        QVERIFY(!item("motionToggle") && !item("opacityToggle"));
        swipe(bottom, up);
        QCOMPARE(panel(), QString());
        click("Pengaturan");
        QTRY_VERIFY(item("settingsSearch"));
        item("settingsSearch")->setProperty("text", "aksesibilitas");
        click("motion");
        click("opacity");
        QVERIFY(window->property("motionSetting").toBool() && window->property("opacitySetting").toBool());
        click("motion");
        click("opacity");
        memory.update("MemTotal: 4194304 kB\nMemAvailable: 102400 kB\n", {});
        QVERIFY(!window->property("reduced").toBool() && window->property("opaque").toBool());
        QCOMPARE(window->property("unread").toInt(), 0);
        QVERIFY(!item("noticeBanner"));
        memory.sample();
        click("home");
        QTRY_COMPARE(page(), QString());
        QVERIFY(!item("noticeBanner"));
        click("openControls");
        QCOMPARE(panel(), "controls");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(panel(), QString());
        settle();
        openRecentApps();
        settle();
        auto *card = item("recent-Berkas");
        QVERIFY(card);
        card->forceActiveFocus(Qt::TabFocusReason);
        QTest::qWait(60);
        const auto center = card->mapToScene(card->boundingRect().center()).toPoint();
        QVERIFY(window->contentItem()->boundingRect().contains(center));
        swipe(center, center - QPoint(0, 125));
        QTRY_VERIFY(!item("recent-Berkas"));
        dismissSystemPanel();
    }

    void networkSettings()
    {
        const auto write = [&](const QString &path, const QByteArray &data) {
            QFile file(temp.filePath(path));
            QVERIFY(QDir().mkpath(QFileInfo(file).path()));
            QVERIFY(file.open(QFile::WriteOnly));
            QCOMPARE(file.write(data), data.size());
        };
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        if (QGuiApplication::platformName() == "offscreen")
            window->resize(360, 640);
        QTRY_VERIFY(item("statusStrip")->width() <= window->width());
        click("openControls");
        click("networkToggle");
        QTRY_VERIFY(item("networkPage"));
        QCOMPARE(connectivity.wifi(), "unavailable");
        QCOMPARE(connectivity.bluetooth(), "unavailable");
        QCOMPARE(connectivity.ethernet(), "unavailable");
        QVERIFY(!item("ethernetButton") && !connectivity.setEthernet(true));
        capture("network");
        click("home");
        QTRY_VERIFY(item("settingsSearch"));
        item("settingsSearch")->setProperty("text", "wifi");
        QTRY_VERIFY(item("networkSettings") && !item("theme"));
        click("networkSettings");
        QTRY_VERIFY(item("networkPage"));
        QVERIFY(QDir().mkpath(temp.filePath("sys/class/net/wlan0/wireless")));
        QVERIFY(QDir().mkpath(temp.filePath("sys/class/bluetooth/hci0")));
        write("preview/state", "off");
        write("preview/request", "unchanged");
        connectivity.refresh();
        QCOMPARE(connectivity.wifi(), "detected");
        QVERIFY(item("wifiStatus") && item("cellularStatus") && item("batteryIcon"));
        write("sys/class/net/wlan0/operstate", "up");
        write("sys/class/net/wlan0/carrier", "1");
        connectivity.refresh();
        QCOMPARE(connectivity.wifi(), "connected");
        const QByteArray report = "modem.generic.state : registered\nmodem.generic.signal-quality.recent : yes\n"
                                  "modem.generic.signal-quality.value : 63\n";
        QCOMPARE(Connectivity::parseQuality(report), 63);
        QCOMPARE(Connectivity::parseQuality(QByteArray(report).replace("63", "120")), -1);
        QCOMPARE(Connectivity::parseQuality(QByteArray(report).replace("yes", "no")), -1);
        QCOMPARE(Connectivity::parseQuality(QByteArray(report).replace("registered", "searching")), -1);
        QCOMPARE(connectivity.bluetooth(), "detected");
        write("sys/class/rfkill/rfkill0/type", "wlan");
        connectivity.refresh();
        QCOMPARE(connectivity.wifi(), "unknown");
        write("sys/class/rfkill/rfkill0/hard", "0");
        write("sys/class/rfkill/rfkill0/soft", "0");
        connectivity.refresh();
        QCOMPARE(connectivity.wifi(), "connected");
        QTRY_VERIFY(item("ethernetButton") && item("ethernetButton")->isEnabled());
        click("ethernetButton");
        QFile request(temp.filePath("preview/request"));
        QVERIFY(request.open(QIODevice::ReadOnly));
        QCOMPARE(request.readAll(), "unchanged");
        write("sys/class/rfkill/rfkill1/type", "wlan");
        QVERIFY(QDir(temp.filePath("sys/class/rfkill/rfkill0")).removeRecursively());
        write("sys/class/rfkill/rfkill1/soft", "1");
        write("sys/class/rfkill/rfkill2/type", "bluetooth");
        write("sys/class/rfkill/rfkill2/hard", "1");
        write("preview/state", "connecting");
        connectivity.refresh();
        QCOMPARE(connectivity.wifi(), "soft-blocked");
        QCOMPARE(connectivity.bluetooth(), "hard-blocked");
        QVERIFY(!connectivity.setEthernet(false));
        QTRY_VERIFY(!item("ethernetButton")->isEnabled());
        write("preview/state", "connected 10.0.2.15");
        connectivity.refresh();
        QCOMPARE(connectivity.ipv4(), "10.0.2.15");
        QTRY_VERIFY(item("ethernetStatus")->property("text").toString().contains(connectivity.ipv4()));
        QCOMPARE(item("ethernetButton")->property("text").toString(), "Putuskan");
        write("preview/state", "connected invalid");
        connectivity.refresh();
        QVERIFY(connectivity.ipv4().isEmpty() && !item("ethernetButton"));
        write("preview/state", "error");
        connectivity.refresh();
        QTRY_VERIFY(item("ethernetButton") && item("ethernetButton")->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item("settingsSearch"));
    }

    void graphicsTelemetry()
    {
        QCOMPARE(SystemInfo::graphicsStatus("software")["acceleration"].toString(), "cpu");
        for (const auto &renderer : {"llvmpipe (LLVM)", "softpipe", "swrast", "SwiftShader Device", "lavapipe"})
            QCOMPARE(SystemInfo::graphicsStatus("OpenGL", "Mesa", renderer)["acceleration"].toString(), "cpu");
        const auto reported = SystemInfo::graphicsStatus("OpenGL", "Mesa", "Adreno (TM) 610");
        QCOMPARE(reported["acceleration"].toString(), "unknown");
        QVERIFY(reported["message"].toString().contains("belum diverifikasi"));
        QCOMPARE(SystemInfo::graphicsStatus("OpenGL", {}, "Mesa\nrenderer\r")["renderer"].toString(), "Mesarenderer");
        QCOMPARE(SystemInfo::graphicsStatus("OpenGL", {}, QString(200, 'x'))["renderer"].toString().size(), 160);
        const auto previousBackend = qgetenv("ORCA_DISPLAY_BACKEND");
        const bool hadBackend = qEnvironmentVariableIsSet("ORCA_DISPLAY_BACKEND");
        const auto restoreBackend = qScopeGuard([previousBackend, hadBackend] {
            if (hadBackend) qputenv("ORCA_DISPLAY_BACKEND", previousBackend);
            else qunsetenv("ORCA_DISPLAY_BACKEND");
        });
        qputenv("ORCA_DISPLAY_BACKEND", QByteArray("drm-dumb\n/") + QByteArray(40, 'x'));
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        QTRY_VERIFY(window->property("graphicsInfo").toMap().value("api").toString() != "unknown");
        const auto actual = window->property("graphicsInfo").toMap();
        QCOMPARE(actual.value("platform").toString(), QGuiApplication::platformName());
        const auto presentation = actual.value("presentation").toString();
        QVERIFY(presentation.startsWith("drm-dumb") && presentation.size() <= 32);
        QVERIFY(!presentation.contains('\n') && !presentation.contains('/'));
        if (window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QCOMPARE(actual.value("acceleration").toString(), "cpu");
        click("Pengaturan");
        click("aboutPhone");
        QTRY_VERIFY(item("renderingDetails"));
        auto cpu = SystemInfo::graphicsStatus("OpenGL", "Mesa", "llvmpipe (LLVM)");
        QVERIFY(window->setProperty("graphicsInfo", cpu));
        QTRY_VERIFY(item("renderingDetails")->property("text").toString().contains("Rendering CPU"));
        QVERIFY(item("renderingDetails")->property("text").toString().contains("llvmpipe"));
        auto *details = item("renderingDetails");
        item("aboutPage")->setProperty("contentY", details->mapToItem(item("aboutPage"), QPointF{}).y());
        capture("graphics-cpu");
        QVERIFY(window->setProperty("graphicsInfo", reported));
        QTRY_VERIFY(details->property("text").toString().contains("belum diverifikasi"));
        QVERIFY(window->setProperty("graphicsInfo", SystemInfo::graphicsStatus("unknown")));
        QTRY_COMPARE(window->property("graphicsInfo").toMap().value("api").toString(), "unknown");
        QTRY_VERIFY(details->property("text").toString().contains("API rendering belum tersedia"));
    }

    void frameTiming()
    {
        QCOMPARE(FrameTiming::statistics({})["samples"].toInt(), 0);
        QCOMPARE(FrameTiming::statistics({0, -1})["samples"].toInt(), 0);
        const auto stats = FrameTiming::statistics({50000000, 16000000, 33000000, 16667000});
        QCOMPARE(stats["samples"].toInt(), 4);
        QCOMPARE(stats["medianMs"].toDouble(), 24.8335);
        QCOMPARE(stats["p95Ms"].toDouble(), 50.0);
        QCOMPARE(stats["overBudget"].toInt(), 3);
        QCOMPARE(FrameTiming::statistics({17000000})["p95Ms"].toDouble(), 17.0);
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        auto *timing = qobject_cast<FrameTiming *>(window->property("frameTiming").value<QObject *>());
        QVERIFY(timing);
        QSignalSpy published(timing, &FrameTiming::changed);
        QSignalSpy presented(window, &QQuickWindow::frameSwapped);
        timing->track(true);
        window->contentItem()->setOpacity(0.99);
        QTRY_VERIFY(presented.size() > 0);
        const auto first = presented.size();
        window->contentItem()->setOpacity(0.98);
        QTRY_VERIFY(presented.size() > first);
        timing->track(false);
        QCOMPARE(published.size(), 1);
        QVERIFY(timing->summary()["samples"].toInt() > 0);
        QVERIFY(timing->summary()["renderSamples"].toInt() > 0);
        QVERIFY(timing->summary()["renderMedianMs"].toDouble() > 0);
        QVERIFY(timing->summary()["renderP95Ms"].toDouble() >=
                timing->summary()["renderMedianMs"].toDouble());
        QVERIFY(timing->summary().contains("processCpuPercent"));
        QVERIFY(timing->summary()["processCpuPercent"].toDouble() >= 0);
        const auto count = timing->summary()["samples"].toInt();
        const auto renderCount = timing->summary()["renderSamples"].toInt();
        window->contentItem()->setOpacity(1.0);
        QTest::qWait(30);
        QCOMPARE(timing->summary()["samples"].toInt(), count);
        QCOMPARE(timing->summary()["renderSamples"].toInt(), renderCount);
        auto *scroller = new QObject;
        timing->scrolling(scroller, true);
        timing->track(false); // A stationary navigation surface can still be scrolling.
        const auto beforeScroll = presented.size();
        window->contentItem()->setOpacity(0.97);
        QTRY_VERIFY(presented.size() > beforeScroll);
        const auto duringScroll = presented.size();
        window->contentItem()->setOpacity(0.96);
        QTRY_VERIFY(presented.size() > duringScroll);
        delete scroller; // Unloading a page must end its measurement.
        QCOMPARE(published.size(), 2);
        QVERIFY(timing->summary()["samples"].toInt() > count);
        window->contentItem()->setOpacity(1.0);
    }

    void presentationTiming()
    {
        QQuickWindow target;
        FrameTiming timing(&target);
        timing.recordPresentation(1000000, 2000000, 3000000, 4000000);
        QCOMPARE(timing.summary()["blitSubmitSamples"].toInt(), 0);
        timing.track(true);
        timing.recordPresentation(0, 2000000, 3000000, 4000000);
        timing.recordPresentation(1000000, -1, 3000000, 4000000);
        QCOMPARE(timing.summary()["blitSubmitSamples"].toInt(), 0);
        for (qint64 i = 1; i <= 241; ++i)
            timing.recordPresentation(i * 1000000, i * 2000000, i * 3000000, i * 4000000);
        const auto summary = timing.summary();
        for (const auto *key : {"blitSubmitSamples", "gpuWaitSamples", "kmsSubmitSamples", "flipWaitSamples"})
            QCOMPARE(summary[key].toInt(), 240);
        QCOMPARE(summary["blitSubmitMedianMs"].toDouble(), 121.5);
        QCOMPARE(summary["blitSubmitP95Ms"].toDouble(), 229.0);
        QCOMPARE(summary["gpuWaitMedianMs"].toDouble(), 243.0);
        QCOMPARE(summary["kmsSubmitMedianMs"].toDouble(), 364.5);
        QCOMPARE(summary["flipWaitMedianMs"].toDouble(), 486.0);
        timing.track(false);
        const auto stopped = timing.summary();
        timing.recordPresentation(1000000000, 2000000000, 3000000000, 4000000000);
        QCOMPARE(timing.summary(), stopped);
    }

    void deviceDetails()
    {
        QVERIFY(CpuAffinity::preferred({}).isEmpty());
        QVERIFY(CpuAffinity::preferred({{0, 1024}, {1, 1024}}).isEmpty());
        QVERIFY(CpuAffinity::preferred({{0, 0}, {1, 1024}}).isEmpty());
        QVERIFY(CpuAffinity::preferred({{0, 512}, {1, 1025}}).isEmpty());
        QCOMPARE(CpuAffinity::preferred({{0, 512}, {1, 512}, {4, 1024}, {5, 1024}}),
                 QList<int>({4, 5}));
        QCOMPARE(CpuAffinity::preferred({{1, 512}, {6, 1024}}), QList<int>({6}));
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto write = [&](const QString &path, const QByteArray &data) {
            QFile file(root.filePath(path));
            QVERIFY(QDir().mkpath(QFileInfo(file).path()));
            QVERIFY(file.open(QFile::WriteOnly));
            QCOMPARE(file.write(data), data.size());
        };
        auto info = SystemInfo::collect(root.path());
        for (const auto key : {"model", "board", "os", "version", "soc", "bootLog", "inputStatus"})
            QVERIFY(info[key].toString().isEmpty());
        write("proc/device-tree/compatible", QByteArrayLiteral("qcom,device\0qcom,bengal\0"));
        write("proc/device-tree/model", QByteArrayLiteral("Example device\0"));
        QCOMPARE(SystemInfo::collect(root.path())["board"].toString(), "bengal");
        QCOMPARE(SystemInfo::collect(root.path())["model"].toString(), "Example device");
        write("vendor/build.prop", "ro.product.model=23021RAA2Y\nro.board.platform=bengal\nro.soc.model=SM6225\n");
        write("etc/os-release", "PRETTY_NAME=\"Alpine Linux\"\n");
        write("etc/orca-release", "preview-fixture\n");
        info = SystemInfo::collect(root.path());
        QCOMPARE(info["model"].toString(), "23021RAA2Y");
        QCOMPARE(info["board"].toString(), "bengal");
        QCOMPARE(info["soc"].toString(), "SM6225");
        QCOMPARE(info["os"].toString(), "Alpine Linux");
        QCOMPARE(info["version"].toString(), "preview-fixture");
        write("sys/devices/system/cpu/online", "0-3\n");
        write("sys/devices/system/cpu/possible", "0-7\n");
        QCOMPARE(SystemInfo::collect(root.path())["cpuOnline"].toString(), "0-3");
        QCOMPARE(SystemInfo::collect(root.path())["cpuPossible"].toString(), "0-7");
        write("run/orca/input-status", "Touchscreen belum tersedia\nI2C SE2 belum terikat\n");
        QCOMPARE(SystemInfo::collect(root.path())["inputStatus"].toString(),
                 "Touchscreen belum tersedia\nI2C SE2 belum terikat");
        write("run/orca/input-status", QByteArray(513, 'x'));
        QVERIFY(SystemInfo::collect(root.path())["inputStatus"].toString().isEmpty());
        write("proc/device-tree/model", QByteArrayLiteral("linux,dummy-virt\0"));
        write("proc/device-tree/compatible", QByteArrayLiteral("linux,dummy-virt\0other\0"));
        info = SystemInfo::collect(root.path());
        QCOMPARE(info["model"].toString(), "QEMU virt");
        QCOMPARE(info["board"].toString(), "linux,dummy-virt");
        QVERIFY(info["soc"].toString().isEmpty());
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        if (QGuiApplication::platformName() == "offscreen")
            window->resize(360, 640);
        QVERIFY(window->setProperty("booting", true));
        QTRY_VERIFY(item("bootScreen"));
        QTRY_VERIFY(item("bootPulse") && item("bootContinue"));
        // Observe the animation before capture() yields to the event loop.
        // A slow offscreen run can finish the entire boot screen in that call.
        auto *pulse = item("bootPulse");
        bool moved = pulse->x() > 1;
        QObject observer;
        connect(pulse, &QQuickItem::xChanged, &observer, [pulse, &moved] {
            moved |= pulse->x() > 1;
        });
        QTRY_VERIFY(item("bootContinue") && item("bootContinue")->mapToScene(
            item("bootContinue")->boundingRect().bottomLeft()).y() <= window->height());
        capture("boot");
        QTRY_VERIFY(moved);
        QTRY_VERIFY_WITH_TIMEOUT(!item("bootScreen"), 6000);
        auto diagnosticInfo = SystemInfo::collect();
        QVERIFY(!item("inputDiagnostic"));
        diagnosticInfo["inputStatus"] = "Touchscreen belum tersedia\nTLMM khaje-pinctrl\n"
                                      "GCC gcc-khaje\nQUP geni_se_qup\nI2C SE2 belum terikat";
        QVERIFY(window->setProperty("systemInfo", diagnosticInfo));
        QTRY_VERIFY(item("inputDiagnostic"));
        QVERIFY(item("inputDiagnostic")->height() > 40);
        QVERIFY(item("inputDiagnostic")->mapToScene(
            item("inputDiagnostic")->boundingRect().bottomRight()).y() < window->height());
        diagnosticInfo["inputStatus"] = QString{};
        QVERIFY(window->setProperty("systemInfo", diagnosticInfo));
        QTRY_VERIFY(!item("inputDiagnostic"));
        click("Pengaturan");
        click("aboutPhone");
        QTRY_VERIFY(item("aboutPage"));
        const auto properties = SystemInfo::collect();
        QVERIFY(!properties["kernel"].toString().isEmpty());
#ifdef ORCA_BUILD_ID
        QVERIFY(properties["build"].toString().startsWith("host-") || properties["build"].toString().startsWith("qt-arm64-"));
#endif
        for (const auto key : {"model", "board", "kernel", "arch", "os", "qt", "build"}) {
            auto *label = item(QStringLiteral("info-") + key);
            QVERIFY(label);
            const auto expected = properties[key].toString();
            QCOMPARE(label->property("text").toString(), expected.isEmpty() ? "Tidak tersedia" : expected);
        }
        capture("about");
        click("home");
        QTRY_VERIFY(item("settingsSearch"));
        click("home");
        click("openControls");
        click("settingsToggle");
        click("aboutPhone");
        QTRY_VERIFY(item("aboutPage"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item("settingsSearch"));
    }

    void systemPanels()
    {
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        const bool offscreen = QGuiApplication::platformName() == "offscreen";
        if (offscreen)
            window->resize(360, 640);
        const auto panel = [this] { return window->property("panel").toString(); };
        const auto count = [this] { return item("noticeList") ? item("noticeList")->property("count").toInt() : -1; };
        swipe({34, 8}, {36, 160});
        QCOMPARE(panel(), "notifications");
        QTRY_VERIFY(item("emptyNotifications"));
        capture("notifications-empty");
        QVERIFY(!item("tryNotice") && !item("dismissPanel"));
        QVERIFY(QMetaObject::invokeMethod(window, "tryNotice"));
        QTRY_COMPARE(count(), 1);
        QCOMPARE(window->property("unread").toInt(), 0);
        capture("notifications");
        click("notice-0");
        QCOMPARE(window->property("page").toString(), "Pengaturan");
        capture("preferences");
        auto *search = item("settingsSearch");
        QVERIFY(search);
        click("settingsSearch");
        QTRY_VERIFY(item("searchKeys"));
        typeLetters("kernel");
        QCOMPARE(search->property("text").toString(), "kernel");
        QTRY_VERIFY(item("aboutPhone") && !item("theme"));
        capture("touch-search");
        click("key-Hapus");
        QCOMPARE(search->property("text").toString(), "kerne");
        click("key-Selesai");
        QTRY_VERIFY(!item("searchKeys"));
        search->setProperty("text", "tak-dikenal");
        QTRY_VERIFY(item("noSettings"));
        click("clearSearch");
        QCOMPARE(search->property("text").toString(), QString());
        QTRY_VERIFY(item("largeText"));
        click("largeText");
        QVERIFY(window->property("largeText").toBool());
        click("largeText");
        search->setProperty("text", "  NOTIFIKASI ");
        QTRY_VERIFY(item("banners") && !item("theme"));
        capture("search");
        click("testNotice");
        QTRY_VERIFY(item("noticeBanner") && item("noticeCount"));
        capture("banner");
        QVERIFY(item("bannerAppIcon") && !item("dismissBanner"));
        const auto bannerCenter = item("noticeBanner")->mapToScene(item("noticeBanner")->boundingRect().center()).toPoint();
        swipe(bannerCenter, bannerCenter - QPoint(0, 100));
        QTRY_VERIFY(!item("noticeBanner") && item("noticeCount"));
        click("testNotice");
        click("noticeBanner");
        QTRY_VERIFY(!item("noticeBanner"));
        QCOMPARE(window->property("unread").toInt(), 1);
        click("openControls");
        QCOMPARE(panel(), "controls");
        capture("portrait-controls");
        click("quietToggle");
        QVERIFY(window->property("quiet").toBool());
        click("openNotifications");
        QTRY_COMPARE(count(), 3);
        QVERIFY(!item("removeNotice-0") && !item("dismissPanel"));
        swipeNotificationAway();
        QTRY_COMPARE(count(), 2);
        swipeNotificationAway();
        QTRY_COMPARE(count(), 1);
        swipeNotificationAway();
        QTRY_COMPARE(count(), 0);
        dismissSystemPanel();
        click("testNotice");
        QVERIFY(!item("noticeBanner") && item("noticeCount"));
        click("openControls");
        click("quietToggle");
        QVERIFY(!window->property("quiet").toBool());
        QVERIFY(!item("dimming"));
        click("settingsToggle");
        QCOMPARE(panel(), QString());
        click("banners");
        click("testNotice");
        QVERIFY(!item("noticeBanner"));
        click("banners");
        click("clearSearch");
        search->setProperty("text", "gestur");
        QTRY_VERIFY(item("gestureHelp") && item("gestureHelp")->mapToScene(QPointF()).y() < 240);
        click("gestureHelp");
        QVERIFY(item("gestureHelp")->property("expanded").toBool());
        capture("gestures");
        search->setProperty("text", "pusat kontrol");
        capture("control-search");
        QTRY_VERIFY(item("controlsLink") && !item("gestureHelp"));
        click("controlsLink");
        QCOMPARE(panel(), "controls");
        dismissSystemPanel();
        click("home");
        click("openNotifications");
        QTRY_COMPARE(count(), 2);
        for (int i = 0; i < 21; ++i)
            QVERIFY(QMetaObject::invokeMethod(window, "tryNotice"));
        QTRY_COMPARE(count(), 20);
        if (offscreen)
            window->resize(300, 380);
        capture("compact-notifications");
        click("clearNotices");
        QTRY_COMPARE(count(), 0);
        dismissSystemPanel();
    }

    void backgroundAndPaging()
    {
        QTemporaryDir root;
        for (int i = 0; i <= Inventory::pageSize; ++i) {
            QFile file(root.filePath(QString::number(i)));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        Inventory inventory(root.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        if (QGuiApplication::platformName() == "offscreen") {
            window->resize(300, 380);
            QTRY_COMPARE(window->contentItem()->width(), 300);
        }
        click("openControls");
        capture("compact-controls");
        dismissSystemPanel();
        click("Berkas");
        QTRY_COMPARE(inventory.entries().size(), Inventory::pageSize);
        click("nextPage");
        QTRY_COMPARE(inventory.entries().size(), 1);
        window->hide();
        QTRY_VERIFY(inventory.entries().isEmpty() && !inventory.loading());
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(inventory.entries().size(), 1);
        QCOMPARE(inventory.pageIndex(), 1);
        click("previousPage");
        QTRY_COMPARE(inventory.entries().size(), Inventory::pageSize);
        auto *browser = item("browser");
        QVERIFY(browser);
        QTRY_VERIFY(item("file-0"));
        QVERIFY(QMetaObject::invokeMethod(browser, "positionViewAtEnd"));
        const auto last = QString("file-%1").arg(Inventory::pageSize - 1);
        QTRY_VERIFY(item(last));
        QCOMPARE(item(last)->property("text").toString(), inventory.entries().last().toMap()["name"].toString());
        QVERIFY(QMetaObject::invokeMethod(browser, "positionViewAtBeginning"));
        QTRY_VERIFY(item("file-0"));
        capture("paged");
    }

    void redesignedShell()
    {
        QTemporaryDir home;
        ScreenLock lock(home.filePath("security"));
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, nullptr, nullptr, &lock));
        const auto previews = [&] {
            return window->property("previews").value<QJSValue>().toVariant().toMap();
        };
        if (QGuiApplication::platformName() == "offscreen") window->resize(390, 844);
        auto *material = item("dockGlass");
        QVERIFY(material);
        const bool wasOpaque = window->property("opacitySetting").toBool();
        if (wasOpaque)
            QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("opacity"))));
        const auto api = window->rendererInterface()->graphicsApi();
        const bool hardware = api != QSGRendererInterface::Software && api != QSGRendererInterface::Unknown;
        QTRY_VERIFY(material->property("clearGlass").toBool());
        QTRY_COMPARE(material->property("hardwareGlass").toBool(), hardware);
        if (hardware) {
            QTRY_VERIFY_WITH_TIMEOUT(material->property("shaderReady").toBool(), 10000);
            QVERIFY2(material->property("shaderLog").toString().isEmpty(),
                     qPrintable(material->property("shaderLog").toString()));
        }
        QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("opacity"))));
        QTRY_VERIFY(!material->property("clearGlass").toBool() && !material->property("hardwareGlass").toBool());
        QVERIFY(QMetaObject::invokeMethod(window, "toggle", Q_ARG(QString, QStringLiteral("opacity"))));
        auto *searchContent = item("homeSearchContent");
        auto *searchButton = item("homeSearch");
        QVERIFY(searchContent && searchButton);
        const auto searchCenter = searchButton->mapToScene(searchButton->boundingRect().center());
        const auto contentCenter = searchContent->mapToScene(searchContent->boundingRect().center());
        QVERIFY(std::abs(searchCenter.x() - contentCenter.x()) <= 1);
        QVERIFY(std::abs(searchCenter.y() - contentCenter.y()) <= 1);
        capture("redesign-home");
        for (const auto name : {"Berkas", "Pengaturan", "Kamera"}) {
            QVERIFY(item(name) && item(QStringLiteral("dock-") + name));
            QVERIFY(item(name)->mapToScene(QPointF{}).y() < 160);
        }
        click("homeSearch");
        QTRY_VERIFY(item("appSearch") && item("searchKeys"));
        typeLetters("set");
        QTRY_COMPARE(item("appResults")->property("count").toInt(), 1);
        capture("redesign-app-search");
        click("search-Pengaturan");
        QTRY_VERIFY(item("preferences"));
        settle();
        QVERIFY(!item("homeSearch"));
        const bool wasDark = window->property("dark").toBool();
        if (!wasDark) click("theme");
        item("preferences")->setProperty("contentY", 0);
        capture("redesign-settings-dark");
        click("theme");
        item("preferences")->setProperty("contentY", 0);
        capture("redesign-settings-light");
        click("theme");
        item("settingsSearch")->setProperty("text", "wifi");
        click("networkSettings");
        QTRY_VERIFY(item("wifiDetails") && !item("bluetoothDetails") && !item("cellularDetails"));
        QVERIFY(window->property("inspectingRadios").toBool());
        capture("redesign-wifi");
        click("home");
        click("home");
        click("openControls");
        QTRY_VERIFY(item("networkToggle") && item("bluetoothToggle"));
        capture("redesign-controls");
        click("bluetoothToggle");
        QTRY_VERIFY(item("bluetoothDetails") && !item("wifiDetails"));
        settle();
        // The radio inspector must survive unloading the panel that opened this page.
        QVERIFY(window->property("inspectingRadios").toBool());
        click("home");
        click("home");
        click("Pengaturan");
        settle();
        QTRY_VERIFY_WITH_TIMEOUT(previews().contains("Pengaturan"), 3000);
        click("home");
        click("Berkas");
        settle();
        QTRY_VERIFY_WITH_TIMEOUT(previews().contains("Berkas"), 3000);
        click("home");
        openRecentApps();
        QTRY_VERIFY(item("recentCards"));
        QTRY_VERIFY(item("recentPreview-Berkas") && item("recentPreview-Berkas")->property("ready").toBool());
        capture("redesign-recents");
        QVERIFY(!previews().isEmpty() && previews().size() <= 4);
        memory.update("MemTotal: 4194304 kB\nMemAvailable: 102400 kB\n", {});
        QTRY_VERIFY(previews().isEmpty());
        memory.sample();
        dismissSystemPanel();
        lock.setup("482976", "482976");
        QTRY_VERIFY_WITH_TIMEOUT(lock.configured() && !lock.busy(), 30000);
        lock.lock();
        QTRY_VERIFY(item("lockTime") && previews().isEmpty());
        QVERIFY(window->property("recents").value<QJSValue>().toVariant().toList().isEmpty());
        capture("redesign-lock");
        click("lockCamera");
        QTRY_VERIFY(item("lockPad") && lock.locked());
        QVERIFY(window->property("page").toString().isEmpty());
        for (const auto &size : {QSize(300, 380), QSize(360, 800), QSize(390, 844), QSize(430, 932)}) {
            if (QGuiApplication::platformName() != "offscreen") break;
            window->resize(size);
            QTest::qWait(60);
            for (const auto name : {"pin-1", "pin-9", "pin-0", "pinSubmit"}) {
                auto *key = item(name);
                QVERIFY(key && key->width() >= 44 && key->height() >= 44);
            }
            capture(QStringLiteral("redesign-pin-%1x%2").arg(size.width()).arg(size.height()));
        }
        item("pinInput")->setProperty("text", "482976");
        click("pinSubmit");
        QTRY_VERIFY_WITH_TIMEOUT(!lock.locked() && item("cameraPage"), 30000);
        QVERIFY(window->property("unlockDestination").toString().isEmpty());
        click("home");
        click("homeSearch");
        item("appSearch")->setProperty("text", "tidak-ditemukan");
        QTRY_VERIFY(item("emptyAppSearch"));
        capture("redesign-search-empty");
        click("closeAppSearch");
        QTRY_VERIFY(item("Berkas") && !item("searchKeys"));
        click("Pengaturan");
        if (window->property("dark").toBool() != wasDark) click("theme");
        if (window->property("opacitySetting").toBool() != wasOpaque) click("opacity");
    }

    void navigationSample()
    {
        Inventory inventory(temp.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory));
        click("Berkas");
        click("home");
        settle();
        memory.sample();
        const auto before = memory.rssMiB();
        QList<qint64> gaps;
        QMutex mutex;
        QElapsedTimer clock;
        clock.start();
        for (int cycle = 0; cycle < 10; ++cycle) {
            for (const auto &name : {"Berkas", "home"}) {
                // Measure each transition separately so idle gaps don't enter the sample.
                QEventLoop transition;
                connect(window, SIGNAL(animatingChanged()), &transition, SLOT(quit()));
                QTimer::singleShot(2000, &transition, &QEventLoop::quit);
                const auto connection = connect(window, &QQuickWindow::frameSwapped, &transition,
                                                [&, last = qint64{0}]() mutable {
                    QMutexLocker lock(&mutex);
                    const auto now = clock.nsecsElapsed();
                    if (last)
                        gaps.append((now - last) / 1000);
                    last = now;
                }, Qt::DirectConnection);
                click(name, false);
                // Use the normal event loop. Polling with qWait adds artificial wake-up delays.
                if (window->property("animating").toBool())
                    transition.exec();
                disconnect(connection);
                QVERIFY(!window->property("animating").toBool());
                if (QByteArrayView(name) == "Berkas")
                    QTRY_VERIFY(!inventory.loading());
            }
            QVERIFY(inventory.packages().isEmpty() && !inventory.loading());
        }
        memory.sample();
        QMutexLocker lock(&mutex);
        std::sort(gaps.begin(), gaps.end());
        const auto overBudget = std::count_if(gaps.begin(), gaps.end(), [](qint64 us) { return us > 16667; });
        qInfo() << "cycles" << 10 << "rss_MiB" << before << memory.rssMiB()
                << "frame_intervals" << gaps.size() << "median_us" << gaps.value(gaps.size() / 2)
                << "p95_us" << gaps.value((gaps.size() * 95 - 1) / 100) << "over_16667_us" << overBudget;
        QVERIFY(window->property("reduced").toBool() || gaps.size() >= 20);
    }

    void mobile()
    {
        QDir root(temp.filePath("files"));
        QVERIFY(root.mkpath("docs"));
        QVERIFY(QFile::link(temp.path(), root.filePath("outside")));
        QFile text(root.filePath("notes.txt"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("ORCA\n");
        text.close();
        Inventory inventory(root.path(), qEnvironmentVariable("ORCA_DATABASE"));
        QVERIFY(inventory.packages().isEmpty() && inventory.entries().isEmpty());
        inventory.showFiles();
        QTRY_COMPARE(inventory.entries().size(), 2);
        QVERIFY(!inventory.navigate("..") && !inventory.navigate("outside"));
        QVERIFY(!inventory.navigate("../") && !inventory.navigate("notes.txt"));
        inventory.unload();
        Terminal terminal;
        QFile stub(temp.filePath("apk-stub-mobile"));
        QVERIFY(stub.open(QIODevice::WriteOnly));
        stub.write("#!/bin/sh\necho \"ok $2\"\nexit 0\n");
        stub.close();
        QVERIFY(QFile::setPermissions(temp.filePath("apk-stub-mobile"),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
            | QFileDevice::ReadGroup | QFileDevice::ExeGroup));
        PackageOps packageOps(5000, temp.filePath("apk-stub-mobile"));
        QQmlApplicationEngine engine;
        QVERIFY(start(engine, inventory, &terminal, &packageOps));
        capture("home");
        click("Terminal");
        QTRY_VERIFY(item("command"));
        QVERIFY(!item("submitCommand")->isEnabled());
        capture("terminal-empty");
        click("home");
        click("Pengaturan");
        QCOMPARE(window->property("page").toString(), "Pengaturan");
        const bool wasDark = window->property("dark").toBool();
        click("theme");
        QCOMPARE(window->property("dark").toBool(), !wasDark);
        click("format");
        QVERIFY(window->property("clock").toString().contains(' '));
        // QtCore.Settings batches property writes. Check the on-disk file once
        // the event loop has delivered the pending settings update.
        const auto settingsFile = QSettings().fileName();
        QVERIFY(settingsFile.startsWith(temp.path() + "/"));
        const auto persisted = [&] {
            QFile file(settingsFile);
            if (!file.open(QIODevice::ReadOnly))
                return false;
            const QByteArray data = file.readAll();
            return data.contains("[display]") && data.contains(wasDark ? "dark=false" : "dark=true")
                && data.contains("twentyFour=false");
        };
        QTRY_VERIFY_WITH_TIMEOUT(persisted(), 3000);
        capture("settings");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(window->property("page").toString(), QString());
        if (QGuiApplication::platformName() == "offscreen")
            window->resize(320, 460);
        capture("compact");
        click("Terminal");
        QTRY_VERIFY(item("command"));
        item("command")->forceActiveFocus();
        for (const char key : QByteArray("echo orca-linux"))
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(terminal.history().size(), 1);
        QTRY_VERIFY(!terminal.busy());
        QTRY_VERIFY(item("terminal-output-0"));
        QCOMPARE(item("terminal-output-0")->property("text").toString(), "orca-linux\n");
        QVERIFY(item("command")->property("text").toString().isEmpty());
        item("command")->setProperty("text", "exit 7");
        click("submitCommand");
        QTRY_VERIFY(!terminal.busy());
        QCOMPARE(terminal.history().last().toMap()["code"].toInt(), 7);
        QTRY_VERIFY(item("terminal-status-1"));
        QCOMPARE(item("terminal-status-1")->property("text").toString(), "Gagal dengan kode 7");
        QCOMPARE(window->property("unread").toInt(), 2);
        capture("terminal");
        item("command")->setProperty("text", "sleep 5");
        click("submitCommand");
        QVERIFY(terminal.busy());
        click("submitCommand");
        QTRY_VERIFY(!terminal.busy());
        QCOMPARE(terminal.history().last().toMap()["problem"].toString(), "Dibatalkan");
        click("clearHistory");
        QVERIFY(terminal.history().isEmpty());
        click("home");
        click("Berkas");
        click("refresh");
        click("file-0");
        QCOMPARE(inventory.folder(), "docs");
        QTRY_VERIFY(!inventory.loading());
        QVERIFY(inventory.entries().isEmpty());
        capture("empty");
        click("up");
        QCOMPARE(inventory.folder(), ".");
        click("file-1");
        QCOMPARE(item("browser")->property("currentIndex").toInt(), 1);
        capture("files");
        click("home");
        click("Paket Alpine");
        click("package-0");
        QCOMPARE(item("packages")->property("count").toInt(), 22);
        QVERIFY(item("package-0")->property("note").toString().contains("GPL-2.0-only"));
        capture("packages");
        click("package-0");
        QCOMPARE(item("packages")->property("currentIndex").toInt(), -1);
        // The Alpine lifecycle reaches this page through the operation controls.
        QTRY_VERIFY(item("packageInput"));
        QVERIFY(item("installPackage")->isEnabled());
        QVERIFY(!item("removePackage")->isEnabled());
        item("packageInput")->setProperty("text", "curl");
        QTRY_VERIFY(item("removePackage")->isEnabled());
        click("installPackage");
        QTRY_VERIFY(!packageOps.busy());
        QCOMPARE(packageOps.last()["action"].toString(), "add");
        QCOMPARE(packageOps.last()["package"].toString(), "curl");
        QVERIFY(!packageOps.last()["failed"].toBool());
        QTRY_VERIFY(item("packageStatus") && !item("packageStatus")->property("text").toString().isEmpty());
        capture("package-ops");
        click("removePackage");
        QTRY_VERIFY(!packageOps.busy());
        QCOMPARE(packageOps.last()["action"].toString(), "del");
        QCOMPARE(packageOps.last()["package"].toString(), "curl");
        QVERIFY(!packageOps.last()["failed"].toBool());
        click("home");
        QCOMPARE(window->property("unread").toInt(), 5);
        QTRY_VERIFY(item("Berkas"));
        item("Berkas")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(item("Paket Alpine")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(window->property("page").toString(), "Paket Alpine");
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    const auto fixture = qgetenv("ORCA_WAYLAND_FIXTURE");
    if (!fixture.isEmpty()) return runWaylandFixture(application, fixture);
    ShellTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "shell_test.moc"
