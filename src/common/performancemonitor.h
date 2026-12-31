#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>

/*!
 * Reports CPU, RAM and disk usage without depending on external processes.
 *
 * A value of -1 means "not available" and must be rendered as N/D.
 */
class PerformanceMonitor : public QObject
{
    Q_OBJECT

public:
    explicit PerformanceMonitor(QObject *parent = nullptr);

    void start();
    void stop();

    int cpuPercent() const;
    int ramPercent() const;
    int diskPercent() const;

    QString diskMountPath() const;
    void setDiskMountPath(const QString &path);

    static int parseCpuPercent(const QByteArray &sample1, const QByteArray &sample2);
    static int parseRamPercent(const QByteArray &meminfo);

signals:
    void metricsChanged();

private:
    void updateCpuAndRam();
    void updateDisk();

    QTimer m_metricsTimer;
    QTimer m_diskTimer;
    QByteArray m_previousCpuSample;
    QString m_diskMountPath = QStringLiteral("/");
    int m_cpuPercent = -1;
    int m_ramPercent = -1;
    int m_diskPercent = -1;
    bool m_running = false;
};
