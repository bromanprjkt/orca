#pragma once

#include "Inventory.h"
#include "ClientEnvironment.h"
#include "WaylandHost.h"
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QProcess>
#include <QTimer>
#include <unistd.h>
#include <sys/prctl.h>

class AppServices final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool androidAvailable READ androidAvailable CONSTANT)
    Q_PROPERTY(bool browserAvailable READ browserAvailable CONSTANT)
    Q_PROPERTY(bool browserRunning READ browserRunning NOTIFY browserChanged)
    Q_PROPERTY(QString browserMessage READ browserMessage NOTIFY browserChanged)
    Q_PROPERTY(bool cameraAvailable READ cameraAvailable CONSTANT)
    Q_PROPERTY(bool androidBusy READ androidBusy NOTIFY changed)
    Q_PROPERTY(QString androidMessage READ androidMessage NOTIFY changed)

public:
    explicit AppServices(Inventory &inventory, bool wayland = QGuiApplication::platformName().startsWith("wayland"),
                         QString waydroid = QStringLiteral("/usr/bin/waydroid"),
                         QString firefox = QStringLiteral("/usr/bin/firefox"), WaylandHost *host = nullptr)
        : files(inventory), waydroid(std::move(waydroid)), firefox(std::move(firefox)),
          host(host),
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
        browserProcess.setStandardInputFile(QProcess::nullDevice());
        browserProcess.setStandardOutputFile(QProcess::nullDevice());
        using Flag = QProcess::UnixProcessFlag;
        browserProcess.setUnixProcessParameters(Flag::CreateNewSession | Flag::CloseFileDescriptors);
        const auto shellPid = getpid();
        browserProcess.setChildProcessModifier([shellPid] {
            if (::prctl(PR_SET_PDEATHSIG, SIGTERM) != 0 || getppid() != shellPid) ::_exit(126);
        });
        connect(&browserProcess, &QProcess::started, this, [this] {
            browserDetail = tr("Menunggu jendela Firefox…");
            emit browserChanged();
        });
        connect(&browserProcess, &QProcess::errorOccurred, this, [this] {
            browserDetail = tr("Firefox gagal dijalankan.");
            qWarning("ORCA Firefox failed to start or communicate");
            emit browserChanged();
        });
        connect(&browserProcess, &QProcess::readyReadStandardError, this, &AppServices::collectBrowserError);
        connect(&browserProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            collectBrowserError();
            qInfo("ORCA Firefox exit status=%s code=%d stderr-bytes=%llu category=%s",
                  status == QProcess::NormalExit ? "normal" : "crash", code,
                  static_cast<unsigned long long>(browserErrorBytes), browserDiagnostic(browserError));
            browserDetail = status == QProcess::NormalExit && code == 0
                ? tr("Firefox telah ditutup.") : tr("Firefox berhenti. Coba buka kembali.");
            browserError.clear();
            emit browserChanged();
        });
        if (host) connect(host, &WaylandHost::inputChanged, this, [this] {
            if (this->host->secure() && browserRunning()) browserProcess.terminate();
        });
    }

    ~AppServices() override
    {
        browserProcess.disconnect(this);
        if (browserProcess.state() != QProcess::NotRunning) {
            browserProcess.terminate();
            if (!browserProcess.waitForFinished(1000)) {
                browserProcess.kill();
                browserProcess.waitForFinished(1000);
            }
        }
        process.disconnect(this);
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
    }

    bool androidAvailable() const { return android; }
    bool browserAvailable() const { return browser; }
    bool browserRunning() const { return browserProcess.state() != QProcess::NotRunning; }
    QString browserMessage() const { return browserDetail; }
    static const char *browserDiagnostic(const QByteArray &data)
    {
        const auto lower = data.toLower();
        // Return only fixed categories. Stderr may contain browsing or profile data.
        if (lower.contains("error loading shared librar") || lower.contains("error relocating ")
            || lower.contains("xpcomglueload error") || lower.contains("couldn't load xpcom"))
            return "libraries";
        if (lower.contains("cancreateusernamespace") || lower.contains("sandbox")) return "sandbox";
        if (lower.contains("out of memory") || lower.contains("cannot allocate memory")
            || lower.contains("failed to allocate")) return "memory";
        if (lower.contains("profile cannot be loaded") || lower.contains("profile is missing")
            || lower.contains("firefox is already running") || lower.contains("failed to lock profile"))
            return "profile";
        if (lower.contains("wayland") || lower.contains("wl_display")) return "wayland";
        if (lower.contains("egl") || lower.contains("glxtest") || lower.contains("rendercompositor")
            || lower.contains("webrender") || lower.contains("wr_renderer")) return "graphics";
        if (lower.contains("exceptionhandler::generatedump") || lower.contains("crashreporter")
            || lower.contains("minidump")) return "crash-handler";
        return data.isEmpty() ? "none" : "unclassified";
    }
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
        if (!browser || (host && (!host->isCreated() || host->secure()))) return false;
        if (browserRunning()) return true;
        auto env = waylandClientEnvironment(host ? host->socketName() : qgetenv("WAYLAND_DISPLAY"));
        env.insert("MOZ_ENABLE_WAYLAND", "1");
        browserError.clear();
        browserErrorBytes = 0;
        browserProcess.setProcessEnvironment(env);
        browserProcess.start(firefox, {"--no-remote", "--new-window"});
        return true;
    }

signals:
    void changed();
    void browserChanged();

private:
    enum Step { Idle, Check, Install };
    void collectBrowserError()
    {
        const auto data = browserProcess.readAllStandardError();
        browserErrorBytes += quint64(data.size());
        browserError += data.left(qMax(0, 16384 - int(browserError.size())));
    }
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
    WaylandHost *const host;
    const bool android, browser, multimedia;
    QProcess process, browserProcess;
    QTimer timer;
    QFile source;
    struct stat original {};
    QByteArray output, browserError;
    quint64 browserErrorBytes = 0;
    Step step = Idle;
    QString filename, folder, message, browserDetail;
};
