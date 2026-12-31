// =============================================================================
// gravity — binario del panel
//
// El menú Inicio es ahora GravityMenu, un proceso independiente con su propio
// socket (`gravity-classic-menu-<uid>`). Este binario solo ejecuta el panel:
//
//   gravity --panel        (o argv[0] = stellar-panel)
//   gravity --ipc <cmd>    cliente del socket de GravityMenu
// =============================================================================

#include "modes.h"
#include "menuipc.h"

#include <QApplication>
#include <QCoreApplication>
#include <QString>

#include <cstdio>
#include <vector>

namespace
{

enum class Mode {
    None,
    Panel,
    Ipc,
};

QString baseName(const char *arg0)
{
    const QString path = QString::fromLocal8Bit(arg0 ? arg0 : "");
    return path.section(QLatin1Char('/'), -1);
}

Mode modeFromName(const QString &name)
{
    if (name == QLatin1String("gravity-classic-panel")) {
        return Mode::Panel;
    }
    if (name == QLatin1String("stellar-ipc")) {
        return Mode::Ipc;
    }
    return Mode::None;
}

void printUsage(const char *arg0)
{
    std::fprintf(stderr,
                 "Uso: %s [--panel|--ipc <comando>]\n\n"
                 "  --panel          Ejecuta el panel (como argv[0] = stellar-panel).\n"
                 "  --ipc <comando>  Envía toggle|show|hide|quit a GravityMenu.\n",
                 arg0 ? arg0 : "gravity");
}

} // namespace

int main(int argc, char *argv[])
{
    Mode mode = modeFromName(baseName(argc > 0 ? argv[0] : nullptr));
    QString ipcCommand;

    // Se reconstruye argv sin los modificadores propios para que Qt no los vea.
    std::vector<char *> qtArgs;
    qtArgs.reserve(static_cast<size_t>(argc));
    if (argc > 0) {
        qtArgs.push_back(argv[0]);
    }

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--panel")) {
            mode = Mode::Panel;
        } else if (arg == QLatin1String("--ipc")) {
            mode = Mode::Ipc;
            if (i + 1 < argc) {
                ipcCommand = QString::fromLocal8Bit(argv[++i]);
            }
        } else if (arg == QLatin1String("--help") || arg == QLatin1String("-h")) {
            printUsage(argv[0]);
            return 0;
        } else {
            qtArgs.push_back(argv[i]);
        }
    }

    int qtArgc = static_cast<int>(qtArgs.size());
    qtArgs.push_back(nullptr); // argv[argc] is required to be null.
    char **qtArgv = qtArgs.data();

    if (mode == Mode::Ipc) {
        if (ipcCommand.isEmpty()) {
            printUsage(argv[0]);
            return 2;
        }

        QCoreApplication app(qtArgc, qtArgv);
        if (!menuSendCommand(ipcCommand.toLatin1())) {
            std::fprintf(stderr,
                         "gravity: no se pudo enviar '%s' a GravityMenu (socket %s)\n",
                         qPrintable(ipcCommand), qPrintable(menuSocketName()));
            return 1;
        }
        return 0;
    }

    if (mode == Mode::None) {
        printUsage(argv[0]);
        return 2;
    }

    // El panel usa Qt Widgets, así que la aplicación debe ser QApplication.
    QApplication app(qtArgc, qtArgv);

    return runPanel();
}
