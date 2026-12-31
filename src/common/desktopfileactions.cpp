#include "desktopfileactions.h"

#include "launchenvironment.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrentRun>

namespace
{

QString gnomeClipboardFormat()
{
    return QStringLiteral("x-special/gnome-copied-files");
}

QString trimmedError(const QByteArray &data)
{
    QString text = QString::fromLocal8Bit(data).trimmed();
    if (text.size() > 220) {
        text = text.left(220) + QStringLiteral("…");
    }
    return text;
}

bool isDotFileName(const QString &name)
{
    return name.startsWith(QLatin1Char('.')) && name.count(QLatin1Char('.')) == 1;
}

bool pathExists(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

} // namespace

DesktopFileActions::DesktopFileActions(QObject *parent)
    : QObject(parent)
{
    m_fileWorker.setMaxThreadCount(1);
    m_fileWorker.setExpiryTimeout(-1);
    ensureTrashDirs();

    m_trashTimer.setSingleShot(true);
    m_trashTimer.setInterval(120);
    connect(&m_trashTimer, &QTimer::timeout, this, &DesktopFileActions::refreshTrashCount);

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            &DesktopFileActions::scheduleTrashRefresh);
    m_watcher.addPath(trashFilesDir());
    m_watcher.addPath(trashInfoDir());

    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        connect(clipboard, &QClipboard::dataChanged, this, [this] {
            if (m_ignoreClipboardChange) {
                return;
            }
            m_hasInternalClipboard = false;
            m_clipboardPaths.clear();
            m_clipboardCut = false;
            emit clipboardChanged();
        });
    }

    refreshTrashCount();
}

QString DesktopFileActions::trashRoot() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/Trash");
}

QString DesktopFileActions::trashFilesDir() const
{
    return trashRoot() + QStringLiteral("/files");
}

QString DesktopFileActions::trashInfoDir() const
{
    return trashRoot() + QStringLiteral("/info");
}

void DesktopFileActions::ensureTrashDirs() const
{
    QDir().mkpath(trashFilesDir());
    QDir().mkpath(trashInfoDir());
}

void DesktopFileActions::scheduleTrashRefresh()
{
    ensureTrashDirs();
    m_trashTimer.start();
}

void DesktopFileActions::refreshTrashCount()
{
    ensureTrashDirs();
    if (!m_watcher.directories().contains(trashFilesDir())) {
        m_watcher.addPath(trashFilesDir());
    }
    if (!m_watcher.directories().contains(trashInfoDir())) {
        m_watcher.addPath(trashInfoDir());
    }
    const QString directory = trashFilesDir();
    const int generation = ++m_trashRefreshGeneration;
    auto *watcher = new QFutureWatcher<int>(this);
    connect(watcher, &QFutureWatcher<int>::finished, this, [this, watcher, generation] {
        const int count = watcher->result();
        watcher->deleteLater();
        if (generation == m_trashRefreshGeneration && count != m_trashCount) {
            m_trashCount = count;
            emit trashCountChanged();
        }
    });
    watcher->setFuture(QtConcurrent::run([directory] {
        return int(QDir(directory).entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                             | QDir::Hidden | QDir::System).size());
    }));
}

QStringList DesktopFileActions::clipboardPaths() const
{
    if (m_hasInternalClipboard && !m_clipboardPaths.isEmpty()) {
        return m_clipboardPaths;
    }

    QStringList paths;
    const QMimeData *mime = QGuiApplication::clipboard()
        ? QGuiApplication::clipboard()->mimeData()
        : nullptr;
    if (!mime) {
        return paths;
    }

    if (mime->hasFormat(gnomeClipboardFormat())) {
        const QByteArray data = mime->data(gnomeClipboardFormat());
        const QList<QByteArray> lines = data.split('\n');
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines.at(i).trimmed();
            if (line.isEmpty()) {
                continue;
            }
            const QString path = QUrl::fromEncoded(line).toLocalFile();
            if (!path.isEmpty()) {
                paths.append(path);
            }
        }
        if (!paths.isEmpty()) {
            return paths;
        }
    }

    const QList<QUrl> urls = mime->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }
    return paths;
}

bool DesktopFileActions::clipboardIsCut() const
{
    if (m_hasInternalClipboard) {
        return m_clipboardCut;
    }
    const QMimeData *mime = QGuiApplication::clipboard()
        ? QGuiApplication::clipboard()->mimeData()
        : nullptr;
    if (!mime || !mime->hasFormat(gnomeClipboardFormat())) {
        return false;
    }
    return mime->data(gnomeClipboardFormat()).startsWith("cut\n");
}

bool DesktopFileActions::canPaste() const
{
    return !clipboardPaths().isEmpty();
}

bool DesktopFileActions::setClipboardPaths(const QStringList &paths, bool cut)
{
    QStringList absolute;
    QStringList names;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!pathExists(path)) {
            emit actionFailed(tr("El archivo ya no existe"));
            continue;
        }
        absolute.append(info.absoluteFilePath());
        names.append(info.fileName());
    }
    if (absolute.isEmpty())
        return false;

    m_clipboardPaths = absolute;
    m_clipboardCut = cut;
    m_hasInternalClipboard = true;
    ++m_clipboardRevision;

    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        auto *mime = new QMimeData;
        QList<QUrl> urls;
        QByteArray gnome = cut ? QByteArrayLiteral("cut\n") : QByteArrayLiteral("copy\n");
        for (const QString &path : absolute) {
            const QUrl url = QUrl::fromLocalFile(path);
            urls.append(url);
            gnome += url.toEncoded();
            gnome += '\n';
        }
        mime->setUrls(urls);
        mime->setData(gnomeClipboardFormat(), gnome);

        m_ignoreClipboardChange = true;
        clipboard->setMimeData(mime);
        m_ignoreClipboardChange = false;
    }

    emit clipboardChanged();
    const QString label = names.size() == 1 ? names.first()
                                            : tr("%1 elementos").arg(names.size());
    emit actionFinished(cut ? tr("Cortado: %1").arg(label)
                            : tr("Copiado: %1").arg(label));
    return true;
}

void DesktopFileActions::clearClipboard()
{
    m_hasInternalClipboard = false;
    m_clipboardPaths.clear();
    m_clipboardCut = false;
    ++m_clipboardRevision;

    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        m_ignoreClipboardChange = true;
        clipboard->clear();
        m_ignoreClipboardChange = false;
    }
    emit clipboardChanged();
}

bool DesktopFileActions::copyPath(const QString &path)
{
    return copyPaths({path});
}

bool DesktopFileActions::cutPath(const QString &path)
{
    return cutPaths({path});
}

bool DesktopFileActions::copyPaths(const QStringList &paths)
{
    return setClipboardPaths(paths, false);
}

bool DesktopFileActions::cutPaths(const QStringList &paths)
{
    return setClipboardPaths(paths, true);
}

QString DesktopFileActions::uniqueName(const QString &directory, const QString &name,
                                       bool directoryEntry)
{
    QFileInfo info(name);
    QString base = name;
    QString suffix;
    const bool hasExtension = !directoryEntry && !isDotFileName(name)
        && !info.suffix().isEmpty();
    if (hasExtension) {
        base = info.completeBaseName();
        suffix = QStringLiteral(".") + info.suffix();
    }

    QString candidate = name;
    int counter = 2;
    while (pathExists(directory + QLatin1Char('/') + candidate)) {
        candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(counter++).arg(suffix);
    }
    return candidate;
}

QString DesktopFileActions::uniquePath(const QString &desiredPath)
{
    QFileInfo info(desiredPath);
    if (!pathExists(desiredPath)) {
        return desiredPath;
    }
    const QString directory = info.absolutePath();
    const QString name = uniqueName(directory, info.fileName(), info.isDir());
    return directory + QLatin1Char('/') + name;
}

bool DesktopFileActions::copyPathRecursive(const QString &source, const QString &target)
{
    const QFileInfo info(source);
    if (!pathExists(source)) {
        return false;
    }

    if (info.isSymLink()) {
        if (pathExists(target)) {
            return false;
        }
        return QFile::link(info.symLinkTarget(), target);
    }

    if (info.isDir()) {
        if (!QDir().mkpath(target)) {
            return false;
        }
        QFile::setPermissions(target, info.permissions());

        const QDir dir(source);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        for (const QFileInfo &entry : entries) {
            const QString childTarget =
                target + QLatin1Char('/') + entry.fileName();
            if (!copyPathRecursive(entry.absoluteFilePath(), childTarget)) {
                return false;
            }
        }
        return true;
    }

    if (pathExists(target)) {
        return false;
    }
    if (!QFile::copy(source, target)) {
        return false;
    }
    QFile::setPermissions(target, info.permissions());
    return true;
}

bool DesktopFileActions::removePath(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) {
        return true;
    }
    if (info.isSymLink() || info.isFile()) {
        return QFile::remove(path);
    }
    if (info.isDir()) {
        return QDir(path).removeRecursively();
    }
    return false;
}

bool DesktopFileActions::movePath(const QString &source, const QString &target)
{
    if (QFile::rename(source, target)) {
        return true;
    }

    // Otro sistema de archivos: copiar y borrar el original.
    if (!copyPathRecursive(source, target)) {
        return false;
    }
    if (!removePath(source)) {
        removePath(target);
        return false;
    }
    return true;
}

bool DesktopFileActions::paste(const QString &destinationDirectory)
{
    const QStringList sources = clipboardPaths();
    if (sources.isEmpty()) {
        emit actionFailed(tr("No hay nada que pegar"));
        return false;
    }

    const bool cut = clipboardIsCut();
    const QString targetDir = QDir(destinationDirectory).absolutePath();
    runFileOperation([sources, targetDir, cut] {
        FileResult result;
        const QDir destination(targetDir);
        if (!destination.exists() && !QDir().mkpath(targetDir)) {
            result.errors << tr("No se pudo acceder a la carpeta de destino");
            return result;
        }
        for (const QString &source : sources) {
            const QFileInfo info(source);
            if (!pathExists(source))
                continue;
            QString target = targetDir + QLatin1Char('/') + info.fileName();
            const bool sameDirectory = info.absolutePath() == targetDir;
            if (!cut || !sameDirectory)
                target = uniquePath(target);
            if (cut && sameDirectory) {
                result.changed = true;
                continue;
            }
            if (!(cut ? movePath(source, target) : copyPathRecursive(source, target))) {
                result.errors << tr("No se pudo pegar %1").arg(info.fileName());
                continue;
            }
            result.changed = true;
        }
        if (result.changed)
            result.success = tr("Contenido pegado en %1").arg(QDir(targetDir).dirName());
        else if (result.errors.isEmpty())
            result.errors << tr("No hay nada que pegar");
        return result;
    }, [this, cut, sources](const FileResult &result) {
        // No borrar un portapapeles que el usuario haya cambiado durante la copia.
        if (cut && result.errors.isEmpty() && clipboardIsCut() && clipboardPaths() == sources)
            clearClipboard();
    });
    return true; // Operación aceptada; el resultado llega mediante las señales.
}

bool DesktopFileActions::renamePath(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")
        || name.contains(QLatin1Char('/')) || name.contains(QChar(0))) {
        emit actionFailed(tr("Nombre de archivo no válido"));
        return false;
    }
    runFileOperation([path, name] {
        FileResult result;
        const QFileInfo info(path);
        if (!pathExists(path)) {
            result.errors << tr("El archivo ya no existe");
            return result;
        }
        if (name == info.fileName())
            return result;
        const QString target = info.absolutePath() + QLatin1Char('/') + name;
        if (pathExists(target) && target != path)
            result.errors << tr("Ya existe un archivo con ese nombre");
        else if (!QFile::rename(path, target))
            result.errors << tr("No se pudo renombrar %1").arg(info.fileName());
        else {
            result.changed = true;
            result.success = tr("Renombrado a %1").arg(name);
        }
        return result;
    });
    return true;
}

void DesktopFileActions::runFileOperation(std::function<FileResult()> operation,
                                          std::function<void(const FileResult &)> completed)
{
    auto *watcher = new QFutureWatcher<FileResult>(this);
    connect(watcher, &QFutureWatcher<FileResult>::finished, this,
            [this, watcher, completed = std::move(completed)] {
        const FileResult result = watcher->result();
        watcher->deleteLater();
        if (result.refreshTrash)
            refreshTrashCount();
        if (result.changed)
            emit filesChanged();
        for (const QString &error : result.errors)
            emit actionFailed(error);
        if (!result.success.isEmpty())
            emit actionFinished(result.success);
        if (completed)
            completed(result);
    });
    watcher->setFuture(QtConcurrent::run(&m_fileWorker, std::move(operation)));
}

bool DesktopFileActions::moveToTrash(const QString &path)
{
    const QString filesDir = trashFilesDir();
    const QString infoDir = trashInfoDir();
    runFileOperation([path, filesDir, infoDir] {
        FileResult result;
        const QFileInfo info(path);
        if (!pathExists(path)) {
            result.errors << tr("El archivo ya no existe");
            return result;
        }
        const QString gio = toolPath(QStringLiteral("gio"));
        if (!gio.isEmpty()) {
            QProcess process;
            process.setProgram(gio);
            process.setArguments({QStringLiteral("trash"), info.absoluteFilePath()});
            process.setProcessEnvironment(Stellar::launchEnvironment());
            process.start();
            const bool started = process.waitForStarted(1500);
            if (started && !process.waitForFinished(5000)) {
                process.kill();
                process.waitForFinished(500);
                // Una operación con resultado desconocido no debe repetirse:
                // gio podría haber movido el archivo antes de agotarse el plazo.
                result.refreshTrash = true;
                result.changed = !pathExists(path);
                result.errors << tr("No se pudo confirmar si %1 se movió a la papelera")
                                     .arg(info.fileName());
                return result;
            }
            if (started && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
                result.refreshTrash = result.changed = true;
                result.success = tr("Movido a la papelera: %1").arg(info.fileName());
                return result;
            }
            if (!pathExists(path)) {
                result.refreshTrash = result.changed = true;
                result.errors << tr("No se pudo confirmar si %1 se movió a la papelera")
                                     .arg(info.fileName());
                return result;
            }
        }

        if (!QDir().mkpath(filesDir) || !QDir().mkpath(infoDir)) {
            result.errors << tr("No se pudo acceder a la papelera");
            return result;
        }
        const QString name = uniqueName(filesDir, info.fileName(), info.isDir());
        const QString target = filesDir + QLatin1Char('/') + name;
        if (!movePath(info.absoluteFilePath(), target)) {
            result.errors << tr("No se pudo mover %1 a la papelera").arg(info.fileName());
            return result;
        }
        QSaveFile metadata(infoDir + QLatin1Char('/') + name + QStringLiteral(".trashinfo"));
        bool registered = false;
        if (metadata.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            const QString encoded = QString::fromLatin1(
                QUrl::toPercentEncoding(info.absoluteFilePath(), "/"));
            const QByteArray contents = QStringLiteral("[Trash Info]\nPath=%1\nDeletionDate=%2\n")
                .arg(encoded, QDateTime::currentDateTime().toString(Qt::ISODate)).toUtf8();
            registered = metadata.write(contents) == contents.size() && metadata.commit();
        }
        if (!registered) {
            if (!movePath(target, info.absoluteFilePath()))
                result.errors << tr("No se pudo restaurar %1; permanece en %2")
                                     .arg(info.fileName(), target);
            result.refreshTrash = result.changed = true;
            result.errors << tr("No se pudo registrar %1 en la papelera").arg(info.fileName());
            return result;
        }
        result.refreshTrash = result.changed = true;
        result.success = tr("Movido a la papelera: %1").arg(info.fileName());
        return result;
    });
    return true;
}

bool DesktopFileActions::deletePermanently(const QString &path)
{
    runFileOperation([path] {
        FileResult result;
        const QFileInfo info(path);
        if (!pathExists(path))
            result.errors << tr("El archivo ya no existe");
        else if (!removePath(info.absoluteFilePath()))
            result.errors << tr("No se pudo eliminar %1").arg(info.fileName());
        else {
            result.changed = true;
            result.success = tr("Eliminado: %1").arg(info.fileName());
        }
        return result;
    });
    return true;
}

bool DesktopFileActions::emptyTrash()
{
    const QString filesDir = trashFilesDir();
    const QString infoDir = trashInfoDir();
    runFileOperation([filesDir, infoDir] {
        FileResult result;
        result.refreshTrash = result.changed = true;
        bool ok = QDir().mkpath(filesDir) && QDir().mkpath(infoDir);
        const QDir files(filesDir);
        const QFileInfoList entries = files.entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        for (const QFileInfo &entry : entries) {
            if (!removePath(entry.absoluteFilePath())) {
                ok = false;
                continue;
            }
            const QString metadata = infoDir + QLatin1Char('/') + entry.fileName()
                + QStringLiteral(".trashinfo");
            if (QFileInfo::exists(metadata) && !QFile::remove(metadata))
                ok = false;
        }
        // No tocar metadatos ajenos a esta lista: otro proceso podría estar
        // moviendo nuevos archivos a la papelera simultáneamente.
        if (ok)
            result.success = tr("Papelera vaciada");
        else
            result.errors << tr("No se pudieron eliminar todos los elementos de la papelera");
        return result;
    });
    return true;
}

qint64 DesktopFileActions::directorySize(const QString &path)
{
    const QFileInfo info(path);
    if (info.isFile() && !info.isDir()) {
        return info.size();
    }
    if (!info.isDir() || info.isSymLink()) {
        return 0;
    }

    qint64 total = 0;
    int visited = 0;
    QElapsedTimer timer;
    timer.start();
    QDirIterator iterator(path, QDir::Files | QDir::Hidden | QDir::System
                                    | QDir::NoSymLinks,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext() && visited < 20000 && timer.elapsed() < 500) {
        iterator.next();
        total += iterator.fileInfo().size();
        ++visited;
    }
    return total;
}

QString DesktopFileActions::formatSize(qint64 bytes)
{
    const QLocale locale;
    if (bytes < 1024) {
        return tr("%1 B").arg(locale.toString(bytes));
    }

    static const char *units[] = {"KB", "MB", "GB", "TB"};
    double value = double(bytes) / 1024.0;
    int unit = 0;
    while (value >= 1024.0 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    return tr("%1 %2").arg(locale.toString(value, 'f', value < 10.0 ? 1 : 0),
                           QString::fromLatin1(units[unit]));
}

QString DesktopFileActions::permissionsString(const QString &path)
{
    const QFile::Permissions permissions = QFileInfo(path).permissions();
    const auto has = [permissions](QFile::Permission permission) {
        return permissions.testFlag(permission);
    };

    QString text;
    text += has(QFile::ReadOwner) ? QLatin1Char('r') : QLatin1Char('-');
    text += has(QFile::WriteOwner) ? QLatin1Char('w') : QLatin1Char('-');
    text += has(QFile::ExeOwner) ? QLatin1Char('x') : QLatin1Char('-');
    text += has(QFile::ReadGroup) ? QLatin1Char('r') : QLatin1Char('-');
    text += has(QFile::WriteGroup) ? QLatin1Char('w') : QLatin1Char('-');
    text += has(QFile::ExeGroup) ? QLatin1Char('x') : QLatin1Char('-');
    text += has(QFile::ReadOther) ? QLatin1Char('r') : QLatin1Char('-');
    text += has(QFile::WriteOther) ? QLatin1Char('w') : QLatin1Char('-');
    text += has(QFile::ExeOther) ? QLatin1Char('x') : QLatin1Char('-');
    return text;
}

QVariantMap DesktopFileActions::propertiesForPath(const QString &path) const
{
    return buildProperties(path, trashFilesDir(), m_trashCount);
}

void DesktopFileActions::requestProperties(const QString &path,
                                            std::function<void(const QVariantMap &)> callback)
{
    const QString trashDir = trashFilesDir();
    const int count = m_trashCount;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this,
            [watcher, callback = std::move(callback)] {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        callback(result);
    });
    watcher->setFuture(QtConcurrent::run([path, trashDir, count] {
        return buildProperties(path, trashDir, count);
    }));
}

QVariantMap DesktopFileActions::buildProperties(const QString &path, const QString &trashDir,
                                                int trashCount)
{
    if (path == QLatin1String("trash")) {
        const QFileInfo files(trashDir);
        return {
            {QStringLiteral("name"), tr("Papelera")},
            {QStringLiteral("path"), QStringLiteral("trash:///")},
            {QStringLiteral("type"), tr("Papelera de reciclaje")},
            {QStringLiteral("items"), QString::number(trashCount)},
            {QStringLiteral("size"), formatSize(directorySize(trashDir))},
            {QStringLiteral("modified"),
             files.lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm"))},
            {QStringLiteral("permissions"), QStringLiteral("—")},
            {QStringLiteral("owner"), QStringLiteral("—")},
            {QStringLiteral("group"), QStringLiteral("—")},
            {QStringLiteral("mime"), QStringLiteral("inode/directory")},
            {QStringLiteral("icon"), QStringLiteral("user-trash")},
        };
    }

    QString target = path;
    if (target == QLatin1String("computer") || target.isEmpty()) {
        target = QStringLiteral("/");
    }

    const QFileInfo info(target);
    if (!info.exists() && !info.isSymLink()) {
        return {
            {QStringLiteral("name"), tr("Elemento no encontrado")},
            {QStringLiteral("path"), target},
        };
    }

    const QMimeDatabase database;
    const QMimeType mime = database.mimeTypeForFile(info);

    QString type;
    if (info.isSymLink()) {
        type = tr("Enlace simbólico");
    } else if (info.isDir()) {
        type = tr("Carpeta");
    } else if (!mime.comment().isEmpty()) {
        type = mime.comment();
    } else {
        type = tr("Archivo");
    }

    QString size;
    if (info.isDir() && !info.isSymLink()) {
        if (info.absoluteFilePath() == QLatin1String("/")
            || info.absoluteFilePath() == QDir::homePath()) {
            size = QStringLiteral("—");
        } else {
            size = formatSize(directorySize(info.absoluteFilePath()));
        }
    } else {
        size = formatSize(info.size());
    }

    QString owner = info.owner();
    QString group = info.group();
    if (owner.isEmpty()) {
        owner = QStringLiteral("—");
    }
    if (group.isEmpty()) {
        group = QStringLiteral("—");
    }

    QVariantMap result = {
        {QStringLiteral("name"), info.fileName().isEmpty() ? target : info.fileName()},
        {QStringLiteral("path"), info.absoluteFilePath()},
        {QStringLiteral("type"), type},
        {QStringLiteral("size"), size},
        {QStringLiteral("modified"),
         info.lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm"))},
        {QStringLiteral("permissions"), permissionsString(info.absoluteFilePath())},
        {QStringLiteral("owner"), owner},
        {QStringLiteral("group"), group},
        {QStringLiteral("mime"), mime.name()},
        {QStringLiteral("icon"), info.isDir() ? QStringLiteral("folder") : mime.iconName()},
    };
    if (info.isSymLink()) {
        result.insert(QStringLiteral("target"), info.symLinkTarget());
    }
    return result;
}

QVariantMap DesktopFileActions::trashProperties() const
{
    return buildProperties(QStringLiteral("trash"), trashFilesDir(), m_trashCount);
}

QString DesktopFileActions::toolPath(const QString &program)
{
    return QStandardPaths::findExecutable(program);
}

QVariantList DesktopFileActions::compressionFormats() const
{
    QVariantList formats;
    if (!toolPath(QStringLiteral("zip")).isEmpty()) {
        formats.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("zip")},
            {QStringLiteral("label"), QStringLiteral("ZIP (.zip)")},
        });
    }
    if (!toolPath(QStringLiteral("tar")).isEmpty()
        && !toolPath(QStringLiteral("gzip")).isEmpty()) {
        formats.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("tar.gz")},
            {QStringLiteral("label"), QStringLiteral("TAR.GZ (.tar.gz)")},
        });
    }
    if (!toolPath(QStringLiteral("tar")).isEmpty()
        && !toolPath(QStringLiteral("xz")).isEmpty()) {
        formats.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("tar.xz")},
            {QStringLiteral("label"), QStringLiteral("TAR.XZ (.tar.xz)")},
        });
    }
    if (!toolPath(QStringLiteral("7z")).isEmpty()
        || !toolPath(QStringLiteral("7za")).isEmpty()
        || !toolPath(QStringLiteral("7zr")).isEmpty()) {
        formats.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("7z")},
            {QStringLiteral("label"), QStringLiteral("7Z (.7z)")},
        });
    }
    return formats;
}

bool DesktopFileActions::hasCompressionTool() const
{
    return !compressionFormats().isEmpty();
}

bool DesktopFileActions::isArchiveFile(const QString &path) const
{
    static const QStringList suffixes = {
        QStringLiteral("zip"),    QStringLiteral("tar"),   QStringLiteral("tar.gz"),
        QStringLiteral("tgz"),    QStringLiteral("tar.xz"), QStringLiteral("txz"),
        QStringLiteral("tar.bz2"), QStringLiteral("tbz2"), QStringLiteral("7z"),
        QStringLiteral("rar"),
    };
    const QString name = QFileInfo(path).fileName().toLower();
    for (const QString &suffix : suffixes) {
        if (name.endsWith(QStringLiteral(".") + suffix)) {
            return true;
        }
    }
    return false;
}

bool DesktopFileActions::startOperation(QProcess *process, const QString &program,
                                        const QStringList &arguments,
                                        const QString &workingDirectory,
                                        const QString &successMessage)
{
    if (m_operation) {
        emit actionFailed(tr("Ya hay una operación de archivos en curso"));
        delete process;
        return false;
    }

    process->setProgram(program);
    process->setArguments(arguments);
    process->setWorkingDirectory(workingDirectory);
    process->setProcessEnvironment(Stellar::launchEnvironment());
    m_operation = process;

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart) {
                    return;
                }
                process->setProperty("stellarStartFailed", true);
                if (m_operation == process) {
                    m_operation = nullptr;
                }
                emit actionFailed(tr("No se pudo iniciar la herramienta de compresión"));
                process->deleteLater();
            });

    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process, successMessage](int exitCode, QProcess::ExitStatus status) {
                if (m_operation == process) {
                    m_operation = nullptr;
                }
                if (process->property("stellarStartFailed").toBool()) {
                    process->deleteLater();
                    return;
                }
                const QString error = trimmedError(process->readAllStandardError());
                if (status == QProcess::NormalExit && exitCode == 0) {
                    emit filesChanged();
                    emit actionFinished(successMessage);
                } else {
                    emit actionFailed(error.isEmpty()
                                          ? tr("La operación de archivos no terminó correctamente")
                                          : error);
                }
                process->deleteLater();
            });

    process->start();
    if (!process->waitForStarted(1500)) {
        // errorOccurred ya habrá liberado el proceso.
        return false;
    }
    return true;
}

bool DesktopFileActions::compressPaths(const QVariantList &paths, const QString &format,
                                       const QString &destinationDirectory)
{
    QStringList sources;
    for (const QVariant &value : paths) {
        const QString path = value.toString();
        if (QFileInfo::exists(path)) {
            sources.append(QFileInfo(path).absoluteFilePath());
        }
    }
    if (sources.isEmpty()) {
        emit actionFailed(tr("No hay archivos para comprimir"));
        return false;
    }

    const QString id = format.toLower();
    QString program;
    QStringList arguments;
    QString suffix;
    QStringList names;
    const QFileInfo first(sources.first());
    const QString workingDirectory = first.absolutePath();

    for (const QString &source : sources) {
        names.append(QDir(workingDirectory).relativeFilePath(source));
    }

    if (id == QLatin1String("zip")) {
        program = toolPath(QStringLiteral("zip"));
        suffix = QStringLiteral("zip");
        arguments << QStringLiteral("-r") << QStringLiteral("-q");
    } else if (id == QLatin1String("tar.gz")) {
        program = toolPath(QStringLiteral("tar"));
        suffix = QStringLiteral("tar.gz");
        arguments << QStringLiteral("-c") << QStringLiteral("-z") << QStringLiteral("-f");
    } else if (id == QLatin1String("tar.xz")) {
        program = toolPath(QStringLiteral("tar"));
        suffix = QStringLiteral("tar.xz");
        arguments << QStringLiteral("-c") << QStringLiteral("-J") << QStringLiteral("-f");
    } else if (id == QLatin1String("7z")) {
        program = toolPath(QStringLiteral("7z"));
        if (program.isEmpty()) {
            program = toolPath(QStringLiteral("7za"));
        }
        if (program.isEmpty()) {
            program = toolPath(QStringLiteral("7zr"));
        }
        suffix = QStringLiteral("7z");
        arguments << QStringLiteral("a") << QStringLiteral("-y") << QStringLiteral("-bd");
    } else {
        emit actionFailed(tr("Formato de compresión no compatible"));
        return false;
    }

    if (program.isEmpty()) {
        emit actionFailed(tr("No se encontró la herramienta para crear el archivo comprimido"));
        return false;
    }

    QString base;
    if (sources.size() == 1) {
        if (first.isDir()) {
            base = first.fileName();
        } else {
            base = first.completeBaseName();
            if (base.isEmpty() || isDotFileName(first.fileName())) {
                base = first.fileName();
            }
        }
    } else {
        base = tr("Archivo");
    }
    if (base.isEmpty()) {
        base = tr("Archivo");
    }

    const QString directory = destinationDirectory.isEmpty()
        ? workingDirectory
        : destinationDirectory;
    QDir().mkpath(directory);
    const QString archivePath = uniquePath(
        directory + QLatin1Char('/') + base + QLatin1Char('.') + suffix);

    arguments << archivePath;
    arguments << names;

    auto *process = new QProcess(this);
    return startOperation(process, program, arguments, workingDirectory,
                          tr("Archivo creado: %1").arg(QFileInfo(archivePath).fileName()));
}

bool DesktopFileActions::extractArchive(const QString &path,
                                        const QString &destinationDirectory,
                                        bool intoSubfolder)
{
    const QFileInfo archive(path);
    if (!archive.exists() || !isArchiveFile(path)) {
        emit actionFailed(tr("El archivo seleccionado no es un archivo comprimido"));
        return false;
    }

    QString directory = destinationDirectory.isEmpty()
        ? archive.absolutePath()
        : destinationDirectory;
    if (intoSubfolder) {
        QString base = archive.fileName();
        static const QStringList suffixes = {
            QStringLiteral(".tar.gz"), QStringLiteral(".tar.xz"),
            QStringLiteral(".tar.bz2"), QStringLiteral(".tgz"),
            QStringLiteral(".txz"),     QStringLiteral(".tbz2"),
            QStringLiteral(".zip"),     QStringLiteral(".7z"),
            QStringLiteral(".rar"),     QStringLiteral(".tar"),
        };
        for (const QString &suffix : suffixes) {
            if (base.endsWith(suffix, Qt::CaseInsensitive)) {
                base.chop(suffix.size());
                break;
            }
        }
        if (base.isEmpty()) {
            base = tr("Archivo extraído");
        }
        directory = uniquePath(directory + QLatin1Char('/') + base);
    }
    if (!QDir().mkpath(directory)) {
        emit actionFailed(tr("No se pudo crear la carpeta de destino"));
        return false;
    }

    const QString lower = archive.fileName().toLower();
    QString program;
    QStringList arguments;

    if (lower.endsWith(QLatin1String(".zip"))) {
        program = toolPath(QStringLiteral("unzip"));
        if (program.isEmpty()) {
            emit actionFailed(tr("No se encontró unzip para extraer el archivo"));
            return false;
        }
        arguments << QStringLiteral("-o") << archive.absoluteFilePath()
                  << QStringLiteral("-d") << directory;
    } else if (lower.endsWith(QLatin1String(".7z"))
               || lower.endsWith(QLatin1String(".rar"))) {
        program = toolPath(QStringLiteral("7z"));
        if (program.isEmpty()) {
            program = toolPath(QStringLiteral("7za"));
        }
        if (program.isEmpty()) {
            emit actionFailed(tr("No se encontró 7z para extraer el archivo"));
            return false;
        }
        arguments << QStringLiteral("x") << QStringLiteral("-y")
                  << QStringLiteral("-bd")
                  << QStringLiteral("-o") + directory
                  << archive.absoluteFilePath();
    } else {
        program = toolPath(QStringLiteral("tar"));
        if (program.isEmpty()) {
            emit actionFailed(tr("No se encontró tar para extraer el archivo"));
            return false;
        }
        arguments << QStringLiteral("-x") << QStringLiteral("-f")
                  << archive.absoluteFilePath() << QStringLiteral("-C") << directory;
    }

    auto *process = new QProcess(this);
    return startOperation(process, program, arguments, archive.absolutePath(),
                          tr("Contenido extraído en %1")
                              .arg(QDir(directory).dirName()));
}
