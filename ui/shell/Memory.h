#pragma once

#include <QFile>
#include <QObject>

// Linux reports these counters in KiB. A missing counter must not read as zero.
class Memory final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(qint64 availableMiB READ availableMiB NOTIFY changed)
    Q_PROPERTY(qint64 totalMiB READ totalMiB NOTIFY changed)
    Q_PROPERTY(qint64 rssMiB READ rssMiB NOTIFY changed)
    Q_PROPERTY(bool low READ low NOTIFY changed)

public:
    qint64 availableMiB() const { return available; }
    qint64 totalMiB() const { return total; }
    qint64 rssMiB() const { return rss; }
    bool low() const { return constrained; }

    Q_INVOKABLE void sample()
    {
        update(read("/proc/meminfo"), read("/proc/self/status"));
    }

    void update(const QByteArray &system, const QByteArray &process)
    {
        total = mib(system, "MemTotal:");
        available = mib(system, "MemAvailable:");
        rss = mib(process, "VmRSS:");
        if (available > total || total <= 0)
            available = -1;
        // Hysteresis avoids toggling effects repeatedly near the threshold.
        const auto limit = qMin<qint64>(256, total / 10);
        constrained = available >= 0 && available < (constrained ? limit + limit / 4 : limit);
        emit changed();
    }

signals:
    void changed();

private:
    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QFile::ReadOnly) ? file.read(16384) : QByteArray{};
    }

    static qint64 mib(const QByteArray &data, const QByteArray &key)
    {
        const auto start = data.startsWith(key) ? 0 : data.indexOf('\n' + key) + 1;
        if (!start && !data.startsWith(key))
            return -1;
        const auto end = data.indexOf('\n', start);
        const auto line = data.mid(start, end < 0 ? -1 : end - start).simplified().split(' ');
        if (line.size() != 3 || line.first() != key || line.last() != "kB")
            return -1;
        bool ok;
        const auto kib = line[1].toLongLong(&ok);
        return ok && kib >= 0 ? kib / 1024 : -1;
    }

    qint64 available = -1, total = -1, rss = -1;
    bool constrained = false;
};
