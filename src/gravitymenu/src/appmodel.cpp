#include "appmodel.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace {

QString quoteExecArgument(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    escaped.replace(QLatin1Char('"'), QLatin1String("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString executableBasename(const QString &command)
{
    const QStringList parts = command.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};
    const QString program = parts.first();
    return QFileInfo(program).fileName();
}

struct TerminalCommand {
    QString program;
    QStringList prefix;
    bool appendWithDashDash = false;
};

TerminalCommand findTerminal()
{
    const QStringList candidates = {
        QStringLiteral("x-terminal-emulator"),
        QStringLiteral("kgx"),
        QStringLiteral("gnome-terminal"),
        QStringLiteral("konsole"),
        QStringLiteral("xfce4-terminal"),
        QStringLiteral("mate-terminal"),
        QStringLiteral("lxterminal"),
        QStringLiteral("qterminal"),
        QStringLiteral("alacritty"),
        QStringLiteral("kitty"),
        QStringLiteral("foot"),
        QStringLiteral("wezterm"),
        QStringLiteral("terminator"),
        QStringLiteral("tilix"),
        QStringLiteral("xterm")
    };
    for (const QString &candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(candidate);
        if (path.isEmpty())
            continue;
        TerminalCommand result;
        result.program = path;
        if (candidate == QLatin1String("gnome-terminal") || candidate == QLatin1String("kgx")) {
            result.prefix << QStringLiteral("--");
        } else if (candidate == QLatin1String("kitty") || candidate == QLatin1String("foot")) {
            // These terminals accept the command directly.
        } else if (candidate == QLatin1String("wezterm")) {
            result.prefix << QStringLiteral("start") << QStringLiteral("--");
        } else if (candidate == QLatin1String("xfce4-terminal") || candidate == QLatin1String("mate-terminal")) {
            result.prefix << QStringLiteral("-x");
        } else {
            result.prefix << QStringLiteral("-e");
        }
        return result;
    }
    return {};
}

} // namespace

AppModel::AppModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_currentDesktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    if (m_currentDesktop.isEmpty())
        m_currentDesktop = qEnvironmentVariable("DESKTOP_SESSION");

    m_categoryOrder = {
        QStringLiteral("Internet"),
        QStringLiteral("Multimedia"),
        QStringLiteral("Oficina"),
        QStringLiteral("Gráficos"),
        QStringLiteral("Desarrollo"),
        QStringLiteral("Juegos"),
        QStringLiteral("Sistema"),
        QStringLiteral("Utilidades"),
        QStringLiteral("Educación"),
        QStringLiteral("Ciencia"),
        QStringLiteral("Otros")
    };

    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(600);
    connect(&m_rescanTimer, &QTimer::timeout, this, &AppModel::rescan);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &AppModel::scheduleRescan);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &AppModel::scheduleRescan);

    rescan();
}

QStringList AppModel::applicationDirectories()
{
    QStringList dirs;
    QString dataHome = qEnvironmentVariable("XDG_DATA_HOME");
    if (dataHome.isEmpty())
        dataHome = QDir::homePath() + QStringLiteral("/.local/share");
    dirs << dataHome + QStringLiteral("/applications");

    QString dataDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    if (dataDirs.isEmpty())
        dataDirs = QStringLiteral("/usr/local/share:/usr/share");
    for (const QString &dir : dataDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts))
        dirs << dir + QStringLiteral("/applications");

    dirs << QStringLiteral("/var/lib/flatpak/exports/share/applications")
         << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications")
         << QStringLiteral("/var/lib/snapd/desktop/applications");

    QStringList existing;
    for (const QString &dir : dirs) {
        const QFileInfo info(dir);
        if (info.exists() && info.isDir() && !existing.contains(dir))
            existing.append(dir);
    }
    return existing;
}

bool AppModel::entryIsVisible(const MenuDesktopEntry &entry, const QString &currentDesktop)
{
    if (entry.noDisplay || entry.hidden || entry.exec.isEmpty() || entry.name.isEmpty())
        return false;

    const QStringList desktops = currentDesktop.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    const auto matches = [&](const QString &value) {
        for (const QString &desktop : desktops) {
            if (desktop.compare(value, Qt::CaseInsensitive) == 0)
                return true;
        }
        return false;
    };

    if (!entry.onlyShowIn.isEmpty()) {
        bool found = false;
        for (const QString &value : entry.onlyShowIn) {
            if (matches(value)) {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    if (!entry.notShowIn.isEmpty()) {
        for (const QString &value : entry.notShowIn) {
            if (matches(value))
                return false;
        }
    }
    if (!entry.tryExec.isEmpty()) {
        const QFileInfo info(entry.tryExec);
        if (!info.isExecutable() && QStandardPaths::findExecutable(entry.tryExec).isEmpty())
            return false;
    }
    return true;
}

QString AppModel::displayCategory(const MenuDesktopEntry &entry)
{
    static const QHash<QString, QString> mapping = {
        {QStringLiteral("Network"), QStringLiteral("Internet")},
        {QStringLiteral("WebBrowser"), QStringLiteral("Internet")},
        {QStringLiteral("Email"), QStringLiteral("Internet")},
        {QStringLiteral("InstantMessaging"), QStringLiteral("Internet")},
        {QStringLiteral("Chat"), QStringLiteral("Internet")},
        {QStringLiteral("AudioVideo"), QStringLiteral("Multimedia")},
        {QStringLiteral("Audio"), QStringLiteral("Multimedia")},
        {QStringLiteral("Video"), QStringLiteral("Multimedia")},
        {QStringLiteral("Player"), QStringLiteral("Multimedia")},
        {QStringLiteral("Office"), QStringLiteral("Oficina")},
        {QStringLiteral("Graphics"), QStringLiteral("Gráficos")},
        {QStringLiteral("Development"), QStringLiteral("Desarrollo")},
        {QStringLiteral("Game"), QStringLiteral("Juegos")},
        {QStringLiteral("Settings"), QStringLiteral("Sistema")},
        {QStringLiteral("System"), QStringLiteral("Sistema")},
        {QStringLiteral("Utility"), QStringLiteral("Utilidades")},
        {QStringLiteral("Education"), QStringLiteral("Educación")},
        {QStringLiteral("Science"), QStringLiteral("Ciencia")}
    };

    for (const QString &category : entry.categories) {
        const auto it = mapping.constFind(category);
        if (it != mapping.constEnd())
            return it.value();
    }
    return QStringLiteral("Otros");
}

QString AppModel::categoryForEntry(const MenuDesktopEntry &entry) const
{
    return displayCategory(entry);
}

void AppModel::installEntries(QVector<MenuDesktopEntry> entries)
{
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::sort(entries.begin(), entries.end(), [&](const MenuDesktopEntry &a, const MenuDesktopEntry &b) {
        const int result = collator.compare(a.name, b.name);
        if (result != 0)
            return result < 0;
        return a.id < b.id;
    });

    beginResetModel();
    m_entries = std::move(entries);
    m_indexById.clear();
    for (int i = 0; i < m_entries.size(); ++i)
        m_indexById.insert(m_entries.at(i).id, i);
    ++m_revision;
    endResetModel();
    emit appsChanged();
}

void AppModel::rescan()
{
    QVector<MenuDesktopEntry> entries;
    QSet<QString> seenIds;

    for (const QString &directory : applicationDirectories()) {
        QDirIterator iterator(directory, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString path = iterator.next();
            QString id = QDir(directory).relativeFilePath(path);
            id.replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seenIds.contains(id))
                continue;
            seenIds.insert(id);

            MenuDesktopEntry entry = parseDesktopEntry(path, id);
            if (!entryIsVisible(entry, m_currentDesktop))
                continue;
            entries.append(entry);
        }
    }

    installEntries(std::move(entries));
    rebuildWatcher();
}

void AppModel::rebuildWatcher()
{
    const QStringList oldPaths = m_watcher.files() + m_watcher.directories();
    if (!oldPaths.isEmpty())
        m_watcher.removePaths(oldPaths);

    QStringList paths = applicationDirectories();
    for (const MenuDesktopEntry &entry : m_entries)
        paths << entry.path;
    paths.removeDuplicates();

    for (const QString &path : paths) {
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);
    }
}

void AppModel::scheduleRescan()
{
    m_rescanTimer.start();
}

int AppModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QVariant AppModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};
    const MenuDesktopEntry &entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return entry.name;
    case GenericNameRole: return entry.genericName;
    case CommentRole: return entry.comment;
    case IconRole: return entry.icon;
    case DesktopIdRole: return entry.id;
    case CategoryRole: return categoryForEntry(entry);
    case CategoriesRole: return entry.categories;
    case KeywordsRole: return entry.keywords;
    case ExecRole: return entry.exec;
    case TerminalRole: return entry.terminal;
    case PathRole: return entry.path;
    default: return {};
    }
}

QHash<int, QByteArray> AppModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {GenericNameRole, "genericName"},
        {CommentRole, "comment"},
        {IconRole, "icon"},
        {DesktopIdRole, "desktopId"},
        {CategoryRole, "category"},
        {CategoriesRole, "categories"},
        {KeywordsRole, "keywords"},
        {ExecRole, "exec"},
        {TerminalRole, "terminal"},
        {PathRole, "path"}
    };
}

QVariantMap AppModel::entryToMap(const MenuDesktopEntry &entry)
{
    return {
        {QStringLiteral("name"), entry.name},
        {QStringLiteral("genericName"), entry.genericName},
        {QStringLiteral("comment"), entry.comment},
        {QStringLiteral("icon"), entry.icon},
        {QStringLiteral("desktopId"), entry.id},
        {QStringLiteral("category"), displayCategory(entry)},
        {QStringLiteral("exec"), entry.exec},
        {QStringLiteral("terminal"), entry.terminal},
        {QStringLiteral("path"), entry.path}
    };
}

QVariantList AppModel::appsByCategory(const QString &category) const
{
    QVariantList result;
    for (const MenuDesktopEntry &entry : m_entries) {
        if (category.isEmpty() || category == QLatin1String("Todas")
            || categoryForEntry(entry) == category) {
            result.append(entryToMap(entry));
        }
    }
    return result;
}

QVariantList AppModel::appsWithCategory(const QString &category) const
{
    QVariantList result;
    for (const MenuDesktopEntry &entry : m_entries) {
        if (entry.categories.contains(category, Qt::CaseInsensitive))
            result.append(entryToMap(entry));
    }
    return result;
}

QVariantList AppModel::search(const QString &query, int limit) const
{
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return {};

    struct Scored {
        int score;
        const MenuDesktopEntry *entry;
    };
    QVector<Scored> matches;
    const QString lowerNeedle = needle.toCaseFolded();

    for (const MenuDesktopEntry &entry : m_entries) {
        const QString name = entry.name.toCaseFolded();
        int score = 0;
        if (name == lowerNeedle)
            score = 1000;
        else if (name.startsWith(lowerNeedle))
            score = 900;
        else if (name.contains(lowerNeedle))
            score = 800;
        else if (entry.genericName.toCaseFolded().contains(lowerNeedle))
            score = 500;
        else if (entry.comment.toCaseFolded().contains(lowerNeedle))
            score = 300;
        else if (entry.id.toCaseFolded().contains(lowerNeedle))
            score = 200;
        else {
            for (const QString &keyword : entry.keywords) {
                if (keyword.toCaseFolded().contains(lowerNeedle)) {
                    score = 400;
                    break;
                }
            }
        }
        if (score > 0)
            matches.append({score, &entry});
    }

    std::sort(matches.begin(), matches.end(), [](const Scored &a, const Scored &b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.entry->name.localeAwareCompare(b.entry->name) < 0;
    });

    QVariantList result;
    const int max = qMax(1, limit);
    for (int i = 0; i < matches.size() && i < max; ++i)
        result.append(entryToMap(*matches.at(i).entry));
    return result;
}

QVariantList AppModel::categories() const
{
    QVariantList result;
    for (const QString &category : m_categoryOrder) {
        int count = 0;
        for (const MenuDesktopEntry &entry : m_entries) {
            if (categoryForEntry(entry) == category)
                ++count;
        }
        if (count > 0) {
            result.append(QVariantMap{
                {QStringLiteral("name"), category},
                {QStringLiteral("label"), category},
                {QStringLiteral("count"), count},
                {QStringLiteral("icon"), QStringLiteral("folder")}
            });
        }
    }
    return result;
}

QVariantMap AppModel::entryInfo(const QString &desktopId) const
{
    const MenuDesktopEntry *found = entry(desktopId);
    return found ? entryToMap(*found) : QVariantMap{};
}

bool AppModel::hasDesktop(const QString &desktopId) const
{
    return m_indexById.contains(desktopId);
}

QString AppModel::desktopIdForExecutable(const QString &executable) const
{
    const QString wanted = QFileInfo(executable).fileName().toCaseFolded();
    if (wanted.isEmpty())
        return {};

    for (const MenuDesktopEntry &entry : m_entries) {
        if (executableBasename(entry.exec).toCaseFolded() == wanted)
            return entry.id;
    }
    for (const MenuDesktopEntry &entry : m_entries) {
        if (entry.id.toCaseFolded().contains(wanted))
            return entry.id;
    }
    return {};
}

QStringList AppModel::desktopIds() const
{
    QStringList ids;
    ids.reserve(m_entries.size());
    for (const MenuDesktopEntry &entry : m_entries)
        ids.append(entry.id);
    return ids;
}

const MenuDesktopEntry *AppModel::entry(const QString &desktopId) const
{
    const auto it = m_indexById.constFind(desktopId);
    if (it == m_indexById.constEnd())
        return nullptr;
    return &m_entries.at(it.value());
}

QStringList AppModel::splitExec(const QString &command)
{
    QStringList arguments;
    QString current;
    bool inQuotes = false;
    bool tokenStarted = false;
    bool escaped = false;

    for (qsizetype i = 0; i < command.size(); ++i) {
        const QChar c = command.at(i);
        if (escaped) {
            current.append(c);
            tokenStarted = true;
            escaped = false;
            continue;
        }
        if (c == QLatin1Char('\\') && inQuotes) {
            escaped = true;
            continue;
        }
        if (c == QLatin1Char('"')) {
            inQuotes = !inQuotes;
            tokenStarted = true;
            continue;
        }
        if (c.isSpace() && !inQuotes) {
            if (tokenStarted) {
                arguments.append(current);
                current.clear();
                tokenStarted = false;
            }
            continue;
        }
        current.append(c);
        tokenStarted = true;
    }
    if (escaped)
        current.append(QLatin1Char('\\'));
    if (tokenStarted)
        arguments.append(current);
    return arguments;
}

QStringList AppModel::expandExec(const MenuDesktopEntry &entry, const QStringList &urls)
{
    const QString command = entry.exec;
    QString expanded;
    expanded.reserve(command.size() + 64);
    bool usedUrlPlaceholder = false;

    for (qsizetype i = 0; i < command.size(); ++i) {
        const QChar c = command.at(i);
        if (c != QLatin1Char('%') || i + 1 >= command.size()) {
            expanded.append(c);
            continue;
        }
        const QChar code = command.at(++i);
        switch (code.unicode()) {
        case '%':
            expanded.append(QLatin1Char('%'));
            break;
        case 'f':
        case 'F':
        case 'u':
        case 'U':
            usedUrlPlaceholder = true;
            for (const QString &url : urls) {
                expanded.append(QLatin1Char(' '));
                expanded.append(quoteExecArgument(url));
            }
            break;
        case 'i':
            if (!entry.icon.isEmpty()) {
                expanded.append(QLatin1String(" --icon "));
                expanded.append(quoteExecArgument(entry.icon));
            }
            break;
        case 'c':
            expanded.append(QLatin1Char(' '));
            expanded.append(quoteExecArgument(entry.name));
            break;
        case 'k':
            expanded.append(QLatin1Char(' '));
            expanded.append(quoteExecArgument(entry.path));
            break;
        default:
            // Deprecated field codes are dropped.
            break;
        }
    }

    if (!usedUrlPlaceholder) {
        for (const QString &url : urls) {
            expanded.append(QLatin1Char(' '));
            expanded.append(quoteExecArgument(url));
        }
    }
    return splitExec(expanded);
}

void AppModel::launchWithArgs(const QString &desktopId, const QStringList &arguments)
{
    const MenuDesktopEntry *found = entry(desktopId);
    if (!found) {
        emit launchFailed(tr("No se encontró la aplicación «%1».").arg(desktopId));
        return;
    }

    QStringList command = expandExec(*found, arguments);
    if (command.isEmpty()) {
        emit launchFailed(tr("La aplicación «%1» no tiene un comando válido.").arg(found->name));
        return;
    }

    QString program = command.takeFirst();
    QString resolvedProgram = program;
    if (!program.contains(QLatin1Char('/'))) {
        resolvedProgram = QStandardPaths::findExecutable(program);
        if (resolvedProgram.isEmpty()) {
            emit launchFailed(tr("No se encontró el ejecutable «%1» de «%2».").arg(program, found->name));
            return;
        }
    } else if (!QFileInfo(program).isExecutable()) {
        emit launchFailed(tr("El ejecutable «%1» no es accesible.").arg(program));
        return;
    }

    QString workingDirectory = found->workingDir;
    if (workingDirectory.isEmpty() || !QFileInfo(workingDirectory).isDir())
        workingDirectory = QDir::homePath();

    bool started = false;
    if (found->terminal) {
        const TerminalCommand terminal = findTerminal();
        if (!terminal.program.isEmpty()) {
            QStringList terminalArgs = terminal.prefix;
            terminalArgs << resolvedProgram << command;
            started = QProcess::startDetached(terminal.program, terminalArgs, workingDirectory);
        }
        if (!started) {
            emit launchFailed(tr("«%1» necesita una terminal, pero no se encontró ninguna terminal compatible.").arg(found->name));
            return;
        }
    } else {
        started = QProcess::startDetached(resolvedProgram, command, workingDirectory);
    }

    if (!started) {
        emit launchFailed(tr("No se pudo iniciar «%1».").arg(found->name));
        return;
    }
    emit appLaunched(found->id);
}

void AppModel::launch(const QString &desktopId)
{
    launchWithArgs(desktopId, {});
}
