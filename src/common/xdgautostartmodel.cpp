#include "xdgautostartmodel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

struct DesktopData {
    bool hasGroup = false;
    QString name;
    QString exec;
    QString tryExec;
    QStringList onlyShowIn;
    QStringList notShowIn;
    bool hidden = false;
};

struct ScannedFile {
    QString id;
    QString path;
    DesktopData data;
};

QByteArray readAllBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

DesktopData parseDesktopFile(const QString &path)
{
    DesktopData data;
    const QByteArray content = readAllBytes(path);
    bool inEntryGroup = false;

    for (const QByteArray &rawLine : content.split('\n')) {
        const QByteArray line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[') && line.endsWith(']')) {
            inEntryGroup = line == "[Desktop Entry]";
            data.hasGroup = data.hasGroup || inEntryGroup;
            continue;
        }
        if (!inEntryGroup) {
            continue;
        }
        const int separator = line.indexOf('=');
        if (separator <= 0) {
            continue;
        }
        const QString key = QString::fromUtf8(line.left(separator)).trimmed();
        const QString value = QString::fromUtf8(line.mid(separator + 1)).trimmed();

        if (key == QStringLiteral("Name")) {
            if (data.name.isEmpty()) {
                data.name = value;
            }
        } else if (key == QStringLiteral("Exec")) {
            if (data.exec.isEmpty()) {
                data.exec = value;
            }
        } else if (key == QStringLiteral("TryExec")) {
            data.tryExec = value;
        } else if (key == QStringLiteral("OnlyShowIn")) {
            data.onlyShowIn = value.split(';', Qt::SkipEmptyParts);
        } else if (key == QStringLiteral("NotShowIn")) {
            data.notShowIn = value.split(';', Qt::SkipEmptyParts);
        } else if (key == QStringLiteral("Hidden")) {
            data.hidden = value.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
        }
    }
    return data;
}

QStringList scanDirectory(const QString &baseDir)
{
    const QString path = QDir(baseDir).filePath(QStringLiteral("autostart"));
    QDir dir(path);
    if (!dir.exists()) {
        return {};
    }

    QStringList ids;
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.desktop")},
                                                  QDir::Files, QDir::Name);
    for (const QFileInfo &file : files) {
        ids.append(file.fileName());
    }
    return ids;
}

QStringList activeDesktops()
{
    QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP")
                               .split(':', Qt::SkipEmptyParts);
    if (desktops.isEmpty()) {
        // When no desktop is advertised, treat our own desktop names as active.
        desktops = {QStringLiteral("Stellar-Gravity"), QStringLiteral("Gravity-Classic")};
    }
    return desktops;
}

bool matchesDesktop(const QStringList &declared, const QStringList &active)
{
    for (const QString &candidate : declared) {
        for (const QString &desktop : active) {
            if (candidate.compare(desktop, Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
    }
    return false;
}

bool tryExecAvailable(const QString &tryExec)
{
    if (tryExec.isEmpty()) {
        return true;
    }
    const QFileInfo info(tryExec);
    if (info.isAbsolute()) {
        return info.exists() && info.isExecutable();
    }
    return !QStandardPaths::findExecutable(tryExec).isEmpty();
}

bool isApplicable(const DesktopData &data)
{
    const QStringList desktops = activeDesktops();
    if (!data.onlyShowIn.isEmpty() && !matchesDesktop(data.onlyShowIn, desktops)) {
        return false;
    }
    if (matchesDesktop(data.notShowIn, desktops)) {
        return false;
    }
    return tryExecAvailable(data.tryExec);
}

QByteArray desktopWithHidden(const QByteArray &content, bool hidden)
{
    const QByteArray hiddenLine = hidden ? "Hidden=true" : "Hidden=false";
    QByteArrayList lines = content.isEmpty() ? QByteArrayList{QByteArray("[Desktop Entry]")}
                                             : content.split('\n');

    bool inEntryGroup = false;
    bool replaced = false;
    qsizetype groupIndex = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        if (line.startsWith('[') && line.endsWith(']')) {
            inEntryGroup = line == "[Desktop Entry]";
            if (inEntryGroup) {
                groupIndex = i;
            }
            continue;
        }
        if (inEntryGroup && line.startsWith("Hidden=")) {
            lines[i] = hiddenLine;
            replaced = true;
        }
    }
    if (!replaced) {
        if (groupIndex >= 0) {
            lines.insert(groupIndex + 1, hiddenLine);
        } else {
            lines.prepend("[Desktop Entry]");
            lines.insert(1, hiddenLine);
        }
    }
    return lines.join('\n');
}

bool writeDesktopFile(const QString &path, const QByteArray &content)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (file.write(content) != static_cast<qint64>(content.size())) {
        return false;
    }
    if (!file.commit()) {
        return false;
    }
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup
                                     | QFile::ReadOther);
    return true;
}

bool validId(const QString &id)
{
    return !id.isEmpty() && !id.contains('/') && !id.contains('\\') && !id.contains(QStringLiteral(".."));
}

} // namespace

XdgAutostartModel::XdgAutostartModel(QObject *parent)
    : QObject(parent)
{
    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (configHome.isEmpty()) {
        configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    }
    if (configHome.isEmpty()) {
        configHome = QDir::home().filePath(QStringLiteral(".config"));
    }
    m_configHome = configHome;

    const QString configDirs = qEnvironmentVariable("XDG_CONFIG_DIRS");
    m_configDirs = configDirs.isEmpty()
                       ? QStringList{QStringLiteral("/etc/xdg")}
                       : configDirs.split(':', Qt::SkipEmptyParts);
}

QString XdgAutostartModel::userAutostartDir() const
{
    return QDir(m_configHome).filePath(QStringLiteral("autostart"));
}

bool XdgAutostartModel::isInsideConfigHome(const QString &path) const
{
    if (m_configHome.isEmpty()) {
        return false;
    }
    const QString home = QDir::cleanPath(m_configHome);
    const QString prefix = home.endsWith('/') ? home : home + '/';
    const QString cleanPath = QDir::cleanPath(path);
    return cleanPath.startsWith(prefix) && cleanPath != home;
}

void XdgAutostartModel::emitError(const QString &message)
{
    emit errorOccurred(message);
}

void XdgAutostartModel::refresh()
{
    QHash<QString, XdgAutostartEntry> byId;
    QStringList order;

    const auto ingest = [&](const QString &baseDir, bool userOwned) {
        for (const QString &id : scanDirectory(baseDir)) {
            const QString path = QDir(baseDir).filePath(QStringLiteral("autostart/") + id);
            const DesktopData data = parseDesktopFile(path);
            if (!data.hasGroup || !isApplicable(data)) {
                continue;
            }

            auto it = byId.find(id);
            if (it == byId.end()) {
                XdgAutostartEntry entry;
                entry.id = id;
                entry.path = path;
                entry.name = data.name;
                entry.exec = data.exec;
                entry.userOwned = userOwned;
                entry.userOverride = userOwned;
                entry.hidden = data.hidden;
                entry.enabled = !data.hidden;
                byId.insert(id, entry);
                order.append(id);
            } else if (userOwned) {
                // User file wins over system definitions; Hidden=true disables it.
                XdgAutostartEntry &entry = it.value();
                entry.path = path;
                entry.userOwned = true;
                entry.userOverride = true;
                if (!data.name.isEmpty()) {
                    entry.name = data.name;
                }
                if (!data.exec.isEmpty()) {
                    entry.exec = data.exec;
                }
                entry.hidden = data.hidden;
                entry.enabled = !data.hidden;
            }
        }
    };

    // Earlier XDG_CONFIG_DIRS entries have priority; the user directory wins.
    for (const QString &dir : m_configDirs) {
        ingest(dir, false);
    }
    ingest(m_configHome, true);

    QList<XdgAutostartEntry> result;
    result.reserve(order.size());
    for (const QString &id : order) {
        result.append(byId.value(id));
    }
    std::sort(result.begin(), result.end(), [](const XdgAutostartEntry &a, const XdgAutostartEntry &b) {
        return a.id < b.id;
    });

    m_entries = result;
    emit changed();
}

QList<XdgAutostartEntry> XdgAutostartModel::entries() const
{
    return m_entries;
}

bool XdgAutostartModel::setEnabled(const QString &id, bool enabled)
{
    if (!validId(id)) {
        emitError(QStringLiteral("Identificador de entrada no válido"));
        return false;
    }

    const XdgAutostartEntry *entry = nullptr;
    for (const XdgAutostartEntry &candidate : m_entries) {
        if (candidate.id == id) {
            entry = &candidate;
            break;
        }
    }
    if (entry == nullptr) {
        emitError(QStringLiteral("Entrada de inicio no encontrada: ") + id);
        return false;
    }

    if (!QDir().mkpath(userAutostartDir())) {
        emitError(QStringLiteral("No se pudo crear el directorio de inicio del usuario"));
        return false;
    }
    const QString target = QDir(userAutostartDir()).filePath(id);
    if (!isInsideConfigHome(target)) {
        emitError(QStringLiteral("Ruta de escritura fuera de la configuración del usuario"));
        return false;
    }

    bool hasSystemBase = false;
    for (const QString &dir : m_configDirs) {
        if (QFile::exists(QDir(dir).filePath(QStringLiteral("autostart/") + id))) {
            hasSystemBase = true;
            break;
        }
    }

    if (enabled && hasSystemBase && entry->userOverride) {
        // Removing the override restores the installed defaults.
        if (!QFile::remove(target)) {
            emitError(QStringLiteral("No se pudo eliminar la anulación del usuario"));
            return false;
        }
        refresh();
        return true;
    }
    if (enabled && !hasSystemBase && !entry->userOwned) {
        // Nothing to write: the installed entry is already enabled.
        refresh();
        return true;
    }

    QByteArray content = readAllBytes(entry->path);
    if (!enabled && content.isEmpty()) {
        content = "[Desktop Entry]\n";
    }
    if (!writeDesktopFile(target, desktopWithHidden(content, !enabled))) {
        emitError(QStringLiteral("No se pudo guardar la entrada de inicio"));
        return false;
    }

    refresh();
    return true;
}

bool XdgAutostartModel::addApplication(const QString &desktopFile)
{
    const QFileInfo source(desktopFile);
    if (!source.exists() || !source.isFile()
        || !source.fileName().endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
        emitError(QStringLiteral("El archivo .desktop indicado no existe"));
        return false;
    }
    if (!QDir().mkpath(userAutostartDir())) {
        emitError(QStringLiteral("No se pudo crear el directorio de inicio del usuario"));
        return false;
    }

    QString fileName = source.fileName();
    const QString stem = source.completeBaseName();
    for (int suffix = 2; QFile::exists(QDir(userAutostartDir()).filePath(fileName)); ++suffix) {
        fileName = QStringLiteral("%1-%2.desktop").arg(stem).arg(suffix);
    }

    const QString target = QDir(userAutostartDir()).filePath(fileName);
    if (!isInsideConfigHome(target) || !QFile::copy(source.absoluteFilePath(), target)) {
        emitError(QStringLiteral("No se pudo copiar la aplicación al inicio del usuario"));
        return false;
    }
    QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup
                                     | QFile::ReadOther);

    refresh();
    return true;
}

bool XdgAutostartModel::removeUserEntry(const QString &id)
{
    if (!validId(id)) {
        emitError(QStringLiteral("Identificador de entrada no válido"));
        return false;
    }

    const XdgAutostartEntry *entry = nullptr;
    for (const XdgAutostartEntry &candidate : m_entries) {
        if (candidate.id == id) {
            entry = &candidate;
            break;
        }
    }
    if (entry == nullptr || !entry->userOwned) {
        emitError(QStringLiteral("La entrada no pertenece al usuario: ") + id);
        return false;
    }

    const QString target = QDir(userAutostartDir()).filePath(id);
    if (!isInsideConfigHome(target) || !QFile::exists(target) || !QFile::remove(target)) {
        emitError(QStringLiteral("No se pudo eliminar la entrada del usuario"));
        return false;
    }

    refresh();
    return true;
}

QStringList XdgAutostartModel::searchPaths() const
{
    QStringList paths;
    paths.append(userAutostartDir());
    for (const QString &dir : m_configDirs) {
        if (!dir.isEmpty()) {
            paths.append(QDir(dir).filePath(QStringLiteral("autostart")));
        }
    }
    paths.removeDuplicates();
    return paths;
}

void XdgAutostartModel::setConfigDirs(const QStringList &dirs)
{
    m_configDirs = dirs;
    refresh();
}

void XdgAutostartModel::setConfigHome(const QString &home)
{
    m_configHome = home;
    refresh();
}
