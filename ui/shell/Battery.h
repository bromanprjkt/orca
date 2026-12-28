#pragma once

#include <QDir>
#include <QFile>
#include <QObject>
#include <QThreadPool>

class Battery final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)

public:
    explicit Battery(const QString &directory = QStringLiteral("/sys/class/power_supply"))
        : root(directory) {}

    ~Battery() override { worker.waitForDone(); }
    int percent() const { return reading.percent; }
    bool charging() const { return reading.charging; }

    Q_INVOKABLE void sample()
    {
        if (pending)
            return;
        pending = true;
        // Reading sysfs can wait for a physical I2C transaction. Keep it off the GUI thread.
        worker.start([this] {
            const auto next = readBattery(root);
            QMetaObject::invokeMethod(this, [this, next] {
                pending = false;
                if (next.percent != reading.percent || next.charging != reading.charging) {
                    reading = next;
                    emit changed();
                }
                emit sampled();
            }, Qt::QueuedConnection);
        });
    }

signals:
    void changed();
    void sampled();

private:
    struct Reading {
        int percent = -1;
        bool charging = false;
    };

    static QByteArray attribute(const QDir &dir, const QString &name)
    {
        QFile file(dir.filePath(name));
        if (!file.open(QFile::ReadOnly))
            return {};
        const auto data = file.read(32);
        return data.size() < 32 ? data.trimmed() : QByteArray{};
    }

    static Reading readBattery(const QDir &dir)
    {
        Reading result;
        for (const auto &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir supply(dir.filePath(name));
            if (attribute(supply, "type") != "Battery" || attribute(supply, "scope") == "Device" ||
                (supply.exists("present") && attribute(supply, "present") != "1"))
                continue;
            // Never present one pack's charge as a combined percentage.
            if (result.percent >= 0)
                return {};
            const auto raw = attribute(supply, "capacity");
            bool ok = false;
            const int value = raw.toInt(&ok);
            if (!ok || value < 0 || value > 100 || raw != QByteArray::number(value))
                return {};
            result = {value, attribute(supply, "status") == "Charging"};
        }
        return result;
    }

    const QString root;
    QThreadPool worker;
    Reading reading;
    bool pending = false;
};
