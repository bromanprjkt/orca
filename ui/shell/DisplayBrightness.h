#pragma once

#include <QDir>
#include <QFile>
#include <QObject>

class DisplayBrightness final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    explicit DisplayBrightness(bool enabled = false, const QString &root = QStringLiteral("/sys/class/backlight"))
        : enabled(enabled), root(root)
    {
        refresh();
    }

    int percent() const { return value; }
    QString message() const { return problem; }

    Q_INVOKABLE void refresh()
    {
        path.clear();
        value = -1;
        problem = tr("Pengendali kecerahan belum tersedia.");
        if (enabled) {
            const QDir directory(root);
            for (const auto &entry : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                const auto candidate = directory.filePath(entry);
                const auto maximum = read(candidate + "/max_brightness");
                const auto current = read(candidate + "/brightness");
                if (maximum <= 0 || maximum > 10000000 || current < 0 || current > maximum) continue;
                QFile control(candidate + "/brightness");
                if (!control.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) continue;
                control.close();
                path = candidate;
                limit = maximum;
                value = qRound(100.0 * current / maximum);
                problem.clear();
                break;
            }
        }
        emit changed();
    }

    Q_INVOKABLE void setPercent(int percent)
    {
        if (!enabled || path.isEmpty() || percent < 0 || percent > 100) return;
        const auto requested = qRound(double(percent) * limit / 100);
        QFile control(path + "/brightness");
        const auto bytes = QByteArray::number(requested) + '\n';
        if (!control.open(QIODevice::WriteOnly | QIODevice::ExistingOnly) || control.write(bytes) != bytes.size()) {
            problem = tr("Kecerahan tidak dapat diubah.");
            emit changed();
            return;
        }
        control.close();
        const auto actual = read(path + "/brightness");
        if (actual < 0 || actual > limit) {
            value = -1;
            problem = tr("Kecerahan tidak dapat dibaca kembali.");
        } else {
            value = qRound(100.0 * actual / limit);
            problem.clear();
        }
        emit changed();
    }

signals:
    void changed();

private:
    static int read(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return -1;
        const auto data = file.read(64).trimmed();
        bool ok = false;
        const auto number = data.toInt(&ok);
        return ok && number >= 0 ? number : -1;
    }

    const bool enabled;
    const QString root;
    QString path, problem;
    int value = -1, limit = 0;
};
