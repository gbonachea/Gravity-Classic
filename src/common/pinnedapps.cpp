#include "pinnedapps.h"

#include "classicapproles.h"
#include "classicconfig.h"
#include "desktopentrymodel.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSet>
#include <algorithm>

namespace
{
constexpr auto key = "panel/pinnedApps";

DesktopEntry resolve(const QString &spec)
{
    const QString id = spec.trimmed();
    if (id.isEmpty())
        return {};
    auto &index = DesktopEntryIndex::instance();
    if (const auto *entry = index.findByDesktopFile(id))
        return *entry;
    if (const auto *entry = index.findByAppId(id))
        return *entry;
    return QFileInfo(id).isFile() ? parseDesktopFile(id) : DesktopEntry{};
}

QStringList pinnedSpecs(const QSettings &settings)
{
    if (settings.contains(key))
        return settings.value(key).toStringList();

    QStringList defaults;
    for (int role : {1, 0, 5, 2}) {
        for (const QString &id : classicAppRoles[role].desktopIds) {
            const auto entry = resolve(id);
            if (isValidApplication(entry)) {
                defaults.append(entry.sourceFile);
                break;
            }
        }
    }
    return defaults;
}
}

QVector<DesktopEntry> resolvePinnedApps()
{
    QVector<DesktopEntry> result;
    QSet<QString> seen;
    auto settings = GravityClassic::settings();
    settings.sync();
    for (const QString &spec : pinnedSpecs(settings)) {
        const auto entry = resolve(spec);
        if (isValidApplication(entry) && !entry.sourceFile.isEmpty()
            && !seen.contains(entry.sourceFile)) {
            seen.insert(entry.sourceFile);
            result.append(entry);
        }
    }
    return result;
}

bool isPanelAppPinned(const QString &desktopId)
{
    const auto target = resolve(desktopId);
    if (target.sourceFile.isEmpty())
        return false;
    const auto pins = resolvePinnedApps();
    return std::any_of(pins.cbegin(), pins.cend(), [&](const auto &pin) {
        return pin.sourceFile == target.sourceFile;
    });
}

bool setPanelAppPinned(const QString &desktopId, bool pinned)
{
    const auto target = resolve(desktopId);
    if (!isValidApplication(target) || target.sourceFile.isEmpty())
        return false;

    auto settings = GravityClassic::settings();
    if (!QDir().mkpath(QFileInfo(settings.fileName()).absolutePath()))
        return false;
    QLockFile lock(settings.fileName() + QStringLiteral(".pins.lock"));
    if (!lock.tryLock(200))
        return false;
    settings.sync();
    auto specs = pinnedSpecs(settings);
    const auto matches = [&](const QString &spec) {
        return resolve(spec).sourceFile == target.sourceFile;
    };
    if (pinned) {
        if (!std::any_of(specs.cbegin(), specs.cend(), matches))
            specs.append(desktopId);
    } else {
        specs.removeIf(matches);
    }
    settings.setValue(key, specs);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool movePanelAppPinned(const QString &desktopId, const QString &targetId, bool after)
{
    const auto source = resolve(desktopId);
    const auto target = resolve(targetId);
    if (source.sourceFile.isEmpty() || target.sourceFile.isEmpty())
        return false;
    if (source.sourceFile == target.sourceFile)
        return true;

    auto settings = GravityClassic::settings();
    if (!QDir().mkpath(QFileInfo(settings.fileName()).absolutePath()))
        return false;
    QLockFile lock(settings.fileName() + QStringLiteral(".pins.lock"));
    if (!lock.tryLock(200))
        return false;
    settings.sync();
    auto specs = pinnedSpecs(settings);
    int sourceIndex = -1;
    int targetIndex = -1;
    for (int i = 0; i < specs.size(); ++i) {
        const QString path = resolve(specs.at(i)).sourceFile;
        if (path == source.sourceFile && sourceIndex < 0)
            sourceIndex = i;
        if (path == target.sourceFile && targetIndex < 0)
            targetIndex = i;
    }
    if (sourceIndex < 0 || targetIndex < 0)
        return false;
    const QString item = specs.takeAt(sourceIndex);
    if (sourceIndex < targetIndex)
        --targetIndex;
    specs.insert(targetIndex + (after ? 1 : 0), item);
    settings.setValue(key, specs);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
