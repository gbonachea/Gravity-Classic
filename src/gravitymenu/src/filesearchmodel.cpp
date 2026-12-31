#include "filesearchmodel.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QMimeDatabase>
#include <QSet>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <functional>

namespace {

QVariantList scanDirectoryTree(const QString &needle)
{
    QVariantList results;
    if (needle.trimmed().size() < 2)
        return results;

    const QString lowerNeedle = needle.toCaseFolded();
    const bool includeHidden = needle.startsWith(QLatin1Char('.'));

    static const QSet<QString> skippedDirectories = {
        QStringLiteral(".cache"),
        QStringLiteral(".git"),
        QStringLiteral(".local"),
        QStringLiteral(".config"),
        QStringLiteral(".mozilla"),
        QStringLiteral(".thunderbird"),
        QStringLiteral(".steam"),
        QStringLiteral(".var"),
        QStringLiteral("node_modules"),
        QStringLiteral("__pycache__"),
        QStringLiteral(".venv"),
        QStringLiteral("venv"),
        QStringLiteral("target"),
        QStringLiteral("build"),
        QStringLiteral("Build"),
        QStringLiteral("dist"),
        QStringLiteral("snap"),
        QStringLiteral("proc"),
        QStringLiteral("sys"),
        QStringLiteral("dev")
    };

    QMimeDatabase mimeDatabase;
    int visited = 0;
    const int maxVisited = 45000;
    const int maxResults = 120;
    const int maxDepth = 7;

    std::function<void(const QString &, int)> walk = [&](const QString &directory, int depth) {
        if (visited >= maxVisited || results.size() >= maxResults || depth > maxDepth)
            return;

        QDir dir(directory);
        if (!dir.isReadable())
            return;

        const QFileInfoList entries = dir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable,
            QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

        for (const QFileInfo &info : entries) {
            if (visited >= maxVisited || results.size() >= maxResults)
                return;
            ++visited;

            const QString name = info.fileName();
            if (!includeHidden && name.startsWith(QLatin1Char('.')))
                continue;

            if (info.isDir() && (info.isSymLink() || skippedDirectories.contains(name)))
                continue;

            if (name.toCaseFolded().contains(lowerNeedle)) {
                const QMimeType mime = info.isDir()
                    ? QMimeType()
                    : mimeDatabase.mimeTypeForFile(info, QMimeDatabase::MatchExtension);
                results.append(QVariantMap{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("path"), info.absoluteFilePath()},
                    {QStringLiteral("isDir"), info.isDir()},
                    {QStringLiteral("icon"), info.isDir() ? QStringLiteral("folder") : mime.iconName()},
                    {QStringLiteral("size"), info.isDir() ? qint64(0) : info.size()},
                    {QStringLiteral("modified"), QLocale().toString(info.lastModified(), QLocale::ShortFormat)}
                });
            }

            if (info.isDir() && !info.isSymLink())
                walk(info.absoluteFilePath(), depth + 1);
        }
    };

    walk(QDir::homePath(), 0);

    std::sort(results.begin(), results.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const bool da = ma.value(QStringLiteral("isDir")).toBool();
        const bool db = mb.value(QStringLiteral("isDir")).toBool();
        if (da != db)
            return da;
        return ma.value(QStringLiteral("name")).toString().localeAwareCompare(
                   mb.value(QStringLiteral("name")).toString()) < 0;
    });

    return results;
}

} // namespace

FileSearchModel::FileSearchModel(QObject *parent)
    : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(280);
    connect(&m_debounce, &QTimer::timeout, this, &FileSearchModel::startSearch);
}

void FileSearchModel::search(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (trimmed == m_query && !m_searching)
        return;

    m_query = trimmed;
    emit queryChanged();

    ++m_generation;
    m_debounce.stop();

    if (trimmed.size() < 2) {
        m_results.clear();
        emit resultsChanged();
        setSearching(false);
        return;
    }

    setSearching(true);
    m_debounce.start();
}

void FileSearchModel::clear()
{
    ++m_generation;
    m_debounce.stop();
    m_query.clear();
    m_results.clear();
    emit queryChanged();
    emit resultsChanged();
    setSearching(false);
}

void FileSearchModel::startSearch()
{
    const QString query = m_query;
    if (query.size() < 2)
        return;

    const int generation = m_generation;
    auto *watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher]() {
        const Outcome outcome = watcher->result();
        if (outcome.generation == m_generation) {
            m_results = outcome.results;
            emit resultsChanged();
            setSearching(false);
        }
        watcher->deleteLater();
    });

    watcher->setFuture(QtConcurrent::run([query, generation]() {
        Outcome outcome;
        outcome.generation = generation;
        outcome.results = scanDirectoryTree(query);
        return outcome;
    }));
}

void FileSearchModel::setSearching(bool searching)
{
    if (m_searching == searching)
        return;
    m_searching = searching;
    emit searchingChanged();
}
