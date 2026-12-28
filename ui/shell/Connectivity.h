#pragma once

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

class Connectivity : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString ethernet READ ethernet NOTIFY changed)
    Q_PROPERTY(QString ipv4 READ ipv4 NOTIFY changed)
    Q_PROPERTY(QString wifi READ wifi NOTIFY changed)
    Q_PROPERTY(QString bluetooth READ bluetooth NOTIFY changed)

    const QDir m_sys;
    const QString m_preview;
    QString m_ethernet, m_ipv4, m_wifi, m_bluetooth;
    QByteArray m_stateBeforeRequest;
    std::optional<QByteArray> m_failedState;
    QElapsedTimer m_request;
    bool m_enable = false;

    static QByteArray read(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.read(64).trimmed();
    }

    QString radio(const QByteArray &type, bool adapter) const
    {
        const QDir rfkill(m_sys.filePath("rfkill"));
        bool hard = false, soft = false;
        for (const auto &name : rfkill.entryList({"rfkill*"}, QDir::Dirs)) {
            const auto prefix = rfkill.filePath(name) + '/';
            if (read(prefix + "type") != type)
                continue;
            const auto blocked = read(prefix + "hard");
            const auto disabled = read(prefix + "soft");
            if (blocked != "1" && disabled != "1")
                return QStringLiteral("detected");
            hard |= blocked == "1";
            soft |= blocked != "1" && disabled == "1";
        }
        if (soft)
            return QStringLiteral("soft-blocked");
        if (hard)
            return QStringLiteral("hard-blocked");
        return adapter ? QStringLiteral("detected") : QStringLiteral("unavailable");
    }

    void update(const QString &ethernet, const QString &ip, const QString &wifi, const QString &bt)
    {
        if (ethernet == m_ethernet && ip == m_ipv4 && wifi == m_wifi && bt == m_bluetooth)
            return;
        m_ethernet = ethernet;
        m_ipv4 = ip;
        m_wifi = wifi;
        m_bluetooth = bt;
        emit changed();
    }

public:
    explicit Connectivity(QString preview = {}, const QString &sys = QStringLiteral("/sys/class"))
        : m_sys(sys), m_preview(std::move(preview)) { refresh(); }

    QString ethernet() const { return m_ethernet; }
    QString ipv4() const { return m_ipv4; }
    QString wifi() const { return m_wifi; }
    QString bluetooth() const { return m_bluetooth; }

    Q_INVOKABLE void refresh()
    {
        bool wlan = !QDir(m_sys.filePath("ieee80211")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
        const QDir net(m_sys.filePath("net"));
        for (const auto &name : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            wlan |= QFile::exists(net.filePath(name + "/wireless")) || QFile::exists(net.filePath(name + "/phy80211"));
        const bool hci = !QDir(m_sys.filePath("bluetooth")).entryList({"hci[0-9]*"}, QDir::Dirs).isEmpty();
        const auto wifi = radio("wlan", wlan);
        const auto bt = radio("bluetooth", hci);
        const auto state = m_preview.isEmpty() ? QByteArray{} : read(m_preview + "/state");
        if (m_request.isValid()) {
            const bool pending = state == m_stateBeforeRequest || (m_enable && state == "connecting");
            if (pending && !m_request.hasExpired(9000)) {
                update(m_enable ? QStringLiteral("connecting") : QStringLiteral("disconnecting"), {}, wifi, bt);
                return;
            }
            if (pending)
                m_failedState = state;
            m_request.invalidate();
        }
        if (m_failedState) {
            if (state == *m_failedState) {
                update(QStringLiteral("error"), {}, wifi, bt);
                return;
            }
            m_failedState.reset();
        }
        if (state == "connected 10.0.2.15")
            update(QStringLiteral("connected"), QStringLiteral("10.0.2.15"), wifi, bt);
        else if (state == "off" || state == "connecting" || state == "error")
            update(QString::fromLatin1(state), {}, wifi, bt);
        else
            update(QStringLiteral("unavailable"), {}, wifi, bt);
    }

    Q_INVOKABLE bool setEthernet(bool enable)
    {
        if (m_preview.isEmpty() || m_ethernet == "unavailable" || m_ethernet == "connecting"
            || m_ethernet == "disconnecting" || m_request.isValid())
            return false;
        if (m_ethernet == (enable ? "connected" : "off"))
            return true;
        m_stateBeforeRequest = read(m_preview + "/state");
        const int fifo = ::open(QFile::encodeName(m_preview + "/request").constData(),
                                O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        struct stat info {};
        const char command = enable ? '1' : '0';
        const bool sent = fifo >= 0 && ::fstat(fifo, &info) == 0 && info.st_uid == 0 && S_ISFIFO(info.st_mode)
                          && ::write(fifo, &command, 1) == 1;
        if (fifo >= 0)
            ::close(fifo);
        if (sent) {
            m_failedState.reset();
            m_enable = enable;
            m_request.start();
            refresh();
        } else {
            m_failedState = m_stateBeforeRequest;
            update(QStringLiteral("error"), {}, m_wifi, m_bluetooth);
        }
        return sent;
    }

signals:
    void changed();
};
