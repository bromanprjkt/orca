#pragma once

#include "../../framework/include/orca/power.h"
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

    static Reading readBattery(const QString &directory)
    {
        Reading result;
        orca_power_snapshot snapshot;
        if (orca_power_read(QFile::encodeName(directory).constData(), &snapshot) != 0)
            return result;
        if (snapshot.state == ORCA_POWER_AMBIGUOUS) {
            result.message = tr("Beberapa baterai terdeteksi. Data gabungan belum tersedia.");
            return result;
        }
        if (snapshot.state != ORCA_POWER_SINGLE_BATTERY) return result;
        result.percent = snapshot.capacity_percent;
        result.millivolts = snapshot.voltage_mv;
        result.cycles = snapshot.cycle_count;
        switch (snapshot.status) {
        case ORCA_CHARGE_CHARGING: result.status = "Charging"; break;
        case ORCA_CHARGE_FULL: result.status = "Full"; break;
        case ORCA_CHARGE_DISCHARGING: result.status = "Discharging"; break;
        case ORCA_CHARGE_NOT_CHARGING: result.status = "Not charging"; break;
        default: break;
        }
        result.message = result.percent < 0 ? tr("Persentase baterai tidak dapat dibaca.") : QString{};
        return result;
    }

    const QString root;
    QThreadPool worker;
    Reading reading;
    bool pending = false;
};
