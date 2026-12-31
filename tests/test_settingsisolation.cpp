#include "../src/common/classicconfig.h"
#include "../src/common/settingscontroller.h"

#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class SettingsIsolationTest : public QObject
{
    Q_OBJECT

private slots:
    void forkNeverWritesOriginalProfile();
    void importIsVoluntaryAndSingleShot();
    void widgetOrderIncludesClassicCards();
};

static void useSettingsRoot(const QString &path)
{
    QSettings::setDefaultFormat(QSettings::NativeFormat);
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, path);
}

static bool writeOriginalKey(const QString &value)
{
    QSettings original(QStringLiteral("Stellar"), QStringLiteral("Gravity"));
    original.setValue(QStringLiteral("imported/key"), value);
    original.sync();
    return original.status() == QSettings::NoError;
}

void SettingsIsolationTest::forkNeverWritesOriginalProfile()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    useSettingsRoot(root.path());
    qunsetenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL");

    {
        SettingsController controller;
        Q_UNUSED(controller);
        QSettings fork = GravityClassic::settings();
        fork.setValue(QStringLiteral("test/key"), 42);
        fork.sync();
        QCOMPARE(fork.status(), QSettings::NoError);
    }

    QSettings original(QStringLiteral("Stellar"), QStringLiteral("Gravity"));
    QVERIFY(!original.contains(QStringLiteral("test/key")));
    QVERIFY(!QFile::exists(root.filePath(QStringLiteral("Stellar/Gravity.conf"))));
    QVERIFY(QFile::exists(root.filePath(QStringLiteral("GravityClassic/GravityClassic-v1.conf"))));
}

void SettingsIsolationTest::importIsVoluntaryAndSingleShot()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    useSettingsRoot(root.path());
    qunsetenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL");
    QVERIFY(writeOriginalKey(QStringLiteral("valor-original")));

    QVERIFY(!GravityClassic::importOriginalPreferencesOnce());

    qputenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL", "1");
    QVERIFY(GravityClassic::importOriginalPreferencesOnce());
    QCOMPARE(GravityClassic::settings().value(QStringLiteral("imported/key")).toString(),
             QStringLiteral("valor-original"));

    // El perfil original sigue intacto y una segunda importación no sobrescribe.
    QSettings original(QStringLiteral("Stellar"), QStringLiteral("Gravity"));
    QCOMPARE(original.value(QStringLiteral("imported/key")).toString(),
             QStringLiteral("valor-original"));
    original.setValue(QStringLiteral("imported/key"), QStringLiteral("modificado-después"));
    original.sync();

    QVERIFY(!GravityClassic::importOriginalPreferencesOnce());
    QCOMPARE(GravityClassic::settings().value(QStringLiteral("imported/key")).toString(),
             QStringLiteral("valor-original"));
    qunsetenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL");
}

void SettingsIsolationTest::widgetOrderIncludesClassicCards()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    useSettingsRoot(root.path());
    qunsetenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL");

    SettingsController controller;
    const QStringList order = controller.widgetOrder();
    QVERIFY(order.contains(QStringLiteral("clock")));
    QVERIFY(order.contains(QStringLiteral("performance")));
    QVERIFY(order.contains(QStringLiteral("quick")));
    QVERIFY(order.contains(QStringLiteral("photo")));

    const QStringList visible = controller.visibleWidgets();
    QVERIFY(visible.contains(QStringLiteral("performance")));
    QVERIFY(visible.contains(QStringLiteral("quick")));
    QVERIFY(visible.contains(QStringLiteral("photo")));

    controller.setWidgetPhoto(false);
    QVERIFY(!controller.visibleWidgets().contains(QStringLiteral("photo")));
    controller.setWidgetPhoto(true);
    QVERIFY(controller.visibleWidgets().contains(QStringLiteral("photo")));

    QCOMPARE(controller.widgetLabel(QStringLiteral("performance")), QStringLiteral("Rendimiento"));
    QCOMPARE(controller.widgetLabel(QStringLiteral("quick")), QStringLiteral("Accesos rápidos"));
    QCOMPARE(controller.widgetLabel(QStringLiteral("photo")), QStringLiteral("Marco fotográfico"));
}

QTEST_MAIN(SettingsIsolationTest)
#include "test_settingsisolation.moc"
