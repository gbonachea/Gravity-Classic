#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class AppModel;
class MimeApps;

class SystemIntegration : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString userName READ userName NOTIFY userInfoChanged)
    Q_PROPERTY(QString fullName READ fullName NOTIFY userInfoChanged)
    Q_PROPERTY(QString avatarSource READ avatarSource NOTIFY userInfoChanged)
    Q_PROPERTY(QString hostName READ hostName NOTIFY userInfoChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily CONSTANT)
    Q_PROPERTY(QString desktopEnvironment READ desktopEnvironment CONSTANT)
    Q_PROPERTY(QString sessionType READ sessionType CONSTANT)
    Q_PROPERTY(QString browserName READ browserName NOTIFY applicationsChanged)
    Q_PROPERTY(QString mailName READ mailName NOTIFY applicationsChanged)
    Q_PROPERTY(QString galleryName READ galleryName NOTIFY applicationsChanged)
    Q_PROPERTY(QString musicName READ musicName NOTIFY applicationsChanged)
    Q_PROPERTY(QString settingsName READ settingsName NOTIFY applicationsChanged)
    Q_PROPERTY(QString helpName READ helpName NOTIFY applicationsChanged)
    Q_PROPERTY(QString fileManagerName READ fileManagerName NOTIFY applicationsChanged)
    Q_PROPERTY(QString networkName READ networkName NOTIFY applicationsChanged)
    Q_PROPERTY(QString printersName READ printersName NOTIFY applicationsChanged)
    Q_PROPERTY(QStringList recentCommands READ recentCommands NOTIFY recentCommandsChanged)
    Q_PROPERTY(QVariantList favorites READ favorites NOTIFY favoritesChanged)

public:
    SystemIntegration(AppModel *apps, MimeApps *mimeApps, QObject *parent = nullptr);

    QString userName() const { return m_userName; }
    QString fullName() const { return m_fullName; }
    QString avatarSource() const { return m_avatarSource; }
    QString hostName() const { return m_hostName; }
    QString fontFamily() const { return m_fontFamily; }
    QString desktopEnvironment() const { return m_desktopEnvironment; }
    QString sessionType() const { return m_sessionType; }
    QString browserName() const { return m_browser.name; }
    QString mailName() const { return m_mail.name; }
    QString galleryName() const { return m_gallery.name; }
    QString musicName() const { return m_music.name; }
    QString settingsName() const { return m_settings.name; }
    QString helpName() const { return m_help.name; }
    QString fileManagerName() const { return m_fileManager.name; }
    QString networkName() const { return m_network.name; }
    QString printersName() const { return m_printers.name; }
    QStringList recentCommands() const { return m_recentCommands; }
    QVariantList favorites() const { return m_favorites; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void launchBrowser();
    Q_INVOKABLE void launchMail();
    Q_INVOKABLE void launchGallery();
    Q_INVOKABLE void launchMusic();
    Q_INVOKABLE void launchSettings();
    Q_INVOKABLE void launchHelp();
    Q_INVOKABLE void launchDocuments();
    Q_INVOKABLE void launchComputer();
    Q_INVOKABLE void launchControlPanel();
    Q_INVOKABLE void launchNetwork();
    Q_INVOKABLE void launchPrinters();
    Q_INVOKABLE void launchTerminal();
    Q_INVOKABLE void launchWindowManager();
    Q_INVOKABLE bool toggleFavorite(const QString &desktopId);
    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE void openUrl(const QString &url);
    Q_INVOKABLE QString iconSource(const QString &iconName) const;
    Q_INVOKABLE QString themedIcon(const QStringList &names,
                                   const QString &fallback = QString()) const;
    Q_INVOKABLE bool runCommand(const QString &command, bool inTerminal = false);
    Q_INVOKABLE void clearRecentCommands();
    // Relee favoritos e historial escritos por el Centro de configuración.
    Q_INVOKABLE void reloadPreferences();

signals:
    void userInfoChanged();
    void applicationsChanged();
    void recentCommandsChanged();
    void favoritesChanged();
    void errorOccurred(const QString &message);

private:
    struct ResolvedApp {
        QString desktopId;
        QString name;
        QString icon;
        QString executable;
        QStringList fixedArgs;
        bool terminal = false;
        bool isValid() const { return !desktopId.isEmpty() || !executable.isEmpty(); }
    };

    ResolvedApp resolve(const QStringList &mimeTypes,
                        const QStringList &knownExecutables,
                        const QStringList &knownDesktopIds,
                        const QStringList &rawCategories,
                        const QString &friendlyName) const;
    ResolvedApp resolveExecutable(const QString &executable, const QString &friendlyName) const;
    void launch(const ResolvedApp &app, const QStringList &arguments = {});
    bool launchDirect(const QString &executable, const QStringList &arguments, bool terminal);
    bool runInTerminal(const QString &executable, const QStringList &arguments);
    QString findTerminal(QStringList *prefix) const;
    void loadUserInfo();
    void loadRecentCommands();
    void loadFavorites();
    QVariantMap favoriteForDesktop(const QString &desktopId) const;
    QString resolveThemedIcon(const QString &iconName) const;
    void addRecentCommand(const QString &command);
    static QStringList tokenizeCommand(const QString &command, QString *error);
    static bool containsShellSyntax(const QString &command);
    static QString expandHome(const QString &path);

    AppModel *m_apps = nullptr;
    MimeApps *m_mimeApps = nullptr;
    QString m_userName;
    QString m_fullName;
    QString m_avatarSource;
    QString m_hostName;
    QString m_fontFamily;
    QString m_desktopEnvironment;
    QString m_sessionType;
    QStringList m_recentCommands;
    QVariantList m_favorites;

    ResolvedApp m_browser;
    ResolvedApp m_mail;
    ResolvedApp m_gallery;
    ResolvedApp m_music;
    ResolvedApp m_settings;
    ResolvedApp m_help;
    ResolvedApp m_fileManager;
    ResolvedApp m_network;
    ResolvedApp m_printers;
};
