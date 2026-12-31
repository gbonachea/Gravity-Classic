#include "sessionlocker.h"
#include "gravitymenu/src/waylandsupport.h"
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVersionNumber>

QString sessionLockerProgram()
{
    if (!WaylandSupport::hasSessionLock())
        return {};
    // Las versiones antiguas de estos programas tenían un modo layer-shell.
    // Admitir solo versiones cuya implementación exige ext-session-lock.
    const struct { QString name; QVersionNumber minimum; } candidates[] = {
        {"swaylock", QVersionNumber(1, 8)}, {"gtklock", QVersionNumber(4, 0)}
    };
    for (const auto &candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(candidate.name);
        if (path.isEmpty())
            continue;
        QProcess probe;
        probe.setProcessChannelMode(QProcess::MergedChannels);
        probe.start(path, {"--version"});
        if (!probe.waitForFinished(1000) || probe.exitCode() != 0)
            continue;
        const auto match = QRegularExpression(R"((\d+\.\d+(?:\.\d+)?))")
            .match(QString::fromUtf8(probe.readAll()));
        if (match.hasMatch() && QVersionNumber::fromString(match.captured(1)) >= candidate.minimum)
            return path;
    }
    return {};
}
