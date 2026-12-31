#include "notificationserver.h"

#include <QCoreApplication>
#include <QDebug>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("gravity-classic-notifications"));
    app.setOrganizationName(QStringLiteral("GravityClassic"));
    app.setOrganizationDomain(QStringLiteral("gravity"));

    NotificationServer server;
    if (!server.start()) {
        return 0;
    }

    return app.exec();
}
