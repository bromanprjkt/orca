#pragma once

#include "ScreenLock.h"
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QSet>
#include <QVariantList>
#include <QtWaylandCompositor/QWaylandClient>
#include <QtWaylandCompositor/QWaylandKeyboard>
#include <QtWaylandCompositor/QWaylandPointer>
#include <QtWaylandCompositor/QWaylandQuickCompositor>
#include <QtWaylandCompositor/QWaylandQuickItem>
#include <QtWaylandCompositor/QWaylandQuickOutput>
#include <QtWaylandCompositor/QWaylandInputMethodControl>
#include <QtWaylandCompositor/QWaylandSeat>
#include <QtWaylandCompositor/QWaylandTextInputManagerV3>
#include <QtWaylandCompositor/QWaylandTouch>
#include <QtWaylandCompositor/QWaylandXdgShell>
#include <QtWaylandCompositor/QWaylandXdgDecorationManagerV1>
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <sys/stat.h>
#include <unistd.h>

class SessionKeyboard final : public QWaylandKeyboard
{
public:
    SessionKeyboard(QWaylandSeat *seat, std::function<bool()> allowed)
        : QWaylandKeyboard(seat), allowed(std::move(allowed)) {}
    void setFocus(QWaylandSurface *surface) override
    {
        QWaylandKeyboard::setFocus(surface && !allowed() ? nullptr : surface);
    }
    void sendKeyPressEvent(uint code) override
    {
        if (!allowed()) return;
        pressed.insert(code);
        QWaylandKeyboard::sendKeyPressEvent(code);
    }
    void sendKeyReleaseEvent(uint code) override
    {
        if (!pressed.remove(code)) return;
        QWaylandKeyboard::sendKeyReleaseEvent(code);
    }
    void releaseAll()
    {
        for (uint code : std::as_const(pressed)) QWaylandKeyboard::sendKeyReleaseEvent(code);
        pressed.clear();
    }
private:
    const std::function<bool()> allowed;
    QSet<uint> pressed;
};

class SessionPointer final : public QWaylandPointer
{
public:
    SessionPointer(QWaylandSeat *seat, std::function<bool()> allowed)
        : QWaylandPointer(seat), allowed(std::move(allowed)) {}
    uint sendMousePressEvent(Qt::MouseButton button) override
    {
        if (!allowed()) return 0;
        pressed.insert(button);
        return QWaylandPointer::sendMousePressEvent(button);
    }
    uint sendMouseReleaseEvent(Qt::MouseButton button) override
    {
        if (!pressed.remove(button)) return 0;
        return QWaylandPointer::sendMouseReleaseEvent(button);
    }
    void sendMouseMoveEvent(QWaylandView *view, const QPointF &local, const QPointF &global) override
    {
        if (allowed()) QWaylandPointer::sendMouseMoveEvent(view, local, global);
    }
    void sendMouseWheelEvent(Qt::Orientation orientation, int delta) override
    {
        if (allowed()) QWaylandPointer::sendMouseWheelEvent(orientation, delta);
    }
    void releaseAll()
    {
        for (auto button : std::as_const(pressed)) QWaylandPointer::sendMouseReleaseEvent(button);
        pressed.clear();
        seat()->setMouseFocus(nullptr);
    }
private:
    const std::function<bool()> allowed;
    QSet<Qt::MouseButton> pressed;
};

class SessionTouch final : public QWaylandTouch
{
public:
    SessionTouch(QWaylandSeat *seat, std::function<bool()> allowed, std::function<void()> released)
        : QWaylandTouch(seat), allowed(std::move(allowed)), released(std::move(released)) {}
    uint sendTouchPointEvent(QWaylandSurface *surface, int id, const QPointF &position,
                             Qt::TouchPointState state) override
    {
        if (!allowed()) return 0;
        if (state == Qt::TouchPointPressed) contacts.insert(id);
        else if (!contacts.contains(id)) return 0;
        if (state == Qt::TouchPointReleased) contacts.remove(id);
        const auto serial = QWaylandTouch::sendTouchPointEvent(surface, id, position, state);
        if (state == Qt::TouchPointReleased && contacts.isEmpty()) released();
        return serial;
    }
    void sendFullTouchEvent(QWaylandSurface *surface, QTouchEvent *event) override
    {
        if (!allowed()) return;
        QWaylandTouch::sendFullTouchEvent(surface, event);
        if (event->type() == QEvent::TouchEnd) released();
    }
    void cancelAll(const QList<QWaylandClient *> &clients)
    {
        for (auto *client : clients) sendCancelEvent(client);
        contacts.clear();
    }
private:
    const std::function<bool()> allowed;
    const std::function<void()> released;
    QSet<int> contacts;
};

class WaylandHost final : public QWaylandQuickCompositor
{
    Q_OBJECT
    Q_PROPERTY(QVariantList toplevels READ toplevels NOTIFY surfacesChanged)
    Q_PROPERTY(QWaylandXdgSurface *activeSurface READ activeSurface NOTIFY surfacesChanged)
    Q_PROPERTY(bool inputActive READ inputActive WRITE setInputActive NOTIFY inputChanged)
    Q_PROPERTY(bool inputAllowed READ inputAllowed NOTIFY inputChanged)
    Q_PROPERTY(bool secure READ secure NOTIFY inputChanged)
    Q_PROPERTY(bool keyboardRequested READ keyboardRequested NOTIFY keyboardChanged)
    Q_PROPERTY(QSize viewportSize READ viewportSize WRITE setViewportSize NOTIFY viewportChanged)

public:
    explicit WaylandHost(ScreenLock &lock, QObject *parent = nullptr)
        : QWaylandQuickCompositor(parent), lock(lock)
    {
        setRetainedSelectionEnabled(false);
        connect(&lock, &ScreenLock::changed, this, [this] {
            if (secure()) { revokeInput(); disconnectClients(); }
            emit inputChanged();
        });
        connect(this, &QWaylandCompositor::surfaceCreated, this, [this](QWaylandSurface *surface) {
            // Qt exposes this control's property and signal through QObject.
            // Its C++ class has no exported metaobject in the shared library.
            if (QObject *control = surface->inputMethodControl())
                connect(control, SIGNAL(enabledChanged(bool)), this, SLOT(updateKeyboard()));
            if (!secure()) return;
            const QPointer<QWaylandClient> client(surface->client());
            QTimer::singleShot(0, this, [this, client] {
                if (secure() && client) destroyClient(client);
            });
        });
        connect(this, &QWaylandCompositor::defaultSeatChanged, this, [this](QWaylandSeat *seat) {
            if (!seat) return;
            connect(seat, &QWaylandSeat::mouseFocusChanged, this, [this, seat](QWaylandView *view) {
                if (view && !inputAllowed()) seat->setMouseFocus(nullptr);
            });
        });
        auto *xdg = new QWaylandXdgShell(this);
        new QWaylandTextInputManagerV3(this);
        auto *decorations = new QWaylandXdgDecorationManagerV1;
        decorations->setParent(this);
        decorations->setExtensionContainer(this);
        decorations->setPreferredMode(QWaylandXdgToplevel::ServerSideDecoration);
        connect(xdg, &QWaylandXdgShell::toplevelCreated, this,
                [this](QWaylandXdgToplevel *toplevel, QWaylandXdgSurface *surface) {
            surfaces.append(surface);
            active = surface;
            configure(toplevel);
            connect(toplevel, &QWaylandXdgToplevel::setMaximized, this, [this, toplevel] { configure(toplevel); });
            connect(toplevel, &QWaylandXdgToplevel::setFullscreen, this, [this, toplevel] { configure(toplevel); });
            connect(toplevel, &QWaylandXdgToplevel::minSizeChanged, this, [this, toplevel] { configure(toplevel); });
            connect(surface, &QObject::destroyed, this, [this, surface] {
                surfaces.removeAll(surface);
                if (!active || active == surface) active = surfaces.isEmpty() ? nullptr : surfaces.last();
                setKeyboardRequested(false);
                emit surfacesChanged();
            });
            emit surfacesChanged();
        });
    }

    ~WaylandHost() override
    {
        live = false;
        revokeInput();
        disconnectClients();
    }

    static bool privateRuntime()
    {
        const auto path = qgetenv("XDG_RUNTIME_DIR");
        struct stat info {};
        return geteuid() != 0 && !path.isEmpty() && path.startsWith('/')
            && ::lstat(path.constData(), &info) == 0 && S_ISDIR(info.st_mode)
            && info.st_uid == geteuid() && (info.st_mode & 0777) == 0700;
    }

    bool secure() const { return lock.locked() || lock.screenOff() || !live; }
    bool inputActive() const { return foreground; }
    bool keyboardRequested() const { return keyboard && inputAllowed(); }
    bool inputAllowed() const { return foreground && !secure() && isCreated(); }
    QVariantList toplevels() const
    {
        QVariantList list;
        for (auto *surface : surfaces) list.append(QVariant::fromValue(surface));
        return list;
    }
    QWaylandXdgSurface *activeSurface() const { return active; }
    QSize viewportSize() const { return viewport; }
    void setViewportSize(const QSize &size)
    {
        const auto bounded = size.expandedTo(QSize(1, 1)).boundedTo(QSize(8192, 8192));
        if (viewport == bounded) return;
        viewport = bounded;
        for (auto *surface : std::as_const(surfaces)) configure(surface->toplevel());
        emit viewportChanged();
    }
    void setInputActive(bool enabled)
    {
        if (foreground == enabled) return;
        foreground = enabled;
        if (!inputAllowed()) revokeInput();
        emit inputChanged();
    }
    void setOutputWindow(QQuickWindow *window)
    {
        auto *output = new QWaylandQuickOutput(this, window);
        output->setScaleFactor(qMax(1, qRound(window->devicePixelRatio())));
        output->setSizeFollowsWindow(true);
    }
    Q_INVOKABLE void activate(QWaylandXdgSurface *surface)
    {
        if (!inputAllowed() || !surface || !surfaces.contains(surface)) return;
        if (active != surface) { active = surface; emit surfacesChanged(); }
        defaultSeat()->setKeyboardFocus(surface->surface());
    }
    Q_INVOKABLE bool sendText(const QString &text)
    {
        if (!inputAllowed() || !active || text.size() > 4096 || text.contains(QChar::Null)) return false;
        activate(active);
        auto *item = qobject_cast<QWaylandQuickItem *>(QGuiApplication::focusObject());
        if (item && item->surface() == active->surface() && item->inputMethodQuery(Qt::ImEnabled).toBool()) {
            QInputMethodEvent event;
            event.setCommitString(text);
            return QCoreApplication::sendEvent(item, &event);
        }
        const auto codes = text.toUcs4();
        const bool textInput = active->surface()->client()->textInputProtocols() != QWaylandClient::NoProtocol;
        const auto basicKey = [](uint code) {
            if (code >= 'a' && code <= 'z') return int(Qt::Key_A + code - 'a');
            if (code >= '0' && code <= '9') return int(code);
            switch (code) {
            case Qt::Key_Space: case Qt::Key_Period: case Qt::Key_Slash: case Qt::Key_Minus:
            case Qt::Key_Equal: case Qt::Key_BracketLeft: case Qt::Key_BracketRight:
            case Qt::Key_Comma: case Qt::Key_Semicolon: case Qt::Key_Apostrophe:
            case Qt::Key_Backslash: case Qt::Key_QuoteLeft: return int(code);
            default: return 0;
            }
        };
        if (!textInput) {
            for (uint code : codes)
                if (!basicKey(code)) return false;
        }
        for (uint code : codes) {
            if (textInput) {
                defaultSeat()->sendUnicodeKeyPressEvent(code);
                defaultSeat()->sendUnicodeKeyReleaseEvent(code);
            } else {
                const int key = basicKey(code);
                defaultSeat()->sendKeyEvent(key, true);
                defaultSeat()->sendKeyEvent(key, false);
            }
        }
        return true;
    }
    Q_INVOKABLE void sendKey(int key)
    {
        if (!inputAllowed() || !active) return;
        activate(active);
        defaultSeat()->sendKeyEvent(key, true);
        defaultSeat()->sendKeyEvent(key, false);
    }
    void revokeInput()
    {
        setKeyboardRequested(false);
        if (keys) keys->releaseAll();
        if (pointer) pointer->releaseAll();
        if (touch) touch->cancelAll(clients());
        if (defaultSeat()) defaultSeat()->setKeyboardFocus(nullptr);
    }
    Q_INVOKABLE void dismissKeyboard() { setKeyboardRequested(false); }

signals:
    void surfacesChanged();
    void inputChanged();
    void viewportChanged();
    void keyboardChanged();

public slots:
    void updateKeyboard()
    {
        const QObject *control = active && active->surface() ? active->surface()->inputMethodControl() : nullptr;
        setKeyboardRequested(inputAllowed() && control && control->property("enabled").toBool());
    }

protected:
    QWaylandKeyboard *createKeyboardDevice(QWaylandSeat *seat) override
    {
        keys = new SessionKeyboard(seat, [this] { return inputAllowed(); });
        return keys;
    }
    QWaylandPointer *createPointerDevice(QWaylandSeat *seat) override
    {
        pointer = new SessionPointer(seat, [this] { return inputAllowed(); });
        return pointer;
    }
    QWaylandTouch *createTouchDevice(QWaylandSeat *seat) override
    {
        touch = new SessionTouch(seat, [this] { return inputAllowed(); }, [this] {
            QTimer::singleShot(0, this, &WaylandHost::updateKeyboard);
        });
        return touch;
    }

private:
    void setKeyboardRequested(bool enabled)
    {
        if (keyboard == enabled) return;
        keyboard = enabled;
        emit keyboardChanged();
    }
    void disconnectClients()
    {
        // Closing clients also revokes data offers and text-input objects.
        for (auto *client : clients()) destroyClient(client);
    }
    void configure(QWaylandXdgToplevel *toplevel)
    {
        if (!toplevel) return;
        const auto minimum = toplevel->minSize().boundedTo(QSize(8192, 8192));
        const qreal factor = qMin(8192.0 / qMax(viewport.width(), viewport.height()),
            std::max({1.0, qreal(minimum.width()) / viewport.width(), qreal(minimum.height()) / viewport.height()}));
        toplevel->sendMaximized(QSize(int(std::ceil(viewport.width() * factor)), int(std::ceil(viewport.height() * factor))));
    }
    ScreenLock &lock;
    QList<QWaylandXdgSurface *> surfaces;
    QPointer<QWaylandXdgSurface> active;
    SessionKeyboard *keys = nullptr;
    SessionPointer *pointer = nullptr;
    SessionTouch *touch = nullptr;
    QSize viewport{360, 640};
    bool foreground = false, live = true;
    bool keyboard = false;
};
