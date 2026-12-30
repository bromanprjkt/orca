#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QTimer>
#include <functional>

// fprintd keeps templates and performs matching. A GPIO transition is never
// evidence of identity. Each operation has a separate bus connection and owner.
class Fingerprint final : public QObject
{
    Q_OBJECT
    inline static const QString service = QStringLiteral("net.reactivated.Fprint");
    inline static const QString device = service + ".Device";
    inline static const QString manager = QStringLiteral("/net/reactivated/Fprint/Manager");
    enum Operation { Idle, Inspect, Enroll, Verify, Remove } mode = Idle;
    QString path, owner, connection, detail;
    QTimer timeout;
    int serial = 0, failures = 0;
    bool detected = false, registered = false, listening = false;
    std::function<void()> matched;

    void request(const QString &method, const QVariantList &args, std::function<void(QDBusMessage)> next)
    {
        auto msg = owner.isEmpty()
            ? QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                             "org.freedesktop.DBus", method)
            : QDBusMessage::createMethodCall(owner, path.isEmpty() ? manager : path,
                                             path.isEmpty() ? service + ".Manager" : device, method);
        msg.setArguments(args);
        auto *watch = new QDBusPendingCallWatcher(QDBusConnection(connection).asyncCall(msg, 5000), this);
        connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, next, stamp = serial] {
            const auto reply = watch->reply();
            watch->deleteLater();
            if (stamp == serial && mode != Idle) next(reply);
        });
    }
    void finish(const QString &message)
    {
        ++serial;
        timeout.stop();
        listening = false;
        // Closing this private connection also releases any claim, including
        // claims that complete after cancellation, without touching other clients.
        if (!connection.isEmpty()) QDBusConnection::disconnectFromBus(connection);
        connection.clear();
        mode = Idle;
        detail = message;
        emit changed();
    }
    void start(Operation op)
    {
        if (mode != Idle) return;
        mode = op;
        timeout.start(op == Enroll ? 60000 : 15000);
        path.clear(); owner.clear(); detail.clear();
        connection = "orca-fprint-" + QString::number(++serial);
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SystemBus, connection);
        emit changed();
        if (!bus.isConnected()) { detected = false; finish(tr("Layanan sidik jari belum tersedia.")); return; }
        // Qt can omit the sender on a pending method reply. Resolve the unique
        // owner on this bus first, then address all requests to that owner.
        request("GetNameOwner", {service}, [this](const QDBusMessage &reply) {
            owner = reply.arguments().value(0).toString();
            if (reply.type() != QDBusMessage::ReplyMessage || !owner.startsWith(':')) {
                detected = registered = false;
                finish(tr("Layanan sidik jari belum tersedia."));
                return;
            }
            findDevice();
        });
    }
    void findDevice()
    {
        request("GetDefaultDevice", {}, [this](const QDBusMessage &reply) {
            path = reply.arguments().value(0).value<QDBusObjectPath>().path();
            detected = reply.type() == QDBusMessage::ReplyMessage
                       && path.startsWith("/net/reactivated/Fprint/Device/");
            if (!detected) {
                registered = false;
                finish(tr("Sensor sidik jari belum terdeteksi."));
                return;
            }
            if (mode == Inspect) {
                request("ListEnrolledFingers", {QString()}, [this](const QDBusMessage &result) {
                    registered = result.type() == QDBusMessage::ReplyMessage && !result.arguments().value(0).toStringList().isEmpty();
                    if (!registered && result.type() == QDBusMessage::ErrorMessage && !result.errorName().endsWith(".NoEnrolledPrints")) {
                        detected = false;
                        finish(tr("Daftar sidik jari tidak dapat dibaca."));
                    } else finish(registered ? tr("Sidik jari aktif.") : tr("Sensor siap untuk pendaftaran."));
                });
                return;
            }
            request("Claim", {QString()}, [this](const QDBusMessage &claim) {
                if (claim.type() != QDBusMessage::ReplyMessage) {
                    finish(tr("Sensor sibuk atau akses ditolak.")); return;
                }
                if (mode == Remove) {
                    request("DeleteEnrolledFingers2", {}, [this](const QDBusMessage &reply) {
                        if (reply.type() == QDBusMessage::ReplyMessage) registered = false;
                        finish(registered ? tr("Penghapusan gagal.") : tr("Sidik jari dihapus."));
                    });
                    return;
                }
                const bool enroll = mode == Enroll;
                if (!QDBusConnection(connection).connect(owner, path, device, enroll ? "EnrollStatus" : "VerifyStatus",
                                                        this, SLOT(status(QString,bool,QDBusMessage)))) {
                    finish(tr("Sensor tidak merespons.")); return;
                }
                request(enroll ? "EnrollStart" : "VerifyStart", {enroll ? "right-index-finger" : "any"},
                        [this](const QDBusMessage &result) {
                    if (result.type() != QDBusMessage::ReplyMessage) {
                        finish(tr("Sensor tidak dapat dimulai.")); return;
                    }
                    listening = true;
                    detail = mode == Enroll ? tr("Tempelkan telunjuk kanan.") : tr("Sentuh sensor sidik jari.");
                    emit changed();
                });
            });
        });
    }
private slots:
    void status(QString code, bool done, QDBusMessage signal)
    {
        if (!listening || signal.service() != owner || signal.path() != path || signal.interface() != device) return;
        if (mode == Verify && signal.member() == "VerifyStatus") {
            if (done && code == "verify-match") {
                failures = 0;
                finish({});
                matched();
            } else if (done) {
                ++failures;
                finish(failures >= 3 ? tr("Gunakan PIN untuk melanjutkan.") : tr("Sidik jari tidak cocok."));
            } else { detail = tr("Angkat jari lalu sentuh lagi."); emit changed(); }
        } else if (mode == Enroll && signal.member() == "EnrollStatus") {
            if (done) {
                registered = code == "enroll-completed";
                finish(registered ? tr("Telunjuk kanan terdaftar.") : tr("Pendaftaran belum berhasil."));
            } else { detail = tr("Angkat lalu tempelkan kembali telunjuk kanan."); emit changed(); }
        }
    }
public:
    explicit Fingerprint(std::function<void()> verified) : matched(std::move(verified))
    {
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, this, [this] { finish(tr("Waktu pemindaian habis.")); });
    }
    ~Fingerprint() override { if (!connection.isEmpty()) QDBusConnection::disconnectFromBus(connection); }
    void cancel() { if (busy()) finish({}); }
    bool busy() const { return mode != Idle; }
    bool available() const { return detected; }
    bool enrolled() const { return registered; }
    bool blocked() const { return failures >= 3; }
    QString message() const { return detail; }
    void pinAccepted() { failures = 0; }
    void inspect() { start(Inspect); }
    void enroll() { if (detected && !registered) start(Enroll); }
    void verify() { if (registered && !blocked()) start(Verify); }
    void remove() { if (registered) start(Remove); }
signals:
    void changed();
};
