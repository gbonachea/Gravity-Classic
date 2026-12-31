#include "classicconfig.h"
#include "desktopentrymodel.h"
#include "pinnedapps.h"
#include "../src/gravitymenu/src/desktopentry.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class PinnedAppsTest : public QObject
{
    Q_OBJECT
private slots:
    void pinAndReorder();
    void independentDesktopEntryTypes();
};

void PinnedAppsTest::pinAndReorder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("XDG_CONFIG_HOME", (dir.path() + "/config").toUtf8());
    auto settings = GravityClassic::settings();
    settings.setValue(QStringLiteral("panel/pinnedApps"), QStringList{});
    settings.sync();
    const QString appDir = dir.path() + "/apps";
    QVERIFY(QDir().mkpath(appDir));
    QStringList apps;
    for (const QString &name : {"first", "second", "third"}) {
        const QString path = appDir + "/" + name + ".desktop";
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(("[Desktop Entry]\nType=Application\nName=" + name
                    + "\nExec=/bin/true\n").toUtf8());
        file.close();
        apps.append(path);
        QVERIFY(setPanelAppPinned(path, true));
    }
    QVERIFY(setPanelAppPinned(apps[0], true));
    QCOMPARE(resolvePinnedApps().size(), 3);
    QVERIFY(movePanelAppPinned(apps[0], apps[2], true));
    auto pins = resolvePinnedApps();
    QCOMPARE(pins[0].sourceFile, apps[1]);
    QCOMPARE(pins[1].sourceFile, apps[2]);
    QCOMPARE(pins[2].sourceFile, apps[0]);
    QVERIFY(movePanelAppPinned(apps[0], apps[1], false));
    pins = resolvePinnedApps();
    QCOMPARE(pins[0].sourceFile, apps[0]);
    QVERIFY(isPanelAppPinned(apps[0]));
    QVERIFY(setPanelAppPinned(apps[0], false));
    QVERIFY(!isPanelAppPinned(apps[0]));
    QCOMPARE(resolvePinnedApps().size(), 2);
    QVERIFY(!setPanelAppPinned(appDir + "/missing.desktop", true));
}

void PinnedAppsTest::independentDesktopEntryTypes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("application.desktop");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("[Desktop Entry]\nType=Application\nName=Prueba\nExec=/bin/true\n");
    file.close();
    const MenuDesktopEntry menuEntry = parseDesktopEntry(path, "application.desktop");
    QVERIFY(menuEntry.isValid());
    const DesktopEntry sharedEntry = parseDesktopFile(path);
    QVERIFY(isValidApplication(sharedEntry));
    const MenuDesktopEntry menuCopy = menuEntry;
    const DesktopEntry sharedCopy = sharedEntry;
    QCOMPARE(menuCopy.name, QStringLiteral("Prueba"));
    QCOMPARE(sharedCopy.name, QStringLiteral("Prueba"));
}

QTEST_MAIN(PinnedAppsTest)
#include "test_pinnedapps.moc"
