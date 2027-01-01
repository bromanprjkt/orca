#pragma once

#include "../../ui/shell/WaylandHost.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QRasterWindow>
#include <QTemporaryDir>
#include <cstdio>

class WaylandFixtureWindow final : public QRasterWindow
{
public:
    WaylandFixtureWindow()
    {
        setTitle(QStringLiteral("ORCA independent Wayland fixture"));
        resize(320, 480);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(QRect(QPoint(), size()), QColor("#32b56f"));
        painter.setPen(Qt::black);
        painter.drawText(20, 40, QStringLiteral("Independent XDG Shell client"));
    }
    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
            std::printf("KEY %s %d\n", event->type() == QEvent::KeyPress ? "DOWN" : "UP",
                        static_cast<QKeyEvent *>(event)->key());
            std::fflush(stdout);
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
            std::printf("POINTER %s\n", event->type() == QEvent::MouseButtonPress ? "DOWN" : "UP");
            std::fflush(stdout);
            break;
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TouchCancel:
            std::printf("TOUCH %d\n", int(event->type()));
            std::fflush(stdout);
            event->accept();
            return true;
        default:
            break;
        }
        return QRasterWindow::event(event);
    }
};

inline int runWaylandFixture(QGuiApplication &application, const QByteArray &mode)
{
    if (mode == "text-client") {
        QQmlApplicationEngine engine;
        engine.loadData(R"(
            import QtQuick
            import QtQuick.Window
            Window {
                id: clientWindow
                width: 360; height: 600; visible: true
                color: "#32b56f"
                readonly property string observedText: field.text
                property int acceptedCount: 0
                Rectangle {
                    width: 8; height: 8; color: "black"
                    SequentialAnimation on x {
                        loops: Animation.Infinite
                        NumberAnimation { to: 20; duration: 100 }
                        NumberAnimation { to: 0; duration: 100 }
                    }
                }
                TextInput {
                    id: field
                    anchors.fill: parent
                    anchors.margins: 20
                    focus: true
                    font.pixelSize: 24
                    onActiveFocusChanged: if (activeFocus) Qt.inputMethod.show()
                    onAccepted: clientWindow.acceptedCount++
                }
            }
        )");
        if (engine.rootObjects().isEmpty()) return 1;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 1;
        QObject::connect(window, &QQuickWindow::afterRendering, window, [] {
            std::fputs("CLIENT_FRAME\n", stdout);
            std::fflush(stdout);
        }, Qt::DirectConnection);
        QTimer observer;
        QByteArray previousText;
        int previousAccepted = 0;
        observer.setInterval(16);
        QObject::connect(&observer, &QTimer::timeout, window, [&] {
            const auto text = window->property("observedText").toString().toUtf8();
            if (text != previousText) {
                std::printf("CLIENT_TEXT %s\n", text.constData());
                std::fflush(stdout);
                previousText = text;
            }
            const int accepted = window->property("acceptedCount").toInt();
            if (accepted > previousAccepted) {
                std::fputs("CLIENT_ENTER\n", stdout);
                std::fflush(stdout);
                previousAccepted = accepted;
            }
        });
        observer.start();
        return application.exec();
    }
    if (mode == "client" || mode == "wide-client") {
        WaylandFixtureWindow window;
        if (mode == "wide-client") window.setMinimumSize(QSize(552, 400));
        window.show();
        return application.exec();
    }
    QTemporaryDir temporary;
    ScreenLock lock(temporary.filePath("security"));
    WaylandHost compositor(lock);
    compositor.setSocketName(qgetenv("WAYLAND_DISPLAY"));
    compositor.create();
    QQuickWindow window;
    window.resize(390, 844);
    compositor.setOutputWindow(&window);
    compositor.setInputActive(true);
    window.show();
    QObject::connect(&compositor, &WaylandHost::surfacesChanged, &application, [&] {
        std::printf("TOPLEVEL %lld\n", static_cast<long long>(compositor.toplevels().size()));
        std::fflush(stdout);
    });
    return application.exec();
}
