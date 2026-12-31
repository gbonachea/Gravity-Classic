#include "../src/common/stellaripcclient.h"

#include <QByteArray>
#include <QTemporaryDir>
#include <QtTest>

class IpcPrefixesTest : public QObject
{
    Q_OBJECT

private slots:
    void wimSocketUsesGravityClassicPrefix();
    void overrideIsRespected();
};

void IpcPrefixesTest::wimSocketUsesGravityClassicPrefix()
{
    QTemporaryDir runtime;
    QVERIFY(runtime.isValid());

    const QByteArray oldRuntime = qgetenv("XDG_RUNTIME_DIR");
    const QByteArray oldDisplay = qgetenv("WAYLAND_DISPLAY");
    const QByteArray oldOverride = qgetenv("STELLAR_WIM_IPC_SOCKET");

    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    qputenv("WAYLAND_DISPLAY", "wayland-0");
    qunsetenv("STELLAR_WIM_IPC_SOCKET");

    QCOMPARE(StellarIpcClient::socketPath(),
             runtime.path() + QStringLiteral("/gravity-classic-wim-wayland-0.sock"));
    QVERIFY(!StellarIpcClient::available());

    qputenv("WAYLAND_DISPLAY", "../invalid:name");
    QCOMPARE(StellarIpcClient::socketPath(),
             runtime.path() + QStringLiteral("/gravity-classic-wim-invalidname.sock"));

    qunsetenv("WAYLAND_DISPLAY");
    QCOMPARE(StellarIpcClient::socketPath(),
             runtime.path() + QStringLiteral("/gravity-classic-wim-default.sock"));

    qunsetenv("XDG_RUNTIME_DIR");
    QVERIFY(StellarIpcClient::socketPath().isEmpty());

    if (!oldRuntime.isEmpty())
        qputenv("XDG_RUNTIME_DIR", oldRuntime);
    else
        qunsetenv("XDG_RUNTIME_DIR");
    if (!oldDisplay.isEmpty())
        qputenv("WAYLAND_DISPLAY", oldDisplay);
    else
        qunsetenv("WAYLAND_DISPLAY");
    if (!oldOverride.isEmpty())
        qputenv("STELLAR_WIM_IPC_SOCKET", oldOverride);
    else
        qunsetenv("STELLAR_WIM_IPC_SOCKET");
}

void IpcPrefixesTest::overrideIsRespected()
{
    const QByteArray oldOverride = qgetenv("STELLAR_WIM_IPC_SOCKET");
    qputenv("STELLAR_WIM_IPC_SOCKET", "/tmp/gravity-classic-custom.sock");
    QCOMPARE(StellarIpcClient::socketPath(), QStringLiteral("/tmp/gravity-classic-custom.sock"));

    if (!oldOverride.isEmpty())
        qputenv("STELLAR_WIM_IPC_SOCKET", oldOverride);
    else
        qunsetenv("STELLAR_WIM_IPC_SOCKET");
}

QTEST_MAIN(IpcPrefixesTest)
#include "test_ipcprefixes.moc"
