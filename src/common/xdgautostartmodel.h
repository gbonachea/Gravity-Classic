#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

struct XdgAutostartEntry {
    QString id;
    QString path;
    QString name;
    QString exec;
    bool userOverride = false;
    bool enabled = false;
    bool userOwned = false;
    bool hidden = false;
};

/*!
 * Reads and edits XDG autostart entries. All writes go to
 * $XDG_CONFIG_HOME/autostart; system directories are never modified.
 */
class XdgAutostartModel : public QObject
{
    Q_OBJECT

public:
    explicit XdgAutostartModel(QObject *parent = nullptr);

    void refresh();
    QList<XdgAutostartEntry> entries() const;

    bool setEnabled(const QString &id, bool enabled);
    bool addApplication(const QString &desktopFile);
    bool removeUserEntry(const QString &id);

    QStringList searchPaths() const;
    void setConfigDirs(const QStringList &dirs);
    void setConfigHome(const QString &home);

signals:
    void changed();
    QString errorOccurred(const QString &message);

private:
    QString userAutostartDir() const;
    bool isInsideConfigHome(const QString &path) const;
    void emitError(const QString &message);

    QList<XdgAutostartEntry> m_entries;
    QString m_configHome;
    QStringList m_configDirs;
};
