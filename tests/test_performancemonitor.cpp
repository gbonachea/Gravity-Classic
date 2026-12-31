#include "../src/common/performancemonitor.h"

#include <QSignalSpy>
#include <QtTest>

class PerformanceMonitorTest : public QObject
{
    Q_OBJECT

private slots:
    void cpuParser();
    void ramParser();
    void lifecycle();
};

void PerformanceMonitorTest::cpuParser()
{
    // Only the aggregated "cpu " line matters: cpu0 would give a different result.
    const QByteArray first = QByteArrayLiteral(
        "cpu  100 20 50 800 10 5 5 0 999 1\n"
        "cpu0  50 10 25 400 5 2 2 0 999 1\n");
    const QByteArray second = QByteArrayLiteral(
        "cpu  200 20 100 850 10 5 5 0 999 1\n"
        "cpu0  90 10 50 420 5 2 2 0 999 1\n");

    // delta total = 200, delta idle (including iowait) = 50 -> 75 % busy.
    QCOMPARE(PerformanceMonitor::parseCpuPercent(first, second), 75);
    QCOMPARE(PerformanceMonitor::parseCpuPercent(first, QByteArray()), -1);
    QCOMPARE(PerformanceMonitor::parseCpuPercent(QByteArray(), second), -1);
    QCOMPARE(PerformanceMonitor::parseCpuPercent(first, first), -1);

    // guest/guest_nice are already included in user/nice and must be ignored.
    const QByteArray guestOnly = QByteArrayLiteral(
        "cpu  100 20 50 800 10 5 5 0 999 1\n");
    const QByteArray guestChanged = QByteArrayLiteral(
        "cpu  100 20 50 800 10 5 5 0 50000 40000\n");
    QCOMPARE(PerformanceMonitor::parseCpuPercent(guestOnly, guestChanged), -1);

    QCOMPARE(PerformanceMonitor::parseCpuPercent(QByteArrayLiteral("cpu  a b c d\n"),
                                                 QByteArrayLiteral("cpu  1 2 3 4\n")),
             -1);
    QCOMPARE(PerformanceMonitor::parseCpuPercent(QByteArrayLiteral("not a stat file\n"),
                                                 QByteArrayLiteral("cpu  1 2 3 4\n")),
             -1);
}

void PerformanceMonitorTest::ramParser()
{
    const QByteArray meminfo = QByteArrayLiteral(
        "MemTotal:        1000 kB\n"
        "MemAvailable:     250 kB\n"
        "MemFree:           10 kB\n");
    QCOMPARE(PerformanceMonitor::parseRamPercent(meminfo), 75);
    QCOMPARE(PerformanceMonitor::parseRamPercent(QByteArrayLiteral("MemTotal: 1000 kB\n")), -1);
    QCOMPARE(PerformanceMonitor::parseRamPercent(QByteArrayLiteral("MemAvailable: 250 kB\n")), -1);
    QCOMPARE(PerformanceMonitor::parseRamPercent(QByteArrayLiteral("MemTotal: 0 kB\n"
                                                                   "MemAvailable: 0 kB\n")),
             -1);
    QCOMPARE(PerformanceMonitor::parseRamPercent(QByteArrayLiteral("MemTotal: 1000 kB\n"
                                                                   "MemAvailable: 2000 kB\n")),
             0);
}

void PerformanceMonitorTest::lifecycle()
{
    PerformanceMonitor monitor;
    QCOMPARE(monitor.cpuPercent(), -1);
    QCOMPARE(monitor.ramPercent(), -1);
    QCOMPARE(monitor.diskMountPath(), QStringLiteral("/"));

    QSignalSpy spy(&monitor, &PerformanceMonitor::metricsChanged);
    monitor.start();
    monitor.start(); // idempotent

    QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 5000);
    QVERIFY(monitor.cpuPercent() >= -1 && monitor.cpuPercent() <= 100);
    QVERIFY(monitor.ramPercent() >= -1 && monitor.ramPercent() <= 100);

    monitor.stop();
    monitor.stop(); // idempotent
    const int countAfterStop = spy.count();
    QTest::qWait(2200);
    QCOMPARE(spy.count(), countAfterStop);
}

QTEST_MAIN(PerformanceMonitorTest)
#include "test_performancemonitor.moc"
