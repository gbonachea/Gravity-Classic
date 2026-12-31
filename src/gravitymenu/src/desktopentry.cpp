#include "desktopentry.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QTextStream>

namespace {

QString unescapeValue(const QString &value)
{
    QString out;
    out.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (c == QLatin1Char('\\') && i + 1 < value.size()) {
            const QChar n = value.at(++i);
            switch (n.unicode()) {
            case 's': out.append(QLatin1Char(' ')); break;
            case 'n': out.append(QLatin1Char('\n')); break;
            case 't': out.append(QLatin1Char('\t')); break;
            case 'r': out.append(QLatin1Char('\r')); break;
            case '\\': out.append(QLatin1Char('\\')); break;
            default:
                out.append(QLatin1Char('\\'));
                out.append(n);
                break;
            }
        } else {
            out.append(c);
        }
    }
    return out;
}

QString localizedValue(const QHash<QString, QString> &values, const QString &key)
{
    const QStringList uiLanguages = QLocale().uiLanguages();
    for (const QString &language : uiLanguages) {
        QString tag = language;
        tag.replace(QLatin1Char('-'), QLatin1Char('_'));
        const QStringList candidates = {tag, tag.section(QLatin1Char('_'), 0, 0)};
        for (const QString &candidate : candidates) {
            const auto it = values.constFind(key + QLatin1Char('[') + candidate + QLatin1Char(']'));
            if (it != values.constEnd() && !it.value().trimmed().isEmpty())
                return it.value();
        }
    }
    return values.value(key);
}

bool parseBool(const QHash<QString, QString> &values, const QString &key)
{
    const QString value = values.value(key).trimmed();
    return value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0
        || value == QLatin1String("1");
}

} // namespace

QString desktopEntryUnescape(const QString &value)
{
    return unescapeValue(value);
}

QStringList parseDesktopList(const QString &value)
{
    QStringList result;
    const QStringList parts = value.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString item = part.trimmed();
        if (!item.isEmpty() && !result.contains(item))
            result.append(item);
    }
    return result;
}

MenuDesktopEntry parseDesktopEntry(const QString &path, const QString &id)
{
    MenuDesktopEntry entry;
    entry.id = id;
    entry.path = path;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return entry;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    QHash<QString, QString> values;
    bool inDesktopEntry = false;
    bool sawDesktopEntry = false;

    while (!stream.atEnd()) {
        QString line = stream.readLine();
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            const QString section = trimmed.mid(1, trimmed.size() - 2);
            inDesktopEntry = (section == QLatin1String("Desktop Entry"));
            if (inDesktopEntry)
                sawDesktopEntry = true;
            continue;
        }
        if (!inDesktopEntry)
            continue;
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        const QString value = unescapeValue(line.mid(equals + 1).trimmed());
        if (!key.isEmpty())
            values.insert(key, value);
    }

    if (!sawDesktopEntry)
        return entry;

    entry.name = localizedValue(values, QStringLiteral("Name")).trimmed();
    entry.genericName = localizedValue(values, QStringLiteral("GenericName")).trimmed();
    entry.comment = localizedValue(values, QStringLiteral("Comment")).trimmed();
    entry.icon = values.value(QStringLiteral("Icon")).trimmed();
    entry.exec = values.value(QStringLiteral("Exec")).trimmed();
    entry.tryExec = values.value(QStringLiteral("TryExec")).trimmed();
    entry.workingDir = values.value(QStringLiteral("Path")).trimmed();
    entry.categories = parseDesktopList(values.value(QStringLiteral("Categories")));
    entry.keywords = parseDesktopList(localizedValue(values, QStringLiteral("Keywords")));
    entry.mimeTypes = parseDesktopList(values.value(QStringLiteral("MimeType")));
    entry.onlyShowIn = parseDesktopList(values.value(QStringLiteral("OnlyShowIn")));
    entry.notShowIn = parseDesktopList(values.value(QStringLiteral("NotShowIn")));
    entry.terminal = parseBool(values, QStringLiteral("Terminal"));
    entry.noDisplay = parseBool(values, QStringLiteral("NoDisplay"));
    entry.hidden = parseBool(values, QStringLiteral("Hidden"));
    entry.dbusActivatable = parseBool(values, QStringLiteral("DBusActivatable"));
    entry.startupWMClass = values.value(QStringLiteral("StartupWMClass")).trimmed();

    const QString type = values.value(QStringLiteral("Type"), QStringLiteral("Application"));
    if (type != QLatin1String("Application"))
        entry.exec.clear();

    if (entry.name.isEmpty() && !entry.path.isEmpty())
        entry.name = QFileInfo(entry.path).completeBaseName();

    return entry;
}
