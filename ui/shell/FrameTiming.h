#pragma once

#include <QElapsedTimer>
#include <QMutex>
#include <QQuickWindow>
#include <QVariantMap>
#include <algorithm>

// Measure Qt frame intervals during navigation. This does not measure panel scanout.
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
        return statistics(intervals);
    }

    explicit FrameTiming(QQuickWindow *window) : QObject(window)
    {
        clock.start();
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
        bool publish = false;
        {
            QMutexLocker guard(&mutex);
            if (active == enabled)
                return;
            active = enabled;
            last = 0;
            publish = !enabled && !intervals.isEmpty();
        }
        if (publish)
            emit changed();
    }

signals:
    void changed();

private:
    mutable QMutex mutex;
    QElapsedTimer clock;
    QList<qint64> intervals;
    qint64 last = 0;
    bool active = false;
};
