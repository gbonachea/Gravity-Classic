#pragma once

#include "desktopentry.h"

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QTimer>
#include <QVector>

class AppModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY appsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY appsChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        GenericNameRole,
        CommentRole,
        IconRole,
        DesktopIdRole,
        CategoryRole,
        CategoriesRole,
        KeywordsRole,
        ExecRole,
        TerminalRole,
        PathRole
    };
    Q_ENUM(Roles)

    explicit AppModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return static_cast<int>(m_entries.size()); }
    int revision() const { return m_revision; }

    Q_INVOKABLE void rescan();
    Q_INVOKABLE QVariantList appsByCategory(const QString &category) const;
    Q_INVOKABLE QVariantList appsWithCategory(const QString &category) const;
    Q_INVOKABLE QVariantList search(const QString &query, int limit = 20) const;
    Q_INVOKABLE QVariantList categories() const;
    Q_INVOKABLE QVariantMap entryInfo(const QString &desktopId) const;
    Q_INVOKABLE bool hasDesktop(const QString &desktopId) const;
    Q_INVOKABLE QString desktopIdForExecutable(const QString &executable) const;
    Q_INVOKABLE QStringList desktopIds() const;
    Q_INVOKABLE void launch(const QString &desktopId);
    Q_INVOKABLE void launchWithArgs(const QString &desktopId, const QStringList &arguments);

    const MenuDesktopEntry *entry(const QString &desktopId) const;
    QStringList categoryOrder() const { return m_categoryOrder; }

signals:
    void appsChanged();
    void launchFailed(const QString &message);
    void appLaunched(const QString &desktopId);

private:
    static QStringList applicationDirectories();
    static QString displayCategory(const MenuDesktopEntry &entry);
    static bool entryIsVisible(const MenuDesktopEntry &entry, const QString &currentDesktop);
    static QStringList splitExec(const QString &command);
    static QStringList expandExec(const MenuDesktopEntry &entry, const QStringList &urls);
    static QVariantMap entryToMap(const MenuDesktopEntry &entry);
    void rebuildWatcher();
    void scheduleRescan();
    void installEntries(QVector<MenuDesktopEntry> entries);
    QString categoryForEntry(const MenuDesktopEntry &entry) const;

    QVector<MenuDesktopEntry> m_entries;
    QHash<QString, int> m_indexById;
    QFileSystemWatcher m_watcher;
    QTimer m_rescanTimer;
    int m_revision = 0;
    QStringList m_categoryOrder;
    QString m_currentDesktop;
};
