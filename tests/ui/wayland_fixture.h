#pragma once

#include "../../ui/shell/WaylandHost.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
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
    if (mode == "client") {
        WaylandFixtureWindow window;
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
