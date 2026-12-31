#pragma once

#include <QDir>
#include <QFile>
#include <QObject>

class DisplayBrightness final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(bool writable READ writable NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    explicit DisplayBrightness(bool enabled = false, const QString &root = QStringLiteral("/sys/class/backlight"))
        : enabled(enabled), root(root)
    {
        refresh();
    }

    int percent() const { return value; }
    bool writable() const { return canWrite; }
    QString message() const { return problem; }

    Q_INVOKABLE void refresh()
    {
        path.clear();
        value = -1;
        limit = 0;
        canWrite = false;
        problem = tr("Pengendali kecerahan belum tersedia.");
        if (enabled) {
            const QDir directory(root);
            for (const auto &entry : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                const auto candidate = directory.filePath(entry);
                const auto maximum = read(candidate + "/max_brightness");
                const auto current = read(candidate + "/brightness");
                if (maximum <= 0 || maximum > 10000000 || current < 0 || current > maximum) {
                    if (path.isEmpty()) problem = tr("Data kecerahan tidak dapat dibaca.");
                    continue;
                }
                QFile control(candidate + "/brightness");
                const bool writable = control.open(QIODevice::ReadWrite | QIODevice::ExistingOnly);
                control.close();
                if (!path.isEmpty() && !writable) continue;
                path = candidate;
                limit = maximum;
                value = qRound(100.0 * current / maximum);
                canWrite = writable;
                problem = writable ? QString{} : tr("Kecerahan terbaca, tetapi izin mengubahnya belum tersedia.");
                if (writable) break;
            }
        }
        emit changed();
    }

    Q_INVOKABLE void setPercent(int percent)
    {
        if (!enabled || path.isEmpty() || !canWrite || percent < 0 || percent > 100) return;
        const int maximum = read(path + "/max_brightness");
        if (maximum <= 0 || maximum > 10000000) {
            fail(tr("Pengendali kecerahan tidak dapat dibaca."));
            return;
        }
        limit = maximum;
        const auto requested = qRound(double(percent) * limit / 100);
        QFile control(path + "/brightness");
        const auto bytes = QByteArray::number(requested) + '\n';
        if (!control.open(QIODevice::WriteOnly | QIODevice::ExistingOnly)
            || control.write(bytes) != bytes.size() || !control.flush()) {
            fail(tr("Kecerahan tidak dapat diubah. Periksa pengendali dan izin perangkat."));
            return;
        }
        control.close();
        const auto actual = read(path + "/brightness");
        if (actual < 0 || actual > limit) {
            fail(tr("Kecerahan tidak dapat dibaca kembali."));
            return;
        } else {
            value = qRound(100.0 * actual / limit);
            problem.clear();
        }
        emit changed();
    }

signals:
    void changed();

private:
    void fail(const QString &message)
    {
        value = -1;
        canWrite = false;
        path.clear();
        problem = message;
        emit changed();
    }

    static int read(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return -1;
        const auto data = file.read(64).trimmed();
        bool ok = false;
        const auto number = data.toInt(&ok);
        return ok && number >= 0 && data == QByteArray::number(number) ? number : -1;
    }

    const bool enabled;
    const QString root;
    QString path, problem;
    bool canWrite = false;
    int value = -1, limit = 0;
};
