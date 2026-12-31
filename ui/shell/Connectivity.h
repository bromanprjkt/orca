#pragma once

#include "MobileRadio.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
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
    Q_PROPERTY(int cellular READ cellular NOTIFY changed)
    Q_PROPERTY(QString bluetooth READ bluetooth NOTIFY changed)
    Q_PROPERTY(QString sim READ sim NOTIFY changed)
    Q_PROPERTY(bool simReady READ simReady NOTIFY changed)
    Q_PROPERTY(MobileRadio *radios READ radios CONSTANT)

    const QDir m_sys;
    const QString m_preview;
    MobileRadio services;
    QString m_sim;
    bool m_simReady = false;
    QString m_ethernet, m_ipv4, m_wifi, m_bluetooth;
    QByteArray m_stateBeforeRequest;
    std::optional<QByteArray> m_failedState;
    QElapsedTimer m_request;
    bool m_enable = false;
    int m_cellular = -1;
    QProcess modem;
    QTimer timeout;
    QElapsedTimer lastProbe;
    QString modemPath;

    void signalQuality(int percent, const QByteArray &data = {})
    {
        const auto status = simStatus(data);
        if (m_cellular == percent && m_sim == status.first && m_simReady == status.second) return;
        m_sim = status.first;
        m_simReady = status.second;
        m_cellular = percent;
        emit changed();
    }
    void probe()
    {
        // mmcli's key-value output is independent of the user's locale. No shell or log of the reply.
        timeout.start(3000);
        QStringList args{"--output-keyvalue"};
        if (modemPath.isEmpty()) args << "--list-modems";
        else args << "--modem" << modemPath;
        modem.start(QStringLiteral("/usr/bin/mmcli"), args, QIODevice::ReadOnly);
    }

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
        bool hard = false, soft = false, unknown = false;
        for (const auto &name : rfkill.entryList({"rfkill*"}, QDir::Dirs)) {
            const auto prefix = rfkill.filePath(name) + '/';
            if (read(prefix + "type") != type)
                continue;
            const auto blocked = read(prefix + "hard");
            const auto disabled = read(prefix + "soft");
            if (blocked == "0" && disabled == "0")
                return QStringLiteral("detected");
            hard |= blocked == "1";
            soft |= blocked != "1" && disabled == "1";
            unknown |= blocked != "1" && disabled != "1";
        }
        if (soft)
            return QStringLiteral("soft-blocked");
        if (hard)
            return QStringLiteral("hard-blocked");
        if (unknown)
            return QStringLiteral("unknown");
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
        : m_sys(sys), m_preview(std::move(preview)),
          services(m_sys.path() == "/sys/class" && read("/etc/orca-profile") == "topaz-userdebug")
    {
        timeout.setSingleShot(true);
        modem.setStandardErrorFile(QProcess::nullDevice());
        connect(&timeout, &QTimer::timeout, &modem, &QProcess::kill);
        connect(&modem, &QProcess::errorOccurred, this, [this] {
            timeout.stop();
            modemPath.clear();
            signalQuality(-1);
        });
        connect(&modem, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            timeout.stop();
            const auto data = modem.readAllStandardOutput();
            if (code != 0 || status != QProcess::NormalExit || data.size() > 65536) {
                modemPath.clear();
                signalQuality(-1);
            } else if (modemPath.isEmpty()) {
                static const QRegularExpression device(QStringLiteral(
                    R"((?:^|\s)(/org/freedesktop/ModemManager1/Modem/[0-9]+)(?:\s|$))"));
                modemPath = device.match(QString::fromLatin1(data)).captured(1);
                if (!modemPath.isEmpty()) probe();
                else signalQuality(-1);
            } else {
                signalQuality(parseQuality(data), data);
            }
        });
        refresh();
    }
    ~Connectivity() override
    {
        if (modem.state() != QProcess::NotRunning) {
            modem.disconnect(this);
            modem.kill();
            modem.waitForFinished(1000);
        }
    }

    static int parseQuality(const QByteArray &data)
    {
        QByteArray state, recent, value;
        for (const auto &line : data.split('\n')) {
            const auto separator = line.indexOf(':');
            if (separator < 0) continue;
            const auto key = line.left(separator).trimmed();
            const auto field = line.mid(separator + 1).trimmed();
            if (key == "modem.generic.state") state = field;
            if (key == "modem.generic.signal-quality.recent") recent = field;
            if (key == "modem.generic.signal-quality.value") value = field;
        }
        if (recent != "yes" || (state != "registered" && state != "connecting" && state != "connected"))
            return -1;
        bool ok = false;
        const auto percent = value.toInt(&ok);
        return ok && percent >= 0 && percent <= 100 ? percent : -1;
    }

    static std::pair<QString, bool> simStatus(const QByteArray &data)
    {
        QByteArray path, unlock, state, failure;
        for (const auto &line : data.split('\n')) {
            const auto colon = line.indexOf(':');
            if (colon < 0) continue;
            const auto key = line.left(colon).trimmed();
            const auto value = line.mid(colon + 1).trimmed();
            if (key == "modem.generic.sim") path = value;
            if (key == "modem.generic.unlock-required") unlock = value;
            if (key == "modem.generic.state") state = value;
            if (key == "modem.generic.state-failed-reason") failure = value;
        }
        if (failure == "sim-missing") return {tr("Kartu SIM tidak terpasang"), false};
        if (failure == "sim-error" || failure == "sim-wrong") return {tr("Kartu SIM bermasalah"), false};
        if (unlock == "sim-puk") return {tr("SIM memerlukan PUK"), false};
        if (unlock == "sim-pin" || state == "locked") return {tr("SIM terkunci"), false};
        if (!unlock.isEmpty() && unlock != "none" && unlock != "--") return {tr("SIM terkunci"), false};
        static const QRegularExpression simPath(QStringLiteral("^/org/freedesktop/ModemManager1/SIM/[0-9]+$"));
        if (!simPath.match(QString::fromLatin1(path)).hasMatch()) return {tr("SIM belum terbaca"), false};
        if (state == "registered" || state == "connecting" || state == "connected")
            return {tr("SIM terdaftar di jaringan"), true};
        if (state == "searching") return {tr("SIM mencari jaringan"), false};
        return {tr("SIM terdeteksi"), false};
    }

    MobileRadio *radios() { return &services; }
    QString sim() const { return m_sim.isEmpty() ? tr("Modem belum terdeteksi") : m_sim; }
    bool simReady() const { return m_simReady; }
    int cellular() const { return m_cellular; }

    QString ethernet() const { return m_ethernet; }
    QString ipv4() const { return m_ipv4; }
    QString wifi() const { return m_wifi; }
    QString bluetooth() const { return m_bluetooth; }

    Q_INVOKABLE void refresh()
    {
        services.refresh();
        if (m_sys.path() == "/sys/class" && modem.state() == QProcess::NotRunning
            && (!lastProbe.isValid() || lastProbe.hasExpired(14000))) {
            lastProbe.start();
            if (QFileInfo(QStringLiteral("/usr/bin/mmcli")).isExecutable()
                && QFile::exists(QStringLiteral("/run/dbus/system_bus_socket"))) probe();
            else signalQuality(-1);
        }
        bool associated = false;
        bool wlan = !QDir(m_sys.filePath("ieee80211")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
        const QDir net(m_sys.filePath("net"));
        for (const auto &name : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString prefix = net.filePath(name) + '/';
            if (!QFile::exists(prefix + "wireless") && !QFile::exists(prefix + "phy80211")) continue;
            wlan = true;
            associated |= read(prefix + "operstate") == "up" && read(prefix + "carrier") == "1";
        }
        const bool hci = !QDir(m_sys.filePath("bluetooth")).entryList({"hci[0-9]*"}, QDir::Dirs).isEmpty();
        auto wifi = radio("wlan", wlan);
        if (associated && wifi == "detected") wifi = QStringLiteral("connected");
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
