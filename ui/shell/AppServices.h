#pragma once

#include "Inventory.h"
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QProcess>
#include <QTimer>
#include <unistd.h>

class AppServices final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool androidAvailable READ androidAvailable CONSTANT)
    Q_PROPERTY(bool browserAvailable READ browserAvailable CONSTANT)
    Q_PROPERTY(bool cameraAvailable READ cameraAvailable CONSTANT)
    Q_PROPERTY(bool androidBusy READ androidBusy NOTIFY changed)
    Q_PROPERTY(QString androidMessage READ androidMessage NOTIFY changed)

public:
    explicit AppServices(Inventory &inventory, bool wayland = QGuiApplication::platformName().startsWith("wayland"),
                         QString waydroid = QStringLiteral("/usr/bin/waydroid"),
                         QString firefox = QStringLiteral("/usr/bin/firefox"))
        : files(inventory), waydroid(std::move(waydroid)), firefox(std::move(firefox)),
          android(wayland && geteuid() != 0 && QFileInfo(this->waydroid).isExecutable()),
          browser(wayland && geteuid() != 0 && QFileInfo(this->firefox).isExecutable()),
          multimedia(QFileInfo(QLibraryInfo::path(QLibraryInfo::QmlImportsPath)
                               + "/QtMultimedia/qmldir").isFile())
    {
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (step != Idle) {
                finish(tr("Waydroid tidak merespons. Periksa hasil di sesi Android sebelum mencoba ulang."));
                process.kill();
            }
        });
        connect(&process, &QProcess::readyRead, this, [this] {
            const auto data = process.readAll();
            if (step == Idle) return;
            if (output.size() + data.size() > 8192) {
                finish(tr("Respons Waydroid tidak dapat diperiksa."));
                process.kill();
            } else {
                output += data;
            }
        });
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (step != Idle && error == QProcess::FailedToStart)
                finish(tr("Waydroid gagal dijalankan."));
        });
        connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            if (step == Idle) return;
            timer.stop();
            if (code != 0 || status != QProcess::NormalExit) {
                finish(tr("Waydroid gagal memproses permintaan."));
            } else if (step == Check) {
                if (!runningHere(output, geteuid(), qgetenv("WAYLAND_DISPLAY"))) {
                    finish(tr("Jalankan sesi Waydroid dengan akun dan layar Wayland yang sama."));
                } else if (!unchanged()) {
                    finish(tr("Berkas berubah atau sudah tidak tersedia."));
                } else {
                    step = Install;
                    const int fd = source.handle();
                    // Waydroid opens the APK in its own process. Pass the opened file,
                    // so a rename after validation cannot substitute another path.
                    process.setChildProcessModifier([fd] {
                        if (::fcntl(fd, F_SETFD, 0) < 0) ::_exit(126);
                    });
                    run({"app", "install", QStringLiteral("/proc/self/fd/%1").arg(fd)}, 45000);
                }
            } else {
                // Waydroid can log an error and still exit zero. Even clean output
                // does not prove PackageManager installed this APK.
                finish(output.toLower().contains("error") || output.toLower().contains("failed")
                           ? tr("Waydroid melaporkan kesalahan. Periksa sesi Android.")
                           : tr("Permintaan dikirim. Periksa aplikasi di sesi Android."));
            }
        });
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.setStandardInputFile(QProcess::nullDevice());
    }

    ~AppServices() override
    {
        process.disconnect(this);
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
    }

    bool androidAvailable() const { return android; }
    bool browserAvailable() const { return browser; }
    bool cameraAvailable() const { return multimedia; }
    bool androidBusy() const { return step != Idle; }
    QString androidMessage() const { return message; }

    static bool runningHere(const QByteArray &status, uid_t uid, const QByteArray &display)
    {
        if (display.isEmpty()) return false;
        QByteArray session, container, waylandDisplay, user;
        for (const auto &line : status.split('\n')) {
            const auto colon = line.indexOf(':');
            if (colon < 0) continue;
            const auto key = line.left(colon).trimmed();
            const auto value = line.mid(colon + 1).trimmed();
            if (key == "Session") session = value;
            else if (key == "Container") container = value;
            else if (key == "Wayland display") waylandDisplay = value;
            else if (key == "Session user") user = value;
        }
        return session == "RUNNING" && (container == "RUNNING" || container == "FROZEN")
               && waylandDisplay == display && user.endsWith('(' + QByteArray::number(uid) + ')');
    }

    Q_INVOKABLE void installApk(const QString &name)
    {
        if (!android || step != Idle || process.state() != QProcess::NotRunning) return;
        if (!files.openAndroidPackage(name, source) || source.handle() < 3
            || ::fstat(source.handle(), &original) != 0) {
            finish(tr("Pilih APK Android yang valid dari folder Berkas. Batas ukuran 512 MiB."));
            return;
        }
        filename = name;
        folder = files.folder();
        step = Check;
        message = tr("Memeriksa sesi Android…");
        emit changed();
        run({"status"}, 5000);
    }

    Q_INVOKABLE void cancelPending()
    {
        // An install already handed to Android may continue there.
        if (step == Check) { finish({}); process.kill(); }
        else if (step == Idle) { message.clear(); emit changed(); }
    }

    Q_INVOKABLE bool openBrowser()
    {
        if (!browser) return false;
        QProcess launch;
        launch.setProgram(firefox);
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("MOZ_ENABLE_WAYLAND", "1");
        launch.setProcessEnvironment(env);
        launch.setStandardOutputFile(QProcess::nullDevice());
        launch.setStandardErrorFile(QProcess::nullDevice());
        launch.setStandardInputFile(QProcess::nullDevice());
        return launch.startDetached();
    }

signals:
    void changed();

private:
    enum Step { Idle, Check, Install };
    bool unchanged() const
    {
        QFile file;
        struct stat now {};
        return folder == files.folder() && files.openAndroidPackage(filename, file)
               && ::fstat(file.handle(), &now) == 0
               && now.st_dev == original.st_dev && now.st_ino == original.st_ino
               && now.st_size == original.st_size && now.st_ctim.tv_sec == original.st_ctim.tv_sec
               && now.st_ctim.tv_nsec == original.st_ctim.tv_nsec;
    }

    void run(const QStringList &args, int timeout)
    {
        output.clear();
        timer.start(timeout);
        process.start(waydroid, args);
    }
    void finish(const QString &result)
    {
        timer.stop();
        filename.clear();
        folder.clear();
        source.close();
        process.setChildProcessModifier({});
        output.clear();
        message = result;
        step = Idle;
        emit changed();
    }
    Inventory &files;
    const QString waydroid, firefox;
    const bool android, browser, multimedia;
    QProcess process;
    QTimer timer;
    QFile source;
    struct stat original {};
    QByteArray output;
    Step step = Idle;
    QString filename, folder, message;
};
