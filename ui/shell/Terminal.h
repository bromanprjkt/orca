#pragma once

#include "ClientEnvironment.h"

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <signal.h>
#include <unistd.h>

// Local, non-interactive commands. Each invocation gets its own shell and session.
class Terminal final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY historyChanged)

public:
    explicit Terminal(int timeoutMs = 10000)
    {
        timer.setInterval(timeoutMs);
        timer.setSingleShot(true);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.setStandardInputFile(QProcess::nullDevice());
        using Flag = QProcess::UnixProcessFlag;
        process.setUnixProcessParameters(Flag::CreateNewSession | Flag::CloseFileDescriptors);
        connect(&timer, &QTimer::timeout, this, [this] { stop(tr("Waktu habis")); });
        connect(&process, &QProcess::readyReadStandardOutput, this, &Terminal::collect);
        connect(&process, &QProcess::started, this, [this] {
            if (!problem.isEmpty())
                stop(problem);
        });
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                problem = tr("Shell tidak dapat dibuka");
                finish(-1, QProcess::CrashExit);
            }
        });
        connect(&process, &QProcess::finished, this, &Terminal::finish);
    }

    ~Terminal() override
    {
        if (busy()) {
            cancel();
            process.waitForFinished(1000);
        }
    }

    QVariantList history() const { return entries; }
    bool busy() const { return running; }

    Q_INVOKABLE bool run(const QString &command)
    {
        const QString line = command.trimmed();
        if (busy() || geteuid() == 0 || line.isEmpty() || line.size() > 1024 || line.contains(QChar::Null))
            return false;
        if (entries.size() == 32)
            entries.removeFirst();
        entries.append(QVariantMap{{"command", line}, {"output", QString()}, {"pending", true}});
        output.clear();
        problem.clear();
        if (qgetenv("ORCA_WINDOW_SYSTEM") == "wayland")
            process.setProcessEnvironment(waylandClientEnvironment(qgetenv("WAYLAND_DISPLAY")));
        running = true;
        timer.start();
        process.start("/bin/sh", {"-c", line});
        emit historyChanged();
        return true;
    }

    Q_INVOKABLE void cancel() { stop(tr("Dibatalkan")); }

    Q_INVOKABLE void clear()
    {
        if (busy())
            return;
        entries.clear();
        output.clear();
        emit historyChanged();
    }

signals:
    void historyChanged();

private:
    void stop(const QString &reason)
    {
        if (!busy())
            return;
        problem = reason;
        // The child is a session leader. Include its foreground pipeline on cancellation.
        const auto pid = process.processId();
        if (process.state() == QProcess::Running && pid > 1 && ::killpg(pid, SIGKILL) != 0)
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

    void finish(int code, QProcess::ExitStatus status)
    {
        timer.stop();
        collect();
        if (problem.isEmpty() && status == QProcess::CrashExit)
            problem = tr("Proses terhenti");
        auto entry = entries.last().toMap();
        entry.insert("pending", false);
        entry.insert("output", QString::fromUtf8(output));
        entry.insert("code", code);
        entry.insert("failed", code != 0 || !problem.isEmpty());
        entry.insert("problem", problem);
        entries.last() = entry;
        running = false;
        emit historyChanged();
    }

    QVariantList entries;
    QProcess process;
    QTimer timer;
    QByteArray output;
    QString problem;
    bool running = false;
};
