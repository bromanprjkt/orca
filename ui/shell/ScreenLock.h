#pragma once

#include "Fingerprint.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QLibrary>
#include <QLockFile>
#include <QObject>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QtEndian>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

class ScreenLock final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool locked READ locked NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool screenOff READ screenOff NOTIFY changed)
    Q_PROPERTY(int remaining READ remaining NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool sensor READ sensor NOTIFY changed)
    Q_PROPERTY(bool enrolled READ enrolled NOTIFY changed)
    Q_PROPERTY(bool sensorBusy READ sensorBusy NOTIFY changed)
    Q_PROPERTY(bool biometricUnlock READ biometricUnlock NOTIFY changed)
    Q_PROPERTY(bool canManage READ canManage NOTIFY changed)
    Q_PROPERTY(QString biometricMessage READ biometricMessage NOTIFY changed)

public:
    explicit ScreenLock(QString directory, int idleMs = 180000, bool mobile = false)
        : path(QDir(directory).filePath("pin")), mobile(mobile), fingerprint([this] {
            if (!biometricUnlock()) return;
            hidden = false;
            idle.start();
            emit changed();
        })
    {
        connect(&fingerprint, &Fingerprint::changed, this, &ScreenLock::changed);
        recentPin.setSingleShot(true);
        connect(&recentPin, &QTimer::timeout, this, &ScreenLock::changed);
        worker.setMaxThreadCount(1);
        worker.setExpiryTimeout(2500);
        idle.setInterval(idleMs);
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, this, &ScreenLock::lock);
        connect(&countdown, &QTimer::timeout, this, [this] {
            if (remaining() == 0) countdown.stop();
            emit changed();
        });
        struct stat info {};
        if (directory.isEmpty() || !QDir::isAbsolutePath(directory)
            || !QDir().mkpath(directory, privateDirectory)
            || ::lstat(QFile::encodeName(directory).constData(), &info) != 0
            || !S_ISDIR(info.st_mode) || !owned(info, 0700)) {
            fail();
            return;
        }
        owner = std::make_unique<QLockFile>(QDir(directory).filePath("session.lock"));
        owner->setStaleLockTime(0);
        if (!owner->tryLock(0)) {
            fail();
            return;
        }
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) {
            if (errno != ENOENT) fail();
            return;
        }
        QFile file;
        if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(fd);
            fail();
            return;
        }
        if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_nlink != 1 || !owned(info, 0600)) {
            fail();
            return;
        }
        const auto record = file.read(recordSize + 1);
        if (record.size() != recordSize || !record.startsWith("OPIN\1")) {
            fail();
            return;
        }
        salt = record.mid(5, 16);
        digest = record.mid(21, 32);
        attempts = static_cast<quint8>(record[53]);
        const auto until = qFromBigEndian<quint64>(record.constData() + 54);
        if (attempts > maxAttempts || (attempts == 0) != (until == 0)) {
            fail();
            return;
        }
        blockedUntil = until;
        hidden = true;
        const auto now = quint64(QDateTime::currentMSecsSinceEpoch());
        if (until > now) blockFor(int(qMin(until - now, quint64(maxDelay * 1000))));
    }

    ~ScreenLock() override { worker.waitForDone(); }
    bool configured() const { return !digest.isEmpty(); }
    bool locked() const { return hidden; }
    bool ready() const { return healthy; }
    bool busy() const { return working; }
    bool screenOff() const { return blanked; }
    bool sensor() const { return fingerprint.available(); }
    bool enrolled() const { return fingerprint.enrolled(); }
    bool sensorBusy() const { return fingerprint.busy(); }
    bool canManage() const { return healthy && !hidden && configured() && !working && recentPin.isActive(); }
    bool biometricUnlock() const
    {
        return mobile && healthy && hidden && configured() && enrolled() && !blanked && !working
               && pinSinceStart && attempts == 0 && !fingerprint.blocked();
    }
    QString biometricMessage() const { return fingerprint.message(); }
    Q_INVOKABLE void checkSensor() { if (mobile && !hidden && healthy) fingerprint.inspect(); }
    Q_INVOKABLE void registerFinger() { if (canManage()) fingerprint.enroll(); }
    Q_INVOKABLE void removeFingers() { if (canManage()) fingerprint.remove(); }
    Q_INVOKABLE void scanFinger() { if (biometricUnlock()) fingerprint.verify(); }
    Q_INVOKABLE void cancelFinger() { fingerprint.cancel(); }
    QString message() const { return detail; }
    int remaining() const { return wait.isValid() ? qMax(0, (delayMs - int(qMin(wait.elapsed(), qint64(delayMs))) + 999) / 1000) : 0; }

    Q_INVOKABLE void setup(const QString &pin, const QString &confirmation)
    {
        if (!healthy || hidden || blanked || configured() || working) return;
        if (!validPin(pin) || pin != confirmation) {
            detail = tr("Gunakan 6–12 digit dan ulangi PIN yang sama.");
            emit changed();
            return;
        }
        verify(pin.toLatin1(), true);
    }

    Q_INVOKABLE void unlock(const QString &pin)
    {
        if (!healthy || blanked || !hidden || !configured() || working || remaining() || !validPin(pin)) return;
        fingerprint.cancel();
        attempts = qMin(attempts + 1, maxAttempts);
        const int seconds = delay(attempts);
        // Record the attempt before checking the PIN so process restarts do not clear it.
        blockedUntil = quint64(QDateTime::currentMSecsSinceEpoch()) + seconds * 1000;
        if (!persist()) {
            fail();
            return;
        }
        blockFor(seconds * 1000);
        verify(pin.toLatin1(), false);
    }

    Q_INVOKABLE void lock()
    {
        fingerprint.cancel();
        recentPin.stop();
        if (working) stayLocked = true;
        if (hidden) return;
        idle.stop();
        hidden = true;
        detail.clear();
        emit changed();
    }

    Q_INVOKABLE void toggleScreen()
    {
        if (!blanked) lock();
        blanked = !blanked;
        emit changed();
    }

    Q_INVOKABLE void dismiss()
    {
        if (!healthy || configured() || working || blanked) return;
        hidden = false;
        idle.start();
        emit changed();
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (blanked) {
            switch (event->type()) {
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseMove:
            case QEvent::TouchBegin:
            case QEvent::TouchUpdate:
            case QEvent::TouchEnd:
            case QEvent::Wheel:
                return true;
            default:
                break;
            }
        }
        if (healthy && !hidden) {
            switch (event->type()) {
            case QEvent::KeyPress:
            case QEvent::MouseButtonPress:
            case QEvent::TouchBegin:
            case QEvent::Wheel:
                idle.start();
                break;
            default:
                break;
            }
        }
        return false;
    }

private:
    static constexpr auto privateDirectory = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    static constexpr auto privateFile = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    static constexpr int recordSize = 62, maxAttempts = 10, maxDelay = 300;
    static bool owned(const struct stat &info, mode_t mode)
    {
        return info.st_uid == geteuid() && (info.st_mode & 07777) == mode;
    }
    static bool validPin(const QString &pin)
    {
        if (pin.size() < 6 || pin.size() > 12) return false;
        for (auto digit : pin)
            if (digit < QLatin1Char('0') || digit > QLatin1Char('9')) return false;
        return true;
    }
    static int delay(int attempts) { return qMin(1 << (attempts - 1), maxDelay); }

    void blockFor(int ms)
    {
        delayMs = ms;
        wait.start();
        countdown.start(1000);
    }
    void fail()
    {
        healthy = false;
        hidden = true;
        detail = tr("Penyimpanan PIN tidak dapat dibuka. Hubungi pengelola perangkat.");
        emit changed();
    }
    bool persist() const
    {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(privateFile)) return false;
        QByteArray record("OPIN\1", 5);
        record += salt + digest;
        record += char(attempts);
        char until[8];
        qToBigEndian(blockedUntil, until);
        record.append(until, sizeof(until));
        return file.write(record) == recordSize && file.commit();
    }
    void verify(QByteArray pin, bool creating)
    {
        working = true;
        stayLocked = false;
        detail.clear();
        emit changed();
        worker.start([this, pin = std::move(pin), creating, nonce = salt, expected = digest]() mutable {
            // Alpine's signed base includes OpenSSL 3. Run the KDF away from the GUI thread.
            using Derive = int (*)(const char *, size_t, const unsigned char *, size_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t, unsigned char *, size_t);
            using Random = int (*)(unsigned char *, int);
            using Compare = int (*)(const void *, const void *, size_t);
            using Cleanse = void (*)(void *, size_t);
            QLibrary crypto(QStringLiteral("crypto"), 3);
            const auto scrypt = reinterpret_cast<Derive>(crypto.resolve("EVP_PBE_scrypt"));
            const auto random = reinterpret_cast<Random>(crypto.resolve("RAND_bytes"));
            const auto compare = reinterpret_cast<Compare>(crypto.resolve("CRYPTO_memcmp"));
            const auto erase = reinterpret_cast<Cleanse>(crypto.resolve("OPENSSL_cleanse"));
            if (creating) nonce.resize(16);
            QByteArray result(32, '\0');
            const bool ok = scrypt && random && compare && erase
                && (!creating || random(reinterpret_cast<unsigned char *>(nonce.data()), 16) == 1)
                && scrypt(pin.constData(), size_t(pin.size()), reinterpret_cast<const unsigned char *>(nonce.constData()),
                          size_t(nonce.size()), 32768, 8, 3, 48 * 1024 * 1024,
                          reinterpret_cast<unsigned char *>(result.data()), size_t(result.size())) == 1;
            const bool accepted = ok && (creating || compare(result.constData(), expected.constData(), 32) == 0);
            if (erase) erase(pin.data(), size_t(pin.size()));
            else pin.fill('\0');
            if (!creating && erase) erase(result.data(), size_t(result.size()));
            QMetaObject::invokeMethod(this, [this, creating, ok, accepted, nonce, result] {
                working = false;
                if (!ok) {
                    if (!creating) { fail(); return; }
                    detail = tr("Pembuatan PIN gagal. Periksa instalasi ORCA lalu coba lagi.");
                } else if (accepted) {
                    if (creating) { salt = nonce; digest = result; }
                    attempts = 0;
                    blockedUntil = 0;
                    if (!persist()) { fail(); return; }
                    wait.invalidate();
                    countdown.stop();
                    hidden = stayLocked;
                    if (!hidden) {
                        idle.start();
                        pinSinceStart = true;
                        recentPin.start(60000);
                        fingerprint.pinAccepted();
                        checkSensor();
                    }
                    if (creating) detail = tr("PIN sudah aktif.");
                } else {
                    detail = tr("PIN salah.");
                }
                emit changed();
            }, Qt::QueuedConnection);
        });
    }

signals:
    void changed();

private:
    const QString path;
    const bool mobile;
    bool pinSinceStart = false;
    Fingerprint fingerprint;
    QTimer recentPin;
    std::unique_ptr<QLockFile> owner;
    QByteArray salt, digest;
    QString detail;
    bool hidden = false, healthy = true, working = false, stayLocked = false, blanked = false;
    int attempts = 0, delayMs = 0;
    quint64 blockedUntil = 0;
    QElapsedTimer wait;
    QTimer idle, countdown;
    QThreadPool worker;
};
