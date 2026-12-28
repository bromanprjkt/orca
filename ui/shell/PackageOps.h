#pragma once

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QVariantMap>

// Fixed apk add/remove transactions. The package name reaches apk as one argv
// entry, never through a shell, so a name cannot inject commands. One operation
// runs at a time; the latest result stays in `last` until the next one starts.
class PackageOps final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap last READ last NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    explicit PackageOps(int timeoutMs, QString program, QString root = {})
        : apk(std::move(program)), target(std::move(root))
    {
        timer.setInterval(timeoutMs);
        timer.setSingleShot(true);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.setStandardInputFile(QProcess::nullDevice());
        connect(&timer, &QTimer::timeout, this, [this] { stop(tr("Waktu habis")); });
        connect(&process, &QProcess::readyReadStandardOutput, this, &PackageOps::collect);
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                problem = tr("apk tidak dapat dijalankan");
                processFinished(-1, QProcess::CrashExit);
            }
        });
        connect(&process, &QProcess::finished, this, &PackageOps::processFinished);
    }

    ~PackageOps() override
    {
        if (busy()) {
            stop(tr("Dibatalkan"));
            process.waitForFinished(1000);
        }
    }

    QVariantMap last() const { return entry; }
    bool busy() const { return running; }

    // A standalone inventory file does not identify an apk transaction target.
    static QString packageRoot(const QString &path)
    {
        if (path.isEmpty())
            return {};
        const auto root = QDir(path).canonicalPath();
        if (root.isEmpty() || root == "/")
            return {};
        for (const auto *suffix : {"/lib/apk/db/installed", "/etc/apk/world"}) {
            const QFileInfo file(root + suffix);
            if (!file.isFile() || !file.isWritable() || file.canonicalFilePath() != file.filePath())
                return {};
        }
        return root;
    }

    Q_INVOKABLE bool install(const QString &package) { return start(QStringLiteral("add"), package); }
    Q_INVOKABLE bool remove(const QString &package) { return start(QStringLiteral("del"), package); }
    Q_INVOKABLE void cancel() { stop(tr("Dibatalkan")); }

signals:
    void changed();

private:
    // An apk atom: a name plus at most one version constraint, e.g. jq, nginx=1.27,
    // musl>=1.2. Spaces, quotes and shell metacharacters are rejected here.
    static bool validName(const QString &name)
    {
        static const QRegularExpression atom(
            "^[A-Za-z0-9][A-Za-z0-9.+-]*(?:[<>=~]=?[A-Za-z0-9][A-Za-z0-9.+-]*)?$");
        return name.size() <= 128 && atom.match(name).hasMatch();
    }

    bool start(const QString &action, const QString &package)
    {
        const QString name = package.trimmed();
        if (running || !validName(name) || apk.isEmpty() || (!target.isEmpty() && packageRoot(target) != target))
            return false;
        entry = QVariantMap{{"action", action}, {"package", name}, {"output", QString()},
                            {"problem", QString()}, {"pending", true}};
        output.clear();
        problem.clear();
        running = true;
        timer.start();
        QStringList args;
        if (!target.isEmpty()) {
            args << "--root" << target << "--arch" << "aarch64" << "--no-network"
                 << "--no-scripts" << "--no-commit-hooks" << "--no-logfile";
        }
        args << action;
        if (!target.isEmpty() && action == "add")
            args << "--usermode";
        process.start(apk, args << name);
        emit changed();
        return true;
    }

    void stop(const QString &reason)
    {
        if (!running)
            return;
        problem = reason;
        if (process.state() == QProcess::NotRunning)
            processFinished(process.exitCode(), process.exitStatus());
        else
            process.kill();
    }

    void collect()
    {
        constexpr qsizetype maxBytes = 16384;
        const auto bytes = process.readAllStandardOutput();
        const auto remaining = maxBytes - output.size();
        output.append(bytes.left(remaining));
        if (bytes.size() > remaining && problem.isEmpty())
            stop(tr("Keluaran melebihi 16 KiB"));
    }

    void processFinished(int code, QProcess::ExitStatus status)
    {
        if (!running)
            return;
        timer.stop();
        collect();
        if (problem.isEmpty() && status == QProcess::CrashExit)
            problem = tr("Proses terhenti");
        auto result = entry;
        result.insert("pending", false);
        result.insert("output", QString::fromUtf8(output));
        result.insert("code", code);
        result.insert("failed", code != 0 || !problem.isEmpty());
        result.insert("problem", problem);
        entry = result;
        running = false;
        emit changed();
    }

    const QString apk;
    const QString target;
    QProcess process;
    QTimer timer;
    QByteArray output;
    QString problem;
    QVariantMap entry;
    bool running = false;
};
