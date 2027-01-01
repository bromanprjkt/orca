#pragma once
#include <cerrno>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
using qint64 = int64_t;
class QByteArray {
    std::string value;
public:
    QByteArray(const char *v) : value(v ? v : "") {}
    const char *constData() const { return value.c_str(); }
    bool operator!=(const char *v) const { return value != v; }
};
inline QByteArray qgetenv(const char *) { return "/dev/dri/card0"; }
inline void qCritical(const char *, const char *stage, int) { failure = stage; }
inline void qInfo(const char *, ...) {}
struct QSGRendererInterface {
    enum GraphicsApi { OpenGL };
    GraphicsApi graphicsApi() const { return OpenGL; }
};
namespace Qt { enum ConnectionType { DirectConnection }; }
class QQuickWindow {
    QSGRendererInterface renderer;
public:
    std::vector<std::function<void()>> renderSlots;
    void afterRendering() {}
    void sceneGraphInvalidated() {}
    void render() { for (const auto &slot : renderSlots) slot(); }
    QSGRendererInterface *rendererInterface() { return &renderer; }
    void beginExternalCommands() {}
    void endExternalCommands() {}
};
struct QObject {
    template<class W, class S, class F>
    static void connect(W *window, S signal, W *, F slot, Qt::ConnectionType) {
        if (signal == &QQuickWindow::afterRendering) window->renderSlots.emplace_back(slot);
    }
};
