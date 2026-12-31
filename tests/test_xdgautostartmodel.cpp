#include "../src/common/xdgautostartmodel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QtTest>

namespace {

XdgAutostartEntry findEntry(const QList<XdgAutostartEntry> &entries, const QString &id)
{
    for (const XdgAutostartEntry &entry : entries) {
        if (entry.id == id) {
            return entry;
        }
    }
    return {};
}

bool writeFile(const QString &path, const QString &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = content.toUtf8();
    return file.write(bytes) == static_cast<qint64>(bytes.size());
}

} // namespace

class XdgAutostartModelTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void searchPathsAndPrecedence();
    void hiddenOverride();
    void desktopVisibility();
    void tryExec();
    void addAndRemove();
};

void XdgAutostartModelTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
}

void XdgAutostartModelTest::searchPathsAndPrecedence()
{
    QTemporaryDir root(QDir::tempPath() + QStringLiteral("/stellar-xdg-test-XXXXXX"));
    QVERIFY(root.isValid());
    const QString home = root.filePath(QStringLiteral("config"));
    const QString systemDir = root.filePath(QStringLiteral("system-xdg"));

    QVERIFY(writeFile(home + QStringLiteral("/autostart/app.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=User App\nExec=/usr/bin/user-app\n")));
    QVERIFY(writeFile(systemDir + QStringLiteral("/autostart/app.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=System App\nExec=/usr/bin/system-app\n")));

    XdgAutostartModel model;
    model.setConfigDirs({systemDir});
    model.setConfigHome(home);
    model.refresh();

    QCOMPARE(model.searchPaths().value(0), home + QStringLiteral("/autostart"));
    QVERIFY(model.searchPaths().contains(systemDir + QStringLiteral("/autostart")));

    const XdgAutostartEntry entry = findEntry(model.entries(), QStringLiteral("app.desktop"));
    QVERIFY(!entry.id.isEmpty());
    QCOMPARE(entry.name, QStringLiteral("User App"));
    QCOMPARE(entry.exec, QStringLiteral("/usr/bin/user-app"));
    QCOMPARE(entry.path, home + QStringLiteral("/autostart/app.desktop"));
    QVERIFY(entry.userOwned);
    QVERIFY(entry.userOverride);
    QVERIFY(entry.enabled);
}

void XdgAutostartModelTest::hiddenOverride()
{
    QTemporaryDir root(QDir::tempPath() + QStringLiteral("/stellar-xdg-test-XXXXXX"));
    QVERIFY(root.isValid());
    const QString home = root.filePath(QStringLiteral("config"));
    const QString systemDir = root.filePath(QStringLiteral("system-xdg"));
    const QString userFile = home + QStringLiteral("/autostart/hidden.desktop");

    QVERIFY(writeFile(systemDir + QStringLiteral("/autostart/hidden.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=Base App\nExec=/bin/true\n")));
    QVERIFY(writeFile(userFile, QStringLiteral("[Desktop Entry]\nHidden=true\n")));

    XdgAutostartModel model;
    model.setConfigDirs({systemDir});
    model.setConfigHome(home);

    XdgAutostartEntry entry = findEntry(model.entries(), QStringLiteral("hidden.desktop"));
    QVERIFY(!entry.id.isEmpty());
    QVERIFY(entry.hidden);
    QVERIFY(!entry.enabled);
    QCOMPARE(entry.name, QStringLiteral("Base App"));

    QVERIFY(model.setEnabled(QStringLiteral("hidden.desktop"), true));
    QVERIFY(!QFile::exists(userFile));
    entry = findEntry(model.entries(), QStringLiteral("hidden.desktop"));
    QVERIFY(entry.enabled);
    QVERIFY(!entry.hidden);
    QVERIFY(!entry.userOwned);

    QVERIFY(model.setEnabled(QStringLiteral("hidden.desktop"), false));
    QVERIFY(QFile::exists(userFile));
    QByteArray content;
    QFile file(userFile);
    QVERIFY(file.open(QIODevice::ReadOnly));
    content = file.readAll();
    QVERIFY(content.contains("Hidden=true"));
    QVERIFY(content.contains("Exec=/bin/true"));
    entry = findEntry(model.entries(), QStringLiteral("hidden.desktop"));
    QVERIFY(!entry.enabled);
    QVERIFY(entry.userOwned);
}

void XdgAutostartModelTest::desktopVisibility()
{
    QTemporaryDir root(QDir::tempPath() + QStringLiteral("/stellar-xdg-test-XXXXXX"));
    QVERIFY(root.isValid());
    const QString home = root.filePath(QStringLiteral("config"));
    const QString systemDir = root.filePath(QStringLiteral("system-xdg"));
    const QString dir = systemDir + QStringLiteral("/autostart/");

    QVERIFY(writeFile(dir + QStringLiteral("only-stellar.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=A\nOnlyShowIn=Stellar-Gravity;\n")));
    QVERIFY(writeFile(dir + QStringLiteral("only-gravity.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=B\nOnlyShowIn=Gravity-Classic;\n")));
    QVERIFY(writeFile(dir + QStringLiteral("only-other.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=C\nOnlyShowIn=OtherDesktop;\n")));
    QVERIFY(writeFile(dir + QStringLiteral("not-stellar.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=D\nNotShowIn=Stellar-Gravity;\n")));
    QVERIFY(writeFile(dir + QStringLiteral("not-other.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=E\nNotShowIn=OtherDesktop;\n")));

    qputenv("XDG_CURRENT_DESKTOP", "");
    XdgAutostartModel model;
    model.setConfigDirs({systemDir});
    model.setConfigHome(home);
    const QList<XdgAutostartEntry> entries = model.entries();
    QVERIFY(!findEntry(entries, QStringLiteral("only-stellar.desktop")).id.isEmpty());
    QVERIFY(!findEntry(entries, QStringLiteral("only-gravity.desktop")).id.isEmpty());
    QVERIFY(findEntry(entries, QStringLiteral("only-other.desktop")).id.isEmpty());
    QVERIFY(findEntry(entries, QStringLiteral("not-stellar.desktop")).id.isEmpty());
    QVERIFY(!findEntry(entries, QStringLiteral("not-other.desktop")).id.isEmpty());

    qputenv("XDG_CURRENT_DESKTOP", "OtherDesktop");
    model.refresh();
    const QList<XdgAutostartEntry> otherEntries = model.entries();
    QVERIFY(findEntry(otherEntries, QStringLiteral("only-stellar.desktop")).id.isEmpty());
    QVERIFY(!findEntry(otherEntries, QStringLiteral("only-other.desktop")).id.isEmpty());
    QVERIFY(!findEntry(otherEntries, QStringLiteral("not-stellar.desktop")).id.isEmpty());
    QVERIFY(findEntry(otherEntries, QStringLiteral("not-other.desktop")).id.isEmpty());
    qunsetenv("XDG_CURRENT_DESKTOP");
}

void XdgAutostartModelTest::tryExec()
{
    QTemporaryDir root(QDir::tempPath() + QStringLiteral("/stellar-xdg-test-XXXXXX"));
    QVERIFY(root.isValid());
    const QString home = root.filePath(QStringLiteral("config"));
    const QString systemDir = root.filePath(QStringLiteral("system-xdg"));
    const QString dir = systemDir + QStringLiteral("/autostart/");

    const QString executable = root.filePath(QStringLiteral("bin/fake-app"));
    QVERIFY(writeFile(executable, QStringLiteral("#!/bin/sh\nexit 0\n")));
    QVERIFY(QFile::setPermissions(executable, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

    QVERIFY(writeFile(dir + QStringLiteral("try-ok.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=OK\nTryExec=") + executable + QStringLiteral("\n")));
    QVERIFY(writeFile(dir + QStringLiteral("try-missing.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=Missing\nTryExec=")
                          + root.filePath(QStringLiteral("bin/missing")) + QStringLiteral("\n")));
    QVERIFY(writeFile(dir + QStringLiteral("try-path.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=Path\nTryExec=true\n")));

    XdgAutostartModel model;
    model.setConfigDirs({systemDir});
    model.setConfigHome(home);
    const QList<XdgAutostartEntry> entries = model.entries();
    QVERIFY(!findEntry(entries, QStringLiteral("try-ok.desktop")).id.isEmpty());
    QVERIFY(findEntry(entries, QStringLiteral("try-missing.desktop")).id.isEmpty());
    QVERIFY(!findEntry(entries, QStringLiteral("try-path.desktop")).id.isEmpty());
}

void XdgAutostartModelTest::addAndRemove()
{
    QTemporaryDir root(QDir::tempPath() + QStringLiteral("/stellar-xdg-test-XXXXXX"));
    QVERIFY(root.isValid());
    const QString home = root.filePath(QStringLiteral("config"));
    const QString systemDir = root.filePath(QStringLiteral("system-xdg"));
    const QString source = root.filePath(QStringLiteral("apps/source.desktop"));

    QVERIFY(writeFile(source, QStringLiteral("[Desktop Entry]\nName=Source\nExec=/bin/true\n")));
    QVERIFY(writeFile(systemDir + QStringLiteral("/autostart/system.desktop"),
                      QStringLiteral("[Desktop Entry]\nName=System\nExec=/bin/true\n")));

    XdgAutostartModel model;
    model.setConfigDirs({systemDir});
    model.setConfigHome(home);
    QSignalSpy errors(&model, SIGNAL(errorOccurred(QString)));

    QVERIFY(model.addApplication(source));
    QVERIFY(QFile::exists(home + QStringLiteral("/autostart/source.desktop")));
    QVERIFY(model.addApplication(source));
    QVERIFY(QFile::exists(home + QStringLiteral("/autostart/source-2.desktop")));

    QVERIFY(!model.addApplication(root.filePath(QStringLiteral("apps/missing.desktop"))));
    QVERIFY(!model.removeUserEntry(QStringLiteral("system.desktop")));
    QVERIFY(!model.removeUserEntry(QStringLiteral("../source.desktop")));
    QVERIFY(errors.count() >= 3);

    QVERIFY(model.removeUserEntry(QStringLiteral("source.desktop")));
    QVERIFY(!QFile::exists(home + QStringLiteral("/autostart/source.desktop")));
    QVERIFY(findEntry(model.entries(), QStringLiteral("source.desktop")).id.isEmpty());
}

QTEST_MAIN(XdgAutostartModelTest)
#include "test_xdgautostartmodel.moc"
