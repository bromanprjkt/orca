#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QQuickWindow>
#include <QVariantMap>
#include <algorithm>
#include <ctime>

// Measure Qt frame intervals during navigation and scrolling, excluding idle time.
// This does not measure panel scanout.
class FrameTiming : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)

public:
    static QVariantMap statistics(QList<qint64> values)
    {
        values.removeIf([](qint64 value) { return value <= 0; });
        if (values.isEmpty())
            return {{"samples", 0}};
        std::sort(values.begin(), values.end());
        const auto count = values.size();
        const double middle = count % 2 ? values[count / 2]
                                           : (double(values[count / 2 - 1]) + values[count / 2]) / 2;
        return {{"samples", int(count)}, {"medianMs", middle / 1000000.0},
                {"p95Ms", double(values[(count * 95 + 99) / 100 - 1]) / 1000000.0},
                {"overBudget", int(std::count_if(values.begin(), values.end(),
                                                  [](qint64 ns) { return ns > 1000000000 / 60; }))}};
    }

    QVariantMap summary() const
    {
        QMutexLocker guard(&mutex);
        auto result = statistics(intervals);
        const auto render = statistics(renderTimes);
        result.insert("renderSamples", render.value("samples"));
        if (render.value("samples").toInt() > 0) {
            result.insert("renderMedianMs", render.value("medianMs"));
            result.insert("renderP95Ms", render.value("p95Ms"));
        }
        if (wallTotal > 0) result.insert("processCpuPercent", 100.0 * cpuTotal / wallTotal);
        return result;
    }

    explicit FrameTiming(QQuickWindow *window) : QObject(window)
    {
        clock.start();
        connect(window, &QQuickWindow::beforeRendering, this, [this] {
            QMutexLocker guard(&mutex);
            renderStart = active ? clock.nsecsElapsed() : 0;
        }, Qt::DirectConnection);
        connect(window, &QQuickWindow::afterRendering, this, [this] {
            QMutexLocker guard(&mutex);
            if (!active || !renderStart) return;
            if (renderTimes.size() == 240) renderTimes.removeFirst();
            renderTimes.append(clock.nsecsElapsed() - renderStart);
            renderStart = 0;
        }, Qt::DirectConnection);
        connect(window, &QQuickWindow::frameSwapped, this, [this] {
            QMutexLocker guard(&mutex);
            if (!active)
                return;
            const auto now = clock.nsecsElapsed();
            if (last && now > last) {
                if (intervals.size() == 240)
                    intervals.removeFirst();
                intervals.append(now - last);
            }
            last = now;
        }, Qt::DirectConnection);
    }

    Q_INVOKABLE void track(bool enabled)
    {
        navigation = enabled;
        setTracking(navigation || !scrollers.isEmpty());
    }

    Q_INVOKABLE void scrolling(QObject *item, bool moving)
    {
        if (!item) return;
        if (moving && !scrollers.contains(item) && scrollers.size() < 16) {
            scrollers.insert(item, connect(item, &QObject::destroyed, this, [this, item] {
                scrolling(item, false);
            }));
        } else if (!moving) {
            disconnect(scrollers.take(item));
        }
        setTracking(navigation || !scrollers.isEmpty());
    }

signals:
    void changed();

private:
    void setTracking(bool enabled)
    {
        bool publish = false;
        {
            QMutexLocker guard(&mutex);
            if (active == enabled)
                return;
            const auto wall = clock.nsecsElapsed();
            const auto cpu = processTime();
            if (enabled) {
                wallStart = wall;
                cpuStart = cpu;
            } else if (wall > wallStart && cpuStart >= 0 && cpu >= cpuStart) {
                wallTotal += wall - wallStart;
                cpuTotal += cpu - cpuStart;
            }
            active = enabled;
            last = 0;
            renderStart = 0;
            publish = !enabled && !intervals.isEmpty();
        }
        if (publish) {
            const auto values = summary();
            qInfo("ORCA frames: %d samples, median %.2f ms, p95 %.2f ms, render median %.2f ms, process CPU %.1f%%",
                  values.value("samples").toInt(), values.value("medianMs").toDouble(),
                  values.value("p95Ms").toDouble(), values.value("renderMedianMs", -1).toDouble(),
                  values.value("processCpuPercent", -1).toDouble());
            emit changed();
        }
    }

    static qint64 processTime()
    {
        struct timespec value {};
        return clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &value) == 0
                   ? qint64(value.tv_sec) * 1000000000 + value.tv_nsec : -1;
    }
    mutable QMutex mutex;
    QElapsedTimer clock;
    QList<qint64> intervals, renderTimes;
    QHash<QObject *, QMetaObject::Connection> scrollers;
    qint64 last = 0, renderStart = 0, wallStart = 0, cpuStart = -1, wallTotal = 0, cpuTotal = 0;
    bool active = false;
    bool navigation = false;
};
