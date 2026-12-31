#include "../src/common/desktopfileactions.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

class DesktopFileActionsTest : public QObject
{
    Q_OBJECT

private slots:
    void copyMultiplePaths();
    void cutMultiplePaths();
    void invalidPathIsRejected();
};

static bool writeFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write("contenido") > 0;
}

void DesktopFileActionsTest::copyMultiplePaths()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("desktop"))));
    const QString first = root.filePath(QStringLiteral("desktop/uno.txt"));
    const QString second = root.filePath(QStringLiteral("desktop/dos.txt"));
    QVERIFY(writeFile(first));
    QVERIFY(writeFile(second));

    QGuiApplication::clipboard()->clear();
    DesktopFileActions actions;
    QVERIFY(actions.copyPaths({first, second}));
    QVERIFY(actions.canPaste());

    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    QVERIFY(mime != nullptr);
    const QList<QUrl> urls = mime->urls();
    QCOMPARE(urls.size(), 2);
    const QSet<QString> paths{urls.at(0).toLocalFile(), urls.at(1).toLocalFile()};
    QVERIFY(paths.contains(QFileInfo(first).absoluteFilePath()));
    QVERIFY(paths.contains(QFileInfo(second).absoluteFilePath()));

    const QByteArray gnome = mime->data(QStringLiteral("x-special/gnome-copied-files"));
    QVERIFY(gnome.startsWith("copy\n"));
    QVERIFY(gnome.contains(QUrl::fromLocalFile(first).toEncoded()));
    QVERIFY(gnome.contains(QUrl::fromLocalFile(second).toEncoded()));
}

void DesktopFileActionsTest::cutMultiplePaths()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString first = root.filePath(QStringLiteral("uno.txt"));
    const QString second = root.filePath(QStringLiteral("dos.txt"));
    QVERIFY(writeFile(first));
    QVERIFY(writeFile(second));

    DesktopFileActions actions;
    QVERIFY(actions.cutPaths({first, second}));
    QVERIFY(actions.canPaste());

    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    QVERIFY(mime != nullptr);
    const QByteArray gnome = mime->data(QStringLiteral("x-special/gnome-copied-files"));
    QVERIFY(gnome.startsWith("cut\n"));
    QCOMPARE(mime->urls().size(), 2);
}

void DesktopFileActionsTest::invalidPathIsRejected()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString real = root.filePath(QStringLiteral("real.txt"));
    QVERIFY(writeFile(real));

    DesktopFileActions emptyActions;
    QGuiApplication::clipboard()->clear();
    QVERIFY(!emptyActions.copyPaths({root.filePath(QStringLiteral("no-existe.txt"))}));

    DesktopFileActions actions;
    QVERIFY(actions.copyPaths({real}));
    const QList<QUrl> before = QGuiApplication::clipboard()->mimeData()->urls();

    // Una ruta inválida se ignora: no sustituye una selección válida previa.
    QVERIFY(!actions.copyPaths({root.filePath(QStringLiteral("no-existe.txt"))}));
    QVERIFY(actions.canPaste());
    QCOMPARE(QGuiApplication::clipboard()->mimeData()->urls(), before);
}

QTEST_MAIN(DesktopFileActionsTest)
#include "test_desktopfileactions.moc"
