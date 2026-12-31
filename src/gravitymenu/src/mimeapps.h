#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

class MimeApps
{
public:
    MimeApps();

    void reload();
    QStringList candidateDesktops(const QString &mimeType) const;
    QString defaultDesktop(const QString &mimeType) const;

private:
    void readFile(const QString &path);
    void mergeList(QHash<QString, QStringList> &target, const QString &mime, const QStringList &values);

    QHash<QString, QStringList> m_defaults;
    QHash<QString, QStringList> m_added;
    QHash<QString, QStringList> m_removed;
};
