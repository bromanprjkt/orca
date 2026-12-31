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
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int millivolts READ millivolts NOTIFY changed)
    Q_PROPERTY(int cycles READ cycles NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    explicit Battery(const QString &directory = QStringLiteral("/sys/class/power_supply"))
        : root(directory) {}

    ~Battery() override { worker.waitForDone(); }
    int percent() const { return reading.percent; }
    bool charging() const { return reading.status == "Charging"; }
    int millivolts() const { return reading.millivolts; }
    int cycles() const { return reading.cycles; }
    bool busy() const { return pending; }
    QString message() const { return reading.message; }
    QString status() const
    {
        if (charging()) return tr("Mengisi daya");
        if (reading.status == "Full") return tr("Penuh");
        if (reading.status == "Not charging") return tr("Tidak mengisi daya");
        if (reading.status == "Discharging") return tr("Menggunakan baterai");
        return tr("Status pengisian belum tersedia");
    }

    Q_INVOKABLE void sample()
    {
        if (pending)
            return;
        pending = true;
        emit busyChanged();
        // Reading sysfs can wait for a physical I2C transaction. Keep it off the GUI thread.
        worker.start([this] {
            const auto next = readBattery(root);
            QMetaObject::invokeMethod(this, [this, next] {
                pending = false;
                emit busyChanged();
                if (next.percent != reading.percent || next.status != reading.status
                    || next.millivolts != reading.millivolts || next.cycles != reading.cycles
                    || next.message != reading.message) {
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
    void busyChanged();

private:
    struct Reading {
        int percent = -1;
        int millivolts = -1, cycles = -1;
        QByteArray status;
        QString message = tr("Baterai belum terdeteksi.");
    };

    static QByteArray attribute(const QDir &dir, const QString &name)
    {
        QFile file(dir.filePath(name));
        if (!file.open(QFile::ReadOnly))
            return {};
        const auto data = file.read(32);
        return data.size() < 32 ? data.trimmed() : QByteArray{};
    }

    static int number(const QDir &supply, const QString &key, int maximum)
    {
        const auto raw = attribute(supply, key);
        bool ok = false;
        const int value = raw.toInt(&ok);
        return ok && value >= 0 && value <= maximum && raw == QByteArray::number(value) ? value : -1;
    }

    static Reading readBattery(const QDir &dir)
    {
        Reading result;
        QByteArray usbStatus;
        bool found = false;
        for (const auto &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir supply(dir.filePath(name));
            const auto type = attribute(supply, "type");
            if (name == "topaz-usb" && type == "USB") {
                const auto status = attribute(supply, "status");
                const auto online = attribute(supply, "online");
                if ((online == "1" && (status == "Charging" || status == "Not charging" || status == "Full"))
                    || (online == "0" && status == "Discharging")) usbStatus = status;
                continue;
            }
            if (type != "Battery" || attribute(supply, "scope") == "Device" ||
                (supply.exists("present") && attribute(supply, "present") != "1"))
                continue;
            // Never present one pack's charge as a combined percentage.
            if (found) {
                Reading ambiguous;
                ambiguous.message = tr("Beberapa baterai terdeteksi. Data gabungan belum tersedia.");
                return ambiguous;
            }
            found = true;
            result.percent = number(supply, "capacity", 100);
            result.cycles = number(supply, "cycle_count", 65535);
            const int uv = number(supply, "voltage_now", 6000000);
            if (uv >= 1000000) result.millivolts = uv / 1000;
            result.status = attribute(supply, "status");
            result.message = result.percent < 0 ? tr("Persentase baterai tidak dapat dibaca.") : QString{};
        }
        if (!found) return result;
        if (result.status != "Charging" && result.status != "Full" && result.status != "Discharging"
            && result.status != "Not charging") result.status.clear();
        if (result.status.isEmpty() || result.status == "Unknown") result.status = usbStatus;
        return result;
    }

    const QString root;
    QThreadPool worker;
    Reading reading;
    bool pending = false;
};
