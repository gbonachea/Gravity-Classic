#include "performancemonitor.h"

#include <QFile>
#include <QStorageInfo>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace {

struct CpuSample {
    bool valid = false;
    qulonglong total = 0;
    qulonglong idle = 0; // idle + iowait
};

bool addCounter(qulonglong &sum, qulonglong value)
{
    if (value > std::numeric_limits<qulonglong>::max() - sum) {
        return false;
    }
    sum += value;
    return true;
}

QByteArray withoutComment(const QByteArray &line)
{
    const qsizetype hash = line.indexOf('#');
    return (hash >= 0 ? line.left(hash) : line).trimmed();
}

/*!
 * Only the aggregated "cpu " line is used; per-core lines such as "cpu0" are
 * ignored. guest/guest_nice are deliberately excluded because they are already
 * accounted for in user/nice.
 */
CpuSample parseCpuSample(const QByteArray &sample)
{
    CpuSample result;
    for (const QByteArray &rawLine : sample.split('\n')) {
        const QByteArray line = withoutComment(rawLine);
        if (line.size() < 4 || !line.startsWith("cpu")
            || (line[3] != ' ' && line[3] != '\t')) {
            continue;
        }

        QList<qulonglong> values;
        qsizetype i = 3;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
                ++i;
            }
            const qsizetype start = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') {
                ++i;
            }
            if (start == i) {
                break;
            }
            bool ok = false;
            const qulonglong value = line.mid(start, i - start).toULongLong(&ok);
            if (!ok) {
                return result;
            }
            values.append(value);
        }
        if (values.size() < 4) {
            return result;
        }

        constexpr qsizetype countedFields = 8; // user, nice, system, idle, iowait, irq, softirq, steal
        for (qsizetype field = 0; field < std::min(values.size(), countedFields); ++field) {
            if (!addCounter(result.total, values.at(field))) {
                return CpuSample{};
            }
        }
        if (!addCounter(result.idle, values.at(3))
            || (values.size() > 4 && !addCounter(result.idle, values.at(4)))) {
            return CpuSample{};
        }
        result.valid = true;
        return result;
    }
    return result;
}

std::optional<qulonglong> meminfoValue(const QByteArray &meminfo, const QByteArray &key)
{
    for (const QByteArray &rawLine : meminfo.split('\n')) {
        const QByteArray line = withoutComment(rawLine);
        if (!line.startsWith(key)) {
            continue;
        }
        QByteArray rest = line.mid(key.size()).trimmed();
        if (!rest.startsWith(':')) {
            continue;
        }
        rest = rest.mid(1);
        rest.replace('\t', ' ');
        for (const QByteArray &token : rest.split(' ')) {
            bool ok = false;
            const qulonglong value = token.trimmed().toULongLong(&ok);
            if (ok) {
                return value;
            }
        }
    }
    return std::nullopt;
}

QByteArray readSmallFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

} // namespace

PerformanceMonitor::PerformanceMonitor(QObject *parent)
    : QObject(parent)
{
    m_metricsTimer.setInterval(2000);
    m_diskTimer.setInterval(30000);
    connect(&m_metricsTimer, &QTimer::timeout, this, &PerformanceMonitor::updateCpuAndRam);
    connect(&m_diskTimer, &QTimer::timeout, this, &PerformanceMonitor::updateDisk);
}

void PerformanceMonitor::start()
{
    if (m_running) {
        return;
    }
    m_running = true;
    updateCpuAndRam();
    updateDisk();
    m_metricsTimer.start();
    m_diskTimer.start();
}

void PerformanceMonitor::stop()
{
    if (!m_running) {
        return;
    }
    m_running = false;
    m_metricsTimer.stop();
    m_diskTimer.stop();
    m_previousCpuSample.clear();
}

int PerformanceMonitor::cpuPercent() const
{
    return m_cpuPercent;
}

int PerformanceMonitor::ramPercent() const
{
    return m_ramPercent;
}

int PerformanceMonitor::diskPercent() const
{
    return m_diskPercent;
}

QString PerformanceMonitor::diskMountPath() const
{
    return m_diskMountPath;
}

void PerformanceMonitor::setDiskMountPath(const QString &path)
{
    if (m_diskMountPath == path) {
        return;
    }
    m_diskMountPath = path;
    updateDisk();
}

int PerformanceMonitor::parseCpuPercent(const QByteArray &sample1, const QByteArray &sample2)
{
    const CpuSample first = parseCpuSample(sample1);
    const CpuSample second = parseCpuSample(sample2);
    if (!first.valid || !second.valid || second.total <= first.total) {
        return -1;
    }

    const qulonglong deltaTotal = second.total - first.total;
    const qulonglong deltaIdle = second.idle >= first.idle ? second.idle - first.idle : 0;
    const qulonglong busy = deltaIdle <= deltaTotal ? deltaTotal - deltaIdle : 0;
    const double percent = static_cast<double>(busy) * 100.0 / static_cast<double>(deltaTotal);
    return qBound(0, static_cast<int>(std::lround(percent)), 100);
}

int PerformanceMonitor::parseRamPercent(const QByteArray &meminfo)
{
    const std::optional<qulonglong> total = meminfoValue(meminfo, "MemTotal");
    const std::optional<qulonglong> available = meminfoValue(meminfo, "MemAvailable");
    if (!total.has_value() || !available.has_value() || *total == 0) {
        return -1;
    }

    const double used = static_cast<double>(std::min(*available, *total));
    const double ratio = used / static_cast<double>(*total);
    return qBound(0, static_cast<int>(std::lround((1.0 - ratio) * 100.0)), 100);
}

void PerformanceMonitor::updateCpuAndRam()
{
    const QByteArray stat = readSmallFile(QStringLiteral("/proc/stat"));
    const QByteArray meminfo = readSmallFile(QStringLiteral("/proc/meminfo"));

    m_cpuPercent = parseCpuPercent(m_previousCpuSample, stat);
    m_previousCpuSample = stat;
    m_ramPercent = parseRamPercent(meminfo);
    emit metricsChanged();
}

void PerformanceMonitor::updateDisk()
{
    QStorageInfo storage(m_diskMountPath);
    storage.refresh();

    if (!storage.isValid() || !storage.isReady() || storage.bytesTotal() <= 0) {
        m_diskPercent = -1;
    } else {
        const double total = static_cast<double>(storage.bytesTotal());
        const double available = static_cast<double>(std::max<qint64>(0, storage.bytesAvailable()));
        const double ratio = qMin(available, total) / total;
        m_diskPercent = qBound(0, static_cast<int>(std::lround((1.0 - ratio) * 100.0)), 100);
    }
    emit metricsChanged();
}
