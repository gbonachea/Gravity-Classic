#pragma once

#include <QString>
#include <QVector>

struct DesktopEntry;

QVector<DesktopEntry> resolvePinnedApps();
bool isPanelAppPinned(const QString &desktopId);
bool setPanelAppPinned(const QString &desktopId, bool pinned);
bool movePanelAppPinned(const QString &desktopId, const QString &targetId, bool after);
