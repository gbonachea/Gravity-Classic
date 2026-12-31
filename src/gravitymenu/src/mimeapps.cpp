#include "mimeapps.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

MimeApps::MimeApps()
{
    reload();
}

void MimeApps::reload()
{
    m_defaults.clear();
    m_added.clear();
    m_removed.clear();

    QStringList files;
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (!configHome.isEmpty())
        files << configHome + QStringLiteral("/mimeapps.list");

    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!dataHome.isEmpty())
        files << dataHome + QStringLiteral("/applications/mimeapps.list");

    const QString genericConfig = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (!genericConfig.isEmpty())
        files << genericConfig + QStringLiteral("/mimeapps.list");

    QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString &dir : dataDirs)
        files << dir + QStringLiteral("/applications/mimeapps.list");

    files << QStringLiteral("/etc/xdg/mimeapps.list")
          << QStringLiteral("/usr/share/applications/mimeapps.list")
          << QStringLiteral("/usr/share/applications/defaults.list")
          << QStringLiteral("/etc/gnome/defaults.list");

    files.removeDuplicates();
    for (const QString &file : files) {
        if (QFile::exists(file))
            readFile(file);
    }
}

void MimeApps::mergeList(QHash<QString, QStringList> &target, const QString &mime, const QStringList &values)
{
    QStringList &list = target[mime];
    for (const QString &value : values) {
        if (!value.isEmpty() && !list.contains(value))
            list.append(value);
    }
}

void MimeApps::readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    enum Section { None, Defaults, Added, Removed };
    Section section = None;

    while (!stream.atEnd()) {
        QString line = stream.readLine().trimmed();
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            const QString name = line.mid(1, line.size() - 2);
            if (name == QLatin1String("Default Applications"))
                section = Defaults;
            else if (name == QLatin1String("Added Associations"))
                section = Added;
            else if (name == QLatin1String("Removed Associations"))
                section = Removed;
            else
                section = None;
            continue;
        }
        if (section == None)
            continue;

        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        const QString mime = line.left(equals).trimmed();
        const QStringList values = line.mid(equals + 1).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        QStringList cleaned;
        for (const QString &value : values) {
            const QString trimmed = value.trimmed();
            if (trimmed.endsWith(QLatin1String(".desktop")))
                cleaned.append(trimmed);
        }
        if (mime.isEmpty() || cleaned.isEmpty())
            continue;

        switch (section) {
        case Defaults:
            // Earlier files take precedence, and the first default wins.
            if (!m_defaults.contains(mime))
                m_defaults.insert(mime, cleaned);
            break;
        case Added:
            mergeList(m_added, mime, cleaned);
            break;
        case Removed:
            mergeList(m_removed, mime, cleaned);
            break;
        case None:
            break;
        }
    }
}

QStringList MimeApps::candidateDesktops(const QString &mimeType) const
{
    QStringList result;
    const QStringList removed = m_removed.value(mimeType);
    const auto appendFiltered = [&](const QStringList &values) {
        for (const QString &value : values) {
            if (!removed.contains(value) && !result.contains(value))
                result.append(value);
        }
    };
    appendFiltered(m_defaults.value(mimeType));
    appendFiltered(m_added.value(mimeType));
    return result;
}

QString MimeApps::defaultDesktop(const QString &mimeType) const
{
    const QStringList candidates = candidateDesktops(mimeType);
    return candidates.isEmpty() ? QString() : candidates.first();
}
