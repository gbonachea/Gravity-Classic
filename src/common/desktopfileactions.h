#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

class QProcess;

/*!
 * Operaciones de archivos del escritorio de Stellar.
 *
 * El escritorio no depende de un gestor de archivos, así que las acciones
 * habituales (copiar, cortar, pegar, renombrar, papelera, propiedades y
 * compresión) se resuelven aquí. El portapapeles interno se sincroniza con el
 * del sistema mediante text/uri-list, de modo que también funciona al mezclar
 * el escritorio con Nautilus, Dolphin, Thunar, etc.
 */
class DesktopFileActions : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int trashCount READ trashCount NOTIFY trashCountChanged)
    Q_PROPERTY(bool trashEmpty READ trashEmpty NOTIFY trashCountChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(int clipboardRevision READ clipboardRevision NOTIFY clipboardChanged)

public:
    explicit DesktopFileActions(QObject *parent = nullptr);

    int trashCount() const { return m_trashCount; }
    bool trashEmpty() const { return m_trashCount == 0; }
    bool canPaste() const;
    int clipboardRevision() const { return m_clipboardRevision; }

    Q_INVOKABLE bool copyPath(const QString &path);
    Q_INVOKABLE bool cutPath(const QString &path);
    // Selección múltiple: todas las rutas comparten un único MIME data.
    Q_INVOKABLE bool copyPaths(const QStringList &paths);
    Q_INVOKABLE bool cutPaths(const QStringList &paths);
    // Pegar también se encola; el booleano indica aceptación, no finalización.
    Q_INVOKABLE bool paste(const QString &destinationDirectory);

    // Estas operaciones se ejecutan en segundo plano. El booleano indica que
    // se aceptó la solicitud; el resultado llega por actionFinished/actionFailed.
    Q_INVOKABLE bool renamePath(const QString &path, const QString &newName);
    Q_INVOKABLE bool moveToTrash(const QString &path);
    Q_INVOKABLE bool deletePermanently(const QString &path);
    Q_INVOKABLE bool emptyTrash();

    Q_INVOKABLE QVariantMap propertiesForPath(const QString &path) const;
    Q_INVOKABLE QVariantMap trashProperties() const;
    void requestProperties(const QString &path,
                           std::function<void(const QVariantMap &)> callback);

    Q_INVOKABLE QVariantList compressionFormats() const;
    Q_INVOKABLE bool hasCompressionTool() const;
    Q_INVOKABLE bool isArchiveFile(const QString &path) const;
    Q_INVOKABLE bool compressPaths(const QVariantList &paths, const QString &format,
                                   const QString &destinationDirectory);
    Q_INVOKABLE bool extractArchive(const QString &path,
                                    const QString &destinationDirectory,
                                    bool intoSubfolder);

signals:
    void actionFailed(const QString &message);
    void actionFinished(const QString &message);
    void filesChanged();
    void trashCountChanged();
    void clipboardChanged();

private:
    QStringList clipboardPaths() const;
    bool clipboardIsCut() const;
    bool setClipboardPaths(const QStringList &paths, bool cut);
    void clearClipboard();

    QString trashRoot() const;
    QString trashFilesDir() const;
    QString trashInfoDir() const;
    void ensureTrashDirs() const;
    void refreshTrashCount();
    void scheduleTrashRefresh();

    static bool movePath(const QString &source, const QString &target);
    static bool copyPathRecursive(const QString &source, const QString &target);
    static bool removePath(const QString &path);
    static QString uniquePath(const QString &desiredPath);
    static QString uniqueName(const QString &directory, const QString &name, bool directoryEntry);
    static qint64 directorySize(const QString &path);
    static QString formatSize(qint64 bytes);
    static QString permissionsString(const QString &path);
    static QVariantMap buildProperties(const QString &path, const QString &trashDir, int trashCount);
    struct FileResult {
        bool changed = false;
        bool refreshTrash = false;
        QString success;
        QStringList errors;
    };
    void runFileOperation(std::function<FileResult()> operation,
                          std::function<void(const FileResult &)> completed = {});

    bool startOperation(QProcess *process, const QString &program,
                        const QStringList &arguments, const QString &workingDirectory,
                        const QString &successMessage);
    static QString toolPath(const QString &program);

    QFileSystemWatcher m_watcher;
    QTimer m_trashTimer;
    QPointer<QProcess> m_operation;
    QThreadPool m_fileWorker;

    QStringList m_clipboardPaths;
    bool m_hasInternalClipboard = false;
    bool m_clipboardCut = false;
    bool m_ignoreClipboardChange = false;
    int m_clipboardRevision = 0;

    int m_trashCount = 0;
    int m_trashRefreshGeneration = 0;
};
