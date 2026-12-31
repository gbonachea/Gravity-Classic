#pragma once

#include <QString>
#include <QStringList>

struct MenuDesktopEntry
{
    QString id;
    QString path;
    QString name;
    QString genericName;
    QString comment;
    QString icon;
    QString exec;
    QString tryExec;
    QString workingDir;
    QStringList categories;
    QStringList keywords;
    QStringList mimeTypes;
    QStringList onlyShowIn;
    QStringList notShowIn;
    bool terminal = false;
    bool noDisplay = false;
    bool hidden = false;
    bool dbusActivatable = false;
    QString startupWMClass;

    bool isValid() const { return !id.isEmpty() && !exec.isEmpty() && !name.isEmpty(); }
};

MenuDesktopEntry parseDesktopEntry(const QString &path, const QString &id);
QStringList parseDesktopList(const QString &value);
QString desktopEntryUnescape(const QString &value);
