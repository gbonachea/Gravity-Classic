#include <QApplication>
#include <QIcon>

#include "stellarwimconfigwidget.h"
#include "stellarui.h"

static bool isStellarGravitySession()
{
    const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP")
                                     .split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &desktop : desktops) {
        if (desktop.compare(QLatin1String("Stellar-Gravity"), Qt::CaseInsensitive) == 0
            || desktop.compare(QLatin1String("Gravity"), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("gravity-classic-wim-settings"));
    QApplication::setApplicationDisplayName(
        QStringLiteral("Stellar WiM Settings"));
    QApplication::setOrganizationName(QStringLiteral("Stellar"));

    if (isStellarGravitySession()) {
        Stellar::Ui::applyApplicationStyle();
        app.setStyleSheet(Stellar::Ui::dialogStyleSheet());
    }

    StellarWimConfigWidget widget;
    if (isStellarGravitySession()) {
        widget.setObjectName(QStringLiteral("dialogRoot"));
    }
    widget.setWindowIcon(QIcon::fromTheme(
        QStringLiteral("preferences-system-windows")));
    widget.setWindowTitle(QStringLiteral("Stellar WiM Settings"));
    widget.resize(760, 640);
    widget.show();

    return app.exec();
}
