// Run only under dbus-run-session, with DBUS_SYSTEM_BUS_ADDRESS equal to the private bus.
#include "../../ui/shell/MobileRadio.h"
#include "../../ui/shell/Fingerprint.h"
#include <QDBusVirtualObject>
#include <QTest>

namespace {
using Fields = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Fields>;
using Path = QDBusObjectPath;
const QString nm = "org.freedesktop.NetworkManager";
const QString fp = "net.reactivated.Fprint";
const QString sensor = "/net/reactivated/Fprint/Device/0";
const QString bluez = "org.bluez";

// These endpoints return wire types used by the services. No radio or sensor is opened.
class Services final : public QDBusVirtualObject
{
public:
    QStringList calls;
    Fields profile;
    QVariantMap options;
    bool wifi = true;
    bool paired = true;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const auto method = message.member();
        const auto args = message.arguments();
        calls << method;
        QVariantList out;
        if (method == "GetDevices") {
            out << QVariant::fromValue(QList<Path>{Path("/wifi"), Path("/modem")});
        } else if (method == "GetAll") {
            QVariantMap info;
            const auto api = args.value(0).toString();
            if (api == nm) {
                info = {{"WirelessEnabled", wifi}, {"WirelessHardwareEnabled", true},
                        {"WwanEnabled", true}, {"WwanHardwareEnabled", true}};
            } else if (api == nm + ".Device") {
                info = {{"DeviceType", message.path() == "/wifi" ? 2u : 8u}, {"Managed", true}, {"State", 30u}};
            } else if (api == nm + ".Device.Wireless") {
                info = {{"AccessPoints", QVariant::fromValue(QList<Path>{Path("/ap")})},
                        {"ActiveAccessPoint", QVariant::fromValue(Path("/"))}};
            } else if (api == nm + ".AccessPoint") {
                info = {{"Flags", 1u}, {"RsnFlags", 256u}, {"Strength", uchar(81)}, {"Ssid", QByteArray("Test")}};
            }
            out << info;
        } else if (method == "GetManagedObjects") {
            const Objects objects{{Path("/adapter"), {{"org.bluez.Adapter1", {{"Powered", true}}}}},
                                  {Path("/accessory"), {{"org.bluez.Device1", {{"Name", "Test"}, {"Paired", paired},
                                      {"Adapter", QVariant::fromValue(Path("/adapter"))}}}}}};
            out << QVariant::fromValue(objects);
        } else if (method == "Set" && message.signature() == "ssv" && args.value(1) == "WirelessEnabled") {
            wifi = args.value(2).value<QDBusVariant>().variant().toBool();
        } else if (method == "AddAndActivateConnection2" && message.signature() == "a{sa{sv}}ooa{sv}") {
            profile = qdbus_cast<Fields>(args.at(0));
            options = qdbus_cast<QVariantMap>(args.at(3));
            out << QVariant::fromValue(Path("/profile")) << QVariant::fromValue(Path("/active")) << QVariantMap{};
        } else if (method == "Pair") {
            message.setDelayedReply(true);
            auto prompt = QDBusMessage::createMethodCall(message.service(), PairingAgent::path,
                                                        "org.bluez.Agent1", "RequestConfirmation");
            prompt << Path("/accessory") << uint(152);
            auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(prompt, 3500), this);
            connect(watch, &QDBusPendingCallWatcher::finished, this, [message, bus, watch] {
                bus.send(watch->isError() ? message.createErrorReply("org.bluez.Error.Rejected", "Rejected")
                                          : message.createReply());
                watch->deleteLater();
            });
            return true;
        } else if (method == "GetDefaultDevice") {
            out << QVariant::fromValue(Path(sensor));
        } else if (method == "ListEnrolledFingers") {
            out << QVariant::fromValue(QStringList{});
        } else if (!QStringList{"RequestScan", "StartDiscovery", "StopDiscovery", "Connect", "Claim",
                                "EnrollStart", "VerifyStart", "DeleteEnrolledFingers2", "RegisterAgent",
                                "UnregisterAgent", "CancelPairing"}.contains(method)) {
            return false;
        }
        return bus.send(message.createReply(out));
    }
};
}

class MobileTest final : public QObject
{
    Q_OBJECT
    Services endpoints;
    static void status(const QString &code, bool done = true, const QString &path = sensor)
    {
        auto message = QDBusMessage::createSignal(path, fp + ".Device",
                            code.startsWith("enroll") ? "EnrollStatus" : "VerifyStatus");
        message << code << done;
        QVERIFY(QDBusConnection::sessionBus().send(message));
    }
private slots:
    void initTestCase()
    {
        QVERIFY(!qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS"));
        QCOMPARE(qgetenv("DBUS_SYSTEM_BUS_ADDRESS"), qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerVirtualObject("/", &endpoints, QDBusConnection::SubPath));
        for (const auto &name : {nm, bluez, fp}) QVERIFY(bus.registerService(name));
    }
    void network()
    {
        MobileRadio radios(true);
        radios.inspect(true);
        QTRY_COMPARE(radios.state()["networks"].toList().size(), 1);
        QCOMPARE(radios.state()["networks"].toList().first().toMap()["security"], "wpa-psk");
        QCOMPARE(radios.state()["devices"].toList().size(), 1);
        radios.selectNetwork(0);
        radios.join(QString(10, 'x'));
        QTRY_VERIFY(!radios.busy());
        QCOMPARE(endpoints.options["persist"], "volatile");
        QCOMPARE(endpoints.profile["connection"]["permissions"].toStringList(), QStringList{"user:orca:"});
        QCOMPARE(endpoints.profile["802-11-wireless"]["ssid"].toByteArray(), QByteArray("Test"));
        radios.data("test.apn");
        QTRY_VERIFY(!radios.busy());
        QCOMPARE(endpoints.profile["gsm"]["apn"], "test.apn");
        QCOMPARE(endpoints.profile["gsm"]["home-only"], true);
        radios.accessory(0);
        QTRY_VERIFY(endpoints.calls.contains("Connect") && !radios.busy());
        radios.power("wifi", false);
        QTRY_VERIFY(!radios.state()["wifiOn"].toBool() && !radios.busy());
        radios.scan(true);
        QTRY_VERIFY(endpoints.calls.contains("StartDiscovery"));
        radios.inspect(false);
        QTRY_VERIFY(endpoints.calls.contains("StopDiscovery"));
        QVERIFY(!radios.state().contains("devices"));
    }
    void pairing()
    {
        endpoints.paired = false;
        endpoints.calls.clear();
        MobileRadio radios(true);
        radios.inspect(true);
        QTRY_COMPARE(radios.state()["devices"].toList().size(), 1);
        radios.accessory(0);
        QTRY_VERIFY(radios.confirmation().contains("000152"));
        radios.inspect(false);
        QTRY_VERIFY(!radios.busy());
        QVERIFY(radios.confirmation().isEmpty());
        QVERIFY(!endpoints.calls.contains("Connect"));
        QVERIFY(endpoints.calls.contains("CancelPairing"));
        radios.inspect(true);
        QTRY_COMPARE(radios.state()["devices"].toList().size(), 1);
        radios.accessory(0);
        QTRY_VERIFY(radios.confirmation().contains("000152"));
        radios.confirmPair(true);
        QTRY_VERIFY(!radios.busy());
        QVERIFY(endpoints.calls.contains("Connect"));
        QCOMPARE(endpoints.calls.count("UnregisterAgent"), 2);
        endpoints.paired = true;
    }
    void fingerprint()
    {
        int accepted = 0;
        Fingerprint reader([&] { ++accepted; });
        reader.inspect();
        QTRY_VERIFY(!reader.busy());
        QVERIFY(reader.available() && !reader.enrolled());
        reader.enroll();
        QTRY_VERIFY(reader.message().contains("Tempelkan"));
        status("enroll-completed");
        QTRY_VERIFY(reader.enrolled());
        reader.verify();
        QTRY_VERIFY(reader.message().contains("Sentuh"));
        status("verify-match", true, "/different");
        status("verify-match", false);
        QTRY_VERIFY(reader.message().contains("Angkat"));
        QCOMPARE(accepted, 0);
        status("verify-match");
        QTRY_COMPARE(accepted, 1);
        for (int retry = 0; retry < 3; ++retry) {
            reader.verify();
            QTRY_VERIFY(reader.message().contains("Sentuh"));
            status("verify-no-match");
            QTRY_VERIFY(!reader.busy());
        }
        QVERIFY(reader.blocked());
        reader.verify();
        QVERIFY(!reader.busy());
        reader.pinAccepted();
        reader.verify();
        QTRY_VERIFY(reader.message().contains("Sentuh"));
        reader.cancel();
        status("verify-match");
        reader.remove();
        QTRY_VERIFY(!reader.busy());
        QVERIFY(!reader.enrolled());
        QCOMPARE(accepted, 1);
    }
};
QTEST_GUILESS_MAIN(MobileTest)
#include "mobile_bus.moc"
