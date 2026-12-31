#include "sessionlocker.h"
#include <QCoreApplication>
#include <QDebug>
#include <QProcess>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString program = sessionLockerProgram();
    if (program.isEmpty()) {
        qWarning("Bloqueo no disponible: se requiere ext-session-lock y swaylock >= 1.8 o gtklock >= 4.");
        return 1;
    }
    // El compositor arbitra la propiedad del bloqueo. El proceso externo
    // conserva la sesión hasta autenticar, aunque termine el panel.
    const int result = QProcess::execute(program, {});
    return result < 0 ? 1 : result;
}
