#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace Stellar
{

/*!
 * Copia todas las claves de un archivo de configuración anterior.
 * Devuelve true si encontró alguna clave.
 */
inline bool copyLegacySettings(const QString &legacyName, QSettings &settings)
{
    QSettings legacy(QStringLiteral("Stellar"), legacyName);
    const QStringList keys = legacy.allKeys();
    if (keys.isEmpty()) {
        return false;
    }

    for (const QString &key : keys) {
        const QVariant value = legacy.value(key);
        if (value.isValid()) {
            settings.setValue(key, value);
        }
    }
    settings.sync();
    return true;
}

/*!
 * Migra la configuración compartida de versiones anteriores.
 *
 * Las versiones previas guardaban panel, menú, widgets y fondo en
 * ~/.config/Stellar/StellarGravity.conf y, antes aún, en
 * ~/.config/Stellar/StellarShell.conf. Gravity usa
 * ~/.config/Stellar/Gravity.conf; si ese archivo todavía está vacío se copian
 * las claves del primero que exista para no perder los ajustes al actualizar.
 */
inline void migrateLegacyShellSettings(QSettings &settings)
{
    if (!settings.allKeys().isEmpty()) {
        return;
    }

    if (copyLegacySettings(QStringLiteral("StellarGravity"), settings)) {
        return;
    }
    copyLegacySettings(QStringLiteral("StellarShell"), settings);
}

} // namespace Stellar
