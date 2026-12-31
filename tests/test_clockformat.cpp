#include "classicconfig.h"
#include "../src/common/clock.h"

#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class ClockFormatTest : public QObject
{
    Q_OBJECT

private slots:
    void usesLocaleAndPersistsPreference();
};

void ClockFormatTest::usesLocaleAndPersistsPreference()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QSettings::setDefaultFormat(QSettings::NativeFormat);
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, root.path());
    qunsetenv("GRAVITY_CLASSIC_IMPORT_ORIGINAL");

    Clock clock;
    QVERIFY(QRegularExpression(QStringLiteral(R"(^\d{1,2}:\d{2}$)"))
                .match(clock.timeText()).hasMatch());

    const QString expectedDate = QLocale::system().toString(QDate::currentDate(),
                                                            QLocale::LongFormat);
    QString capitalized = expectedDate;
    if (!capitalized.isEmpty())
        capitalized[0] = capitalized.at(0).toUpper();
    QCOMPARE(clock.dateText(), capitalized);
    QVERIFY(!clock.weekdayText().isEmpty());

    if (!clock.use24Hour())
        QVERIFY(!clock.periodText().isEmpty());
    else
        QVERIFY(clock.periodText().isEmpty());

    const bool wanted = !clock.use24Hour();
    clock.setUse24Hour(wanted);
    QCOMPARE(clock.use24Hour(), wanted);

    QSettings settings = GravityClassic::settings();
    QVERIFY(settings.contains(QStringLiteral("clock/use24Hour")));
    QCOMPARE(settings.value(QStringLiteral("clock/use24Hour")).toBool(), wanted);
}

QTEST_MAIN(ClockFormatTest)
#include "test_clockformat.moc"
