// ============================================================================
//  stellar-settings — interfaz pública
//  ---------------------------------------------------------------------------
//  El diálogo de configuración se ofrece a dos anfitriones:
//    · el escritorio (stellarbox-windesktop), con las páginas del gestor de
//      escritorio (Apariencia, Desktop y Widget);
//    · la aplicación independiente stellar-settings, con todas las páginas.
// ============================================================================
#pragma once

#include <QDialog>
#include <QString>

#include <functional>

struct AppSettings;

// Conjunto de páginas que muestra el diálogo.
enum class StellarSettingsMode {
    DesktopManager,   // Apariencia · Desktop · Widget (configuración del escritorio)
    System            // todas las páginas (configuración del sistema)
};

namespace StellarSettings {

// Función que aplica la configuración al entorno (vistas del escritorio,
// recursos X, GTK, KWin…). La instala el anfitrión antes de mostrar el diálogo.
using ApplyFunction = std::function<void(const AppSettings &)>;

void setApplyFunction(ApplyFunction fn);
void applyToEnvironment(const AppSettings &s);

}   // namespace StellarSettings

// Crea el diálogo de configuración. Sin padre es una ventana de nivel superior
// (cerrarlo con el gestor de ventanas no afecta a la sesión). Lo destruye quien
// lo llama.
QDialog *stellarCreateSettingsDialog(const QString &wallpaperFilePath,
                                     StellarSettingsMode mode,
                                     QWidget *parent = nullptr);
