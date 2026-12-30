#pragma once

#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QTimeZone>

class ZoneClock final : public QObject
{
    Q_OBJECT
public:
    static QTimeZone zone(const QString &id)
    {
        if (id.isEmpty()) return QTimeZone::systemTimeZone();
        static const QRegularExpression offset(QStringLiteral(
            R"(^(?:(?:UTC|GMT)\s*)?([+-])([0-9]{1,2})(?::?([0-9]{2}))?$)"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = offset.match(id);
        if (match.hasMatch()) {
            const int hours = match.captured(2).toInt(), minutes = match.captured(3).toInt();
            if (hours > 14 || minutes > 59 || (hours == 14 && minutes)) return {};
            return QTimeZone((hours * 60 + minutes) * (match.captured(1) == "-" ? -60 : 60));
        }
        if (id.size() > 100 || id.contains("..") || id.startsWith('/')) return {};
        return QTimeZone(id.toUtf8());
    }

    Q_INVOKABLE QStringList search(const QString &query) const
    {
        static const QStringList names = [] {
            QStringList ids;
            for (const auto &id : QTimeZone::availableTimeZoneIds()) ids << QString::fromUtf8(id);
            for (const auto &id : {"Asia/Jakarta", "Asia/Makassar", "Asia/Jayapura", "UTC"}) {
                ids.removeAll(id);
                if (zone(id).isValid()) ids.prepend(id);
            }
            return ids;
        }();
        auto term = query.trimmed();
        if (term.isEmpty()) return names;
        auto results = names.filter(QString(term).replace(' ', '_'), Qt::CaseInsensitive);
        if (term.contains('+') || term.contains('-')) {
            const auto fixed = zone(term);
            if (fixed.isValid() && !results.contains(term)) results.prepend(term);
        }
        return results;
    }

    Q_INVOKABLE QString format(qint64 ms, const QString &id, const QString &pattern) const
    {
        if (id != last || !active.isValid() || id.isEmpty()) {
            last = id;
            active = zone(id);
        }
        const auto time = QDateTime::fromMSecsSinceEpoch(ms, active.isValid() ? active : QTimeZone::utc());
        if (pattern == "date") return QLocale(QLocale::Indonesian).toString(time.date(), "dddd, d MMMM");
        if (pattern == "offset") return QStringLiteral("UTC") + time.toString("ttt");
        return time.toString(pattern);
    }
private:
    mutable QString last;
    mutable QTimeZone active;
};
