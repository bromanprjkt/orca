#pragma once

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QRegularExpression>
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <functional>

// Only handle outgoing pairings for the device selected on the unlocked page.
// The peer's address is never passed to QML. Reject legacy PIN entry.
class PairingAgent final : public QDBusVirtualObject
{
    QDBusMessage pending;
public:
    inline static const QString path = "/org/orca/Pairing";
    QString owner, target, prompt;
    std::function<void()> notify;
    std::atomic_bool cancelled{false};
    QString introspect(const QString &) const override { return {}; }
    void answer(bool accept)
    {
        if (prompt.isEmpty()) return;
        QDBusConnection::systemBus().send(accept ? pending.createReply()
            : pending.createErrorReply("org.bluez.Error.Rejected", "Pairing declined"));
        pending = {};
        prompt.clear();
        notify();
    }
    void cancel()
    {
        if (target.isEmpty() || cancelled.exchange(true)) return;
        answer(false);
        QDBusConnection::systemBus().send(QDBusMessage::createMethodCall(owner, target, "org.bluez.Device1", "CancelPairing"));
    }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        if (msg.interface() != "org.bluez.Agent1" || msg.service() != owner || owner.isEmpty()) return false;
        const auto method = msg.member();
        if (method == "Cancel" || method == "Release") {
            answer(false);
            return bus.send(msg.createReply());
        }
        const auto args = msg.arguments();
        const auto confirm = method == "RequestConfirmation" && msg.signature() == "ou" && args.value(1).toUInt() <= 999999;
        const auto authorize = method == "RequestAuthorization" && msg.signature() == "o";
        if (cancelled || target.isEmpty() || !prompt.isEmpty() || !(confirm || authorize)
            || args.value(0).value<QDBusObjectPath>().path() != target)
            return bus.send(msg.createErrorReply("org.bluez.Error.Rejected", "Unsupported pairing request"));
        msg.setDelayedReply(true);
        pending = msg;
        prompt = confirm ? tr("Apakah kode %1 sama di kedua perangkat?").arg(args.at(1).toUInt(), 6, 10, QChar('0'))
                         : tr("Perangkat ini tidak menampilkan kode. Lanjutkan pemasangan?");
        notify();
        return true;
    }
};

// System bus requests are serialized off the render thread. Keep service
// object paths, raw SSIDs and Bluetooth addresses out of QML and diagnostics.
class MobileRadio final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(int selection READ selection NOTIFY changed)
    Q_PROPERTY(QString confirmation READ confirmation NOTIFY changed)
    PairingAgent agent;
    using Sections = QMap<QString, QVariantMap>;
    using Objects = QMap<QDBusObjectPath, Sections>;
    using Paths = QList<QDBusObjectPath>;
    inline static const QString nm = "org.freedesktop.NetworkManager";
    inline static const QString root = "/org/freedesktop/NetworkManager";
    inline static const QString bluez = "org.bluez";
    inline static const QString adapter = "org.bluez.Adapter1";
    inline static const QString device = "org.bluez.Device1";
    inline static const QString props = "org.freedesktop.DBus.Properties";
    struct Entry {
        QString path;
        QByteArray ssid;
        QString security;
        bool connected = false, paired = false;
    };
    struct Snapshot {
        QString wifi, cell, hci, owner;
        QList<Entry> access, devices;
        QVariantMap state;
    } snapshot;
    QThreadPool pool;
    QTimer discovery;
    bool enabled, working = false, reading = false, detailed = false, stopping = false;
    QString feedback, scanning;
    int pick = -1;

    static QDBusMessage call(const QString &service, const QString &path, const QString &api,
                             const QString &method, const QVariantList &args = {}, int ms = 2000)
    {
        auto request = QDBusMessage::createMethodCall(service, path, api, method);
        request.setArguments(args);
        return QDBusConnection::systemBus().call(request, QDBus::Block, ms);
    }
    static QVariantMap properties(const QString &path, const QString &api)
    {
        return QDBusReply<QVariantMap>(call(nm, path, props, "GetAll", {api})).value();
    }
    static bool ok(const QDBusMessage &reply) { return reply.type() == QDBusMessage::ReplyMessage; }
    static QString label(const QString &text)
    {
        return QString(text).remove(QRegularExpression(QStringLiteral("[\\p{Cc}\\p{Cf}]"))).left(64).trimmed();
    }
    static void accessPoints(Snapshot &out)
    {
        const auto wireless = nm + ".Device.Wireless";
        const auto current = properties(out.wifi, wireless);
        const auto active = current.value("ActiveAccessPoint").value<QDBusObjectPath>().path();
        const Paths paths = qdbus_cast<Paths>(current.value("AccessPoints"));
        QVariantList names;
        for (const auto &path : paths.mid(0, 48)) {
            const auto ap = properties(path.path(), nm + ".AccessPoint");
            if (ap.isEmpty()) break;
            const auto raw = ap.value("Ssid").toByteArray();
            const auto name = label(QString::fromUtf8(raw));
            if (name.isEmpty() || raw.size() > 32 || !ap.contains("Flags") || !ap.contains("RsnFlags")) continue;
            const auto key = security(ap.value("Flags").toUInt(), ap.value("RsnFlags").toUInt(),
                                      ap.value("WpaFlags").toUInt());
            const bool connected = path.path() == active;
            names.append(QVariantMap{{"name", name}, {"connected", connected}, {"security", key},
                                     {"strength", qBound(0, ap.value("Strength").toInt(), 100)}});
            out.access.append(Entry{path.path(), raw, key, connected});
        }
        out.state["networks"] = names;
    }
    static void network(Snapshot &out, bool details)
    {
        out.state["wifiStatus"] = tr("Layanan Wi-Fi belum tersedia.");
        out.state["cellStatus"] = tr("Layanan seluler belum tersedia.");
        const auto manager = properties(root, nm);
        if (manager.isEmpty()) return;
        out.state["wifiStatus"] = tr("Adaptor Wi-Fi belum terdeteksi.");
        out.state["cellStatus"] = tr("Modem belum terdeteksi.");
        const QDBusReply<Paths> paths = call(nm, root, nm, "GetDevices");
        if (!paths.isValid()) {
            out.state["wifiStatus"] = out.state["cellStatus"] = tr("Daftar radio tidak dapat dibaca. Periksa izin layanan.");
            return;
        }
        for (const auto &path : paths.value().mid(0, 24)) {
            const auto info = properties(path.path(), nm + ".Device");
            const int type = info.value("DeviceType").toInt();
            if ((type != 2 && type != 8) || !info.value("Managed").toBool()) continue;
            const bool wifi = type == 2;
            const QString prefix = wifi ? "wifi" : "cell";
            const QString radio = wifi ? "Wireless" : "Wwan";
            auto &selected = wifi ? out.wifi : out.cell;
            if (!selected.isEmpty() || !manager.contains(radio + "Enabled")
                || !manager.contains(radio + "HardwareEnabled") || !manager.contains("NetworkingEnabled")
                || !info.contains("State") || !info.contains("FirmwareMissing")) continue;
            selected = path.path();
            const bool hardware = manager.value(radio + "HardwareEnabled").toBool();
            const bool networking = manager.value("NetworkingEnabled").toBool();
            const bool firmware = !info.value("FirmwareMissing").toBool();
            const bool available = hardware && networking && firmware;
            out.state[prefix + "Available"] = available;
            out.state[prefix + "On"] = available && manager.value(radio + "Enabled").toBool();
            out.state[prefix + "Status"] = !hardware ? tr("Radio diblokir perangkat keras.")
                : !networking ? tr("Jaringan sistem dinonaktifkan.")
                : !firmware ? tr("Firmware radio belum tersedia.") : QString{};
            const int state = info.value("State").toInt();
            out.state[prefix + "State"] = state;
            if (wifi && details && state >= 30 && out.state["wifiOn"].toBool()) accessPoints(out);
        }
    }
    static void bluetooth(Snapshot &out, bool details)
    {
        out.state["btStatus"] = tr("Layanan Bluetooth belum tersedia.");
        auto *bus = QDBusConnection::systemBus().interface();
        if (!bus) return;
        out.owner = bus->serviceOwner(bluez).value();
        if (out.owner.isEmpty()) return;
        out.state["btStatus"] = tr("Adaptor Bluetooth belum terdeteksi.");
        const QDBusReply<Objects> response = call(out.owner, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
        if (!response.isValid()) {
            out.state["btStatus"] = tr("Adaptor Bluetooth tidak dapat dibaca. Periksa izin layanan.");
            return;
        }
        const auto objects = response.value();
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->value(adapter).contains("Powered")) continue;
            out.hci = it.key().path();
            out.state["btAvailable"] = true;
            out.state["btStatus"] = QString{};
            out.state["btOn"] = it->value(adapter).value("Powered");
            out.state["discovering"] = it->value(adapter).value("Discovering");
            break;
        }
        if (!details || !out.state.value("btOn").toBool()) return;
        QVariantList accessories;
        for (auto it = objects.cbegin(); it != objects.cend() && accessories.size() < 40; ++it) {
            const auto info = it->value(device);
            if (info.value("Adapter").value<QDBusObjectPath>().path() != out.hci) continue;
            const QString name = label(info.value("Name").toString());
            if (name.isEmpty()) continue;
            const bool connected = info.value("Connected").toBool(), paired = info.value("Paired").toBool();
            accessories.append(QVariantMap{{"name", name}, {"paired", paired}, {"connected", connected}});
            out.devices.append(Entry{it.key().path(), {}, {}, connected, paired});
        }
        out.state["devices"] = accessories;
    }
    void perform(std::function<bool()> action)
    {
        if (!enabled || working) return;
        working = true;
        feedback.clear();
        emit changed();
        pool.start([this, action = std::move(action)] {
            const bool success = action();
            QMetaObject::invokeMethod(this, [this, success] {
                if (!agent.target.isEmpty()) {
                    agent.answer(false);
                    agent.owner.clear();
                    agent.target.clear();
                    QDBusConnection::systemBus().unregisterObject(PairingAgent::path);
                }
                working = false;
                if (!success) feedback = tr("Permintaan gagal. Periksa perangkat dan izin layanan.");
                emit changed();
                if (stopping) stopScan();
                else refresh();
            }, Qt::QueuedConnection);
        });
    }
    void stopScan()
    {
        discovery.stop();
        if (scanning.isEmpty()) return;
        if (working) { stopping = true; return; }
        stopping = false;
        const auto path = scanning;
        scanning.clear();
        perform([path] { return ok(call(bluez, path, adapter, "StopDiscovery")); });
    }
    static bool activate(const Sections &settings, const QString &dev, const QString &ap)
    {
        const QVariantMap options{{"persist", "volatile"}};
        return ok(call(nm, root, nm, "AddAndActivateConnection2",
                       {QVariant::fromValue(settings), QVariant::fromValue(QDBusObjectPath(dev)),
                        QVariant::fromValue(QDBusObjectPath(ap)), options}, 10000));
    }
    static QVariantMap profile(const QString &type)
    {
        return {{"type", type}, {"autoconnect", false}, {"permissions", QStringList{"user:orca:"}}};
    }
public:
    explicit MobileRadio(bool available) : enabled(available)
    {
        qDBusRegisterMetaType<Paths>();
        qDBusRegisterMetaType<Sections>();
        qDBusRegisterMetaType<Objects>();
        pool.setMaxThreadCount(1);
        agent.notify = [this] { emit changed(); };
        discovery.setSingleShot(true);
        connect(&discovery, &QTimer::timeout, this, &MobileRadio::stopScan);
    }
    ~MobileRadio() override { agent.cancel(); pool.waitForDone(); }
    QString confirmation() const { return agent.prompt; }
    Q_INVOKABLE void confirmPair(bool accept) { agent.answer(detailed && accept); }
    QVariantMap state() const { return snapshot.state; }
    bool busy() const { return working; }
    QString message() const { return feedback; }
    int selection() const { return pick; }
    static QString security(uint flags, uint rsn, uint wpa)
    {
        if (rsn & 0x400) return "sae";
        if (rsn & 0x100) return "wpa-psk";
        if (flags == 0 && !rsn && !wpa) return "open";
        return "unsupported";
    }
    static bool validKey(const QString &mode, const QString &password)
    {
        if (mode == "open") return password.isEmpty();
        if (mode != "wpa-psk" && mode != "sae") return false;
        const auto bytes = password.toUtf8();
        return !bytes.contains('\0') && bytes.size() >= (mode == "sae" ? 1 : 8) && bytes.size() <= 63;
    }
    Q_INVOKABLE void inspect(bool on)
    {
        detailed = on;
        feedback.clear();
        if (!on) {
            agent.cancel();
            pick = -1;
            stopScan();
            snapshot.access.clear(); snapshot.devices.clear();
            snapshot.state.remove("networks"); snapshot.state.remove("devices");
            emit changed();
        }
        refresh();
    }
    void refresh()
    {
        if (!enabled || reading || working || pick >= 0) return;
        reading = true;
        pool.start([this, details = detailed] {
            Snapshot next;
            network(next, details);
            bluetooth(next, details);
            QMetaObject::invokeMethod(this, [this, next, details] {
                reading = false;
                if (working || pick >= 0) return;
                if (details != detailed) { refresh(); return; }
                const bool different = next.state != snapshot.state;
                snapshot = next;
                if (different) emit changed();
            }, Qt::QueuedConnection);
        });
    }
    Q_INVOKABLE void power(const QString &kind, bool on)
    {
        if (!detailed || !snapshot.state.value(kind + "Available").toBool()) return;
        const bool bt = kind == "bt";
        const auto path = bt ? snapshot.hci : root;
        const auto key = bt ? "Powered" : kind == "wifi" ? "WirelessEnabled" : "WwanEnabled";
        perform([bt, path, key, on] {
            const auto &service = bt ? bluez : nm;
            const auto &api = bt ? adapter : nm;
            if (!ok(call(service, path, props, "Set", {api, key, QVariant::fromValue(QDBusVariant(on))})))
                return false;
            const QDBusReply<QDBusVariant> result = call(service, path, props, "Get", {api, key});
            return result.isValid() && result.value().variant().toBool() == on;
        });
    }
    Q_INVOKABLE void scan(bool bt)
    {
        if (!detailed || working || !snapshot.state.value(bt ? "btOn" : "wifiOn").toBool()) return;
        if (bt) {
            if (!scanning.isEmpty()) { stopScan(); return; }
            scanning = snapshot.hci;
            discovery.start(18000);
            perform([path = scanning] { return ok(call(bluez, path, adapter, "StartDiscovery")); });
        } else {
            perform([dev = snapshot.wifi] {
                return ok(call(nm, dev, nm + ".Device.Wireless", "RequestScan", {QVariantMap{}}));
            });
        }
    }
    Q_INVOKABLE void selectNetwork(int index)
    {
        if (!detailed || working || index < -1 || index >= snapshot.access.size()) return;
        pick = index;
        feedback.clear();
        emit changed();
    }
    Q_INVOKABLE void join(const QString &password)
    {
        if (!detailed || working || pick < 0 || pick >= snapshot.access.size()) return;
        const auto ap = snapshot.access.at(pick);
        if (!ap.connected && !validKey(ap.security, password)) {
            feedback = tr("Periksa panjang kata sandi atau jenis keamanan Wi-Fi.");
            emit changed(); return;
        }
        pick = -1;
        perform([dev = snapshot.wifi, ap, password] {
            if (ap.connected) return ok(call(nm, dev, nm + ".Device", "Disconnect"));
            Sections settings{{"connection", profile("802-11-wireless")},
                              {"802-11-wireless", {{"ssid", ap.ssid}}}};
            if (ap.security != "open")
                settings["802-11-wireless-security"] = {{"key-mgmt", ap.security}, {"psk", password}};
            return activate(settings, dev, ap.path);
        });
    }
    Q_INVOKABLE void data(const QString &apn)
    {
        if (!detailed || snapshot.cell.isEmpty() || !snapshot.state.value("cellOn").toBool()) return;
        const bool disconnect = snapshot.state.value("cellState").toInt() == 100;
        if (!disconnect && !apn.isEmpty() && !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9.-]{0,98}$").match(apn).hasMatch()) {
            feedback = tr("Periksa nama APN."); emit changed(); return;
        }
        perform([dev = snapshot.cell, disconnect, apn] {
            if (disconnect) return ok(call(nm, dev, nm + ".Device", "Disconnect"));
            Sections settings{{"connection", profile("gsm")}, {"gsm", {{"auto-config", apn.isEmpty()}, {"home-only", true}}}};
            if (!apn.isEmpty()) settings["gsm"]["apn"] = apn;
            return activate(settings, dev, "/");
        });
    }
    Q_INVOKABLE void accessory(int index)
    {
        if (!detailed || working || index < 0 || index >= snapshot.devices.size()) return;
        const auto entry = snapshot.devices.at(index);
        const auto owner = snapshot.owner;
        if (entry.connected || entry.paired) {
            perform([entry, owner] {
                return ok(call(owner, entry.path, device, entry.connected ? "Disconnect" : "Connect", {}, 15000));
            });
            return;
        }
        if (!QDBusConnection::systemBus().registerVirtualObject(PairingAgent::path, &agent)) {
            feedback = tr("Konfirmasi Bluetooth belum tersedia."); emit changed(); return;
        }
        agent.owner = owner;
        agent.target = entry.path;
        agent.cancelled = false;
        perform([this, entry, owner] {
            const auto path = QVariant::fromValue(QDBusObjectPath(PairingAgent::path));
            const auto api = bluez + ".AgentManager1";
            if (!ok(call(owner, "/org/bluez", api, "RegisterAgent", {path, "DisplayYesNo"}))) return false;
            const bool paired = !agent.cancelled && ok(call(owner, entry.path, device, "Pair", {}, 30000));
            call(owner, "/org/bluez", api, "UnregisterAgent", {path});
            return paired && !agent.cancelled && ok(call(owner, entry.path, device, "Connect", {}, 15000));
        });
    }
signals:
    void changed();
};
