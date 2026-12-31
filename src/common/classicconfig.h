#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>

/*!
 * Configuración exclusiva del fork Gravity Classic.
 *
 * El perfil original (Stellar/Gravity) nunca se abre para escritura: solo se
 * lee cuando el usuario pide explícitamente importar sus preferencias con
 * GRAVITY_CLASSIC_IMPORT_ORIGINAL=1. El sufijo -v1 permite migraciones
 * futuras sin sobrescribir perfiles anteriores del fork.
 */
namespace GravityClassic
{
inline constexpr const char *Organization = "GravityClassic";
inline constexpr const char *Application = "GravityClassic-v1";

inline QSettings settings()
{
    return QSettings(QString::fromLatin1(Organization),
                     QString::fromLatin1(Application));
}

/*!
 * Importa una sola vez las preferencias del shell original al perfil del fork.
 * Devuelve true cuando se copiaron claves. No crea ni modifica el archivo
 * original y no hace nada si el perfil del fork ya contiene preferencias.
 */
inline bool importOriginalPreferencesOnce()
{
    QSettings fork = settings();
    if (!fork.allKeys().isEmpty())
        return false;
    if (qEnvironmentVariable("GRAVITY_CLASSIC_IMPORT_ORIGINAL") != QLatin1String("1"))
        return false;

    QSettings original(QStringLiteral("Stellar"), QStringLiteral("Gravity"));
    const QStringList keys = original.allKeys();
    for (const QString &key : keys) {
        const QVariant value = original.value(key);
        if (value.isValid())
            fork.setValue(key, value);
    }
    fork.sync();
    return !keys.isEmpty();
}

} // namespace GravityClassic
