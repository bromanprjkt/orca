#pragma once

#include <QEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLibrary>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QThreadPool>
#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

// Mobile power keys need not advertise the keyboard capabilities Qt discovers.
class DeviceKeys final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString volumeMessage READ volumeMessage NOTIFY volumeMessageChanged)
    Q_PROPERTY(int deviceCount READ deviceCount CONSTANT)

public:
    explicit DeviceKeys(bool native = false, const QString &devices = {}, QObject *parent = nullptr)
        : QObject(parent), native(native)
    {
        worker.setMaxThreadCount(1);
        worker.setExpiryTimeout(1000);
        if (!native) return;
        const auto paths = devices.split(':', Qt::SkipEmptyParts);
        if (paths.size() > 4) return;
        for (const auto &path : paths) openDevice(path);
        qInfo("ORCA device keys: %d event devices", count);
    }

    ~DeviceKeys() override
    {
        for (auto *notifier : findChildren<QSocketNotifier *>()) {
            const auto fd = int(notifier->socket());
            notifier->setEnabled(false);
            ::ioctl(fd, EVIOCGRAB, 0);
            ::close(fd);
        }
        worker.waitForDone();
    }

    QString volumeMessage() const { return message; }
    int deviceCount() const { return count; }

signals:
    void powerPressed();
    void volumeRequested(int direction);
    void volumeMessageChanged();

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease) return false;
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool power = key->key() == Qt::Key_PowerOff || key->key() == Qt::Key_Sleep;
        const int direction = key->key() == Qt::Key_VolumeUp ? 1 : key->key() == Qt::Key_VolumeDown ? -1 : 0;
        if (!power && !direction) return false;
        if (event->type() == QEvent::KeyPress) {
            if (power && !key->isAutoRepeat()) emit powerPressed();
            else if (direction) changeVolume(direction);
        }
        return true;
    }

private:
    template<size_t N> static bool bit(const std::array<unsigned long, N> &bits, unsigned int key)
    {
        constexpr auto width = sizeof(unsigned long) * 8;
        return key / width < N && (bits[key / width] & (1UL << (key % width)));
    }

    void openDevice(const QString &path)
    {
        if (!QRegularExpression(QStringLiteral("^/dev/input/event[0-9]{1,3}$")).match(path).hasMatch()) return;
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) return;
        struct stat info {};
        std::array<unsigned long, (KEY_MAX + 1 + sizeof(long) * 8 - 1) / (sizeof(long) * 8)> bits {};
        if (::fstat(fd, &info) || !S_ISCHR(info.st_mode)
            || ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits.data()) < 0
            || (!bit(bits, KEY_POWER) && !bit(bits, KEY_VOLUMEUP) && !bit(bits, KEY_VOLUMEDOWN))
            || bit(bits, BTN_TOUCH) || bit(bits, KEY_A) || ::ioctl(fd, EVIOCGRAB, 1) < 0) {
            ::close(fd);
            return;
        }
        auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        ++count;
        connect(notifier, &QSocketNotifier::activated, this,
                [this, fd, notifier, dropped = false](QSocketDescriptor, QSocketNotifier::Type) mutable {
            for (int batch = 0; batch < 16; ++batch) {
                struct input_event events[16];
                const auto bytes = ::read(fd, events, sizeof(events));
                if (bytes < 0 && errno == EINTR) continue;
                if (bytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
                if (bytes <= 0 || bytes % sizeof(events[0])) { notifier->setEnabled(false); return; }
                for (size_t i = 0; i < size_t(bytes) / sizeof(events[0]); ++i) {
                    const auto &event = events[i];
                    if (event.type == EV_SYN) {
                        if (event.code == SYN_DROPPED) dropped = true;
                        else if (event.code == SYN_REPORT) dropped = false;
                    } else if (!dropped && event.type == EV_KEY) {
                        if (event.code == KEY_POWER && event.value == 1) emit powerPressed();
                        else if ((event.value == 1 || event.value == 2)
                                 && (event.code == KEY_VOLUMEUP || event.code == KEY_VOLUMEDOWN))
                            changeVolume(event.code == KEY_VOLUMEUP ? 1 : -1);
                    }
                }
            }
        });
    }

    static QString mixerStep(int direction)
    {
        QLibrary alsa(QStringLiteral("asound"), 2);
        using Open = int (*)(void **, int);
        using Attach = int (*)(void *, const char *);
        using Register = int (*)(void *, void *, void *);
        using Call = int (*)(void *);
        using Next = void *(*)(void *);
        using Name = const char *(*)(void *);
        using Range = int (*)(void *, long *, long *);
        using Get = int (*)(void *, int, long *);
        using Set = int (*)(void *, long);
        const auto open = reinterpret_cast<Open>(alsa.resolve("snd_mixer_open"));
        const auto attach = reinterpret_cast<Attach>(alsa.resolve("snd_mixer_attach"));
        const auto reg = reinterpret_cast<Register>(alsa.resolve("snd_mixer_selem_register"));
        const auto load = reinterpret_cast<Call>(alsa.resolve("snd_mixer_load"));
        const auto close = reinterpret_cast<Call>(alsa.resolve("snd_mixer_close"));
        const auto first = reinterpret_cast<Next>(alsa.resolve("snd_mixer_first_elem"));
        const auto next = reinterpret_cast<Next>(alsa.resolve("snd_mixer_elem_next"));
        const auto name = reinterpret_cast<Name>(alsa.resolve("snd_mixer_selem_get_name"));
        const auto has = reinterpret_cast<Call>(alsa.resolve("snd_mixer_selem_has_playback_volume"));
        const auto range = reinterpret_cast<Range>(alsa.resolve("snd_mixer_selem_get_playback_volume_range"));
        const auto get = reinterpret_cast<Get>(alsa.resolve("snd_mixer_selem_get_playback_volume"));
        const auto set = reinterpret_cast<Set>(alsa.resolve("snd_mixer_selem_set_playback_volume_all"));
        const auto unavailable = tr("Audio belum tersedia. Pengendali volume belum ditemukan.");
        if (!open || !attach || !reg || !load || !close || !first || !next || !name || !has || !range || !get || !set)
            return unavailable;
        void *mixer = nullptr;
        if (open(&mixer, 0) < 0) return unavailable;
        QString result = unavailable;
        if (attach(mixer, "hw:0") >= 0 && reg(mixer, nullptr, nullptr) >= 0 && load(mixer) >= 0) {
            for (const auto *wanted : {"Master", "Speaker", "PCM"}) {
                int scanned = 0;
                for (auto *element = first(mixer); element && ++scanned <= 512; element = next(element)) {
                    if (QByteArray(name(element)) != wanted || !has(element)) continue;
                    long low = 0, high = 0, current = 0, actual = 0;
                    if (range(element, &low, &high) < 0 || high <= low || low < 0 || high > 1000000
                        || get(element, 0, &current) < 0) continue;
                    const auto step = std::max(1L, (high - low + 19) / 20);
                    const auto value = std::clamp(current + direction * step, low, high);
                    if (set(element, value) >= 0 && get(element, 0, &actual) >= 0)
                        result = tr("Volume %1%").arg(qRound(100.0 * (actual - low) / (high - low)));
                    close(mixer);
                    return result;
                }
            }
        }
        close(mixer);
        return result;
    }

    void changeVolume(int direction)
    {
        if (native) {
            pending = std::clamp(pending + direction, -20, 20);
            if (!busy) runVolume();
        } else {
            message = tr("Audio belum tersedia. Pengendali volume belum ditemukan.");
            emit volumeMessageChanged();
        }
        emit volumeRequested(direction);
    }

    void runVolume()
    {
        busy = true;
        const int direction = pending;
        pending = 0;
        worker.start([this, direction] {
            const auto result = mixerStep(direction);
            QMetaObject::invokeMethod(this, [this, result] {
                message = result;
                busy = false;
                emit volumeMessageChanged();
                if (pending) runVolume();
            }, Qt::QueuedConnection);
        });
    }

    const bool native;
    int count = 0, pending = 0;
    bool busy = false;
    QString message;
    QThreadPool worker;
};
