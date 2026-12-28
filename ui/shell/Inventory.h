#pragma once

#include <QDateTime>
#include <QDir>
#include <QDirListing>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QThreadPool>
#include <QVariant>
#include <algorithm>
#include <atomic>
#include <utility>

// Offline browsing. Keep one page, and never let a late scan restore a closed view.
class Inventory final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList packages READ packages NOTIFY changed)
    Q_PROPERTY(QString packageError READ packageError NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString fileError READ fileError NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(int pageIndex READ pageIndex NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)

public:
    static constexpr int pageSize = 64;

    Inventory(const QString &base, const QString &database)
        : root(base.isEmpty() ? QString() : QDir(base).canonicalPath()), current(root), database(database)
    {
        worker.setMaxThreadCount(1);
        worker.setExpiryTimeout(5000);
    }

    ~Inventory() override
    {
        cancel();
        worker.waitForDone();
    }

    QString folder() const { return root.isEmpty() ? QStringLiteral(".") : QDir(root).relativeFilePath(current); }
    QVariantList entries() const { return view == Files ? chunk.rows : QVariantList{}; }
    QVariantList packages() const { return view == Packages ? chunk.rows : QVariantList{}; }
    QString fileError() const { return view == Files ? chunk.error : QString(); }
    QString packageError() const { return view == Packages ? chunk.error : QString(); }
    bool loading() const { return busy; }
    int pageIndex() const { return index; }
    bool hasNext() const { return chunk.more; }

    Q_INVOKABLE void showFiles() { load(Files, filePage); }
    Q_INVOKABLE void showPackages() { load(Packages, packagePage); }
    Q_INVOKABLE void unload() { load(None, 0); }
    Q_INVOKABLE void refresh() { load(view, 0); }
    Q_INVOKABLE void turn(int direction)
    {
        if (!busy && ((direction == -1 && index > 0) || (direction == 1 && hasNext())))
            load(view, index + direction);
    }

    Q_INVOKABLE bool navigate(const QString &name)
    {
        if (view != Files || root.isEmpty() || name.isEmpty() || name.contains('/') || name == ".")
            return false;
        const QFileInfo next(QDir(current), name);
        const QString path = next.canonicalFilePath();
        if (next.isSymLink() || path.isEmpty() || !next.isDir() || !inside(path))
            return false;
        current = path;
        refresh();
        return true;
    }

signals:
    void changed();

private:
    enum View { None, Files, Packages };
    struct Chunk {
        QVariantList rows;
        QString error;
        bool more = false;
    };

    void cancel()
    {
        ++serial;
        worker.clear();
    }

    void load(View next, int page)
    {
        cancel();
        chunk = {};
        view = next;
        index = page;
        if (next == Files)
            filePage = page;
        if (next == Packages)
            packagePage = page;
        busy = next != None;
        if (busy) {
            const auto request = serial.load();
            worker.start([this, request, next, page, path = current] {
                Chunk result;
                if (next == Files)
                    listFiles(path, page, request, result);
                else if (!loadDatabase(page, request, result)) {
                    result = {};
                    result.error = tr("Database apk tidak terbaca. Pilih berkas installed dari rootfs Alpine.");
                }
                if (request != serial)
                    return;
                QMetaObject::invokeMethod(this, [this, request, result = std::move(result)]() mutable {
                    if (request != serial)
                        return;
                    chunk = std::move(result);
                    busy = false;
                    emit changed();
                }, Qt::QueuedConnection);
            });
        }
        emit changed();
    }

    bool inside(const QString &path) const
    {
        const QString relative = QDir(root).relativeFilePath(path);
        return !QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../");
    }

    void listFiles(const QString &path, int page, unsigned request, Chunk &out) const
    {
        const QDir dir(path);
        if (root.isEmpty() || dir.canonicalPath() != path || !inside(path) || !dir.isReadable()) {
            out.error = tr("Folder tidak bisa dibaca. Periksa izin lalu muat ulang.");
            return;
        }
        QList<QFileInfo> items;
        qsizetype skip = qsizetype(page) * pageSize;
        for (const auto &file : QDirListing(path, QDirListing::IteratorFlag::ExcludeOther)) {
            if (request != serial)
                return;
            if (file.isSymLink())
                continue;
            if (skip > 0) {
                --skip;
                continue;
            }
            if (items.size() == pageSize) {
                out.more = true;
                break;
            }
            items.append(file.fileInfo());
        }
        std::sort(items.begin(), items.end(), [](const QFileInfo &a, const QFileInfo &b) {
            if (a.isDir() != b.isDir())
                return a.isDir();
            return a.fileName().compare(b.fileName(), Qt::CaseInsensitive) < 0;
        });
        for (const auto &file : std::as_const(items)) {
            if (request != serial)
                return;
            out.rows.append(QVariantMap{{"name", file.fileName()}, {"directory", file.isDir()},
                                        {"bytes", file.size()}, {"modified", file.lastModified().toString(Qt::ISODate)}});
        }
    }

    bool loadDatabase(int page, unsigned request, Chunk &out) const
    {
        QFile file(database);
        const QFileInfo info(file);
        if (!info.isFile() || info.isSymLink() || info.size() > 8 * 1024 * 1024 || !file.open(QFile::ReadOnly))
            return false;
        QVariantMap entry;
        int count = 0;
        // Validate the tail too, even though only this page is retained.
        while (!file.atEnd() || !entry.isEmpty()) {
            if (request != serial)
                return false;
            const auto raw = file.atEnd() ? QByteArray{} : file.readLine(16386);
            if (file.error() != QFile::NoError || raw.size() > 16384 || file.pos() > 8 * 1024 * 1024)
                return false;
            const auto line = raw.trimmed();
            if (line.isEmpty()) {
                if (entry.isEmpty())
                    continue;
                if (!entry.contains("P") || !entry.contains("V"))
                    return false;
                if (count / pageSize == page)
                    out.rows.append(entry);
                else if (count / pageSize > page)
                    out.more = true;
                ++count;
                entry.clear();
            } else if (line.size() > 2 && line[1] == ':' && QByteArray("PVATL").contains(line[0])) {
                const auto key = QString::fromLatin1(line.left(1));
                if (entry.contains(key))
                    return false;
                entry.insert(key, QString::fromUtf8(line.mid(2)));
            }
        }
        return file.error() == QFile::NoError && (count > 0 || file.size() == 0);
    }

    const QString root;
    QString current;
    const QString database;
    View view = None;
    int index = 0, filePage = 0, packagePage = 0;
    bool busy = false;
    Chunk chunk;
    std::atomic<unsigned> serial{0};
    QThreadPool worker;
};
