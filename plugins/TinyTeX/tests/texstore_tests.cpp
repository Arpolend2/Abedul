#include "texstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TexStoreTests : public QObject
{
    Q_OBJECT

private slots:
    void atomicInstallation();
    void cleansUpFailedManifestCommit();
};

void TexStoreTests::atomicInstallation()
{
    const QString directory = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_ARCHIVES"));
    if (directory.isEmpty())
        QSKIP("No test archives supplied");
    QFile input(directory + QStringLiteral("/braket.tar.xz"));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const QByteArray archive = input.readAll();
    TexCatalog::Package package;
    package.name = QStringLiteral("braket");
    package.archiveSize = archive.size();
    package.archiveSha512 = QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex();
    QTemporaryDir directoryStore;
    QVERIFY(directoryStore.isValid());
    QString error;
    {
        TexStore store(directoryStore.path());
        QVERIFY2(store.load(&error), qPrintable(error));
        QVERIFY(store.begin(&error));
        QVERIFY2(store.add(package, archive, &error), qPrintable(error));
        QVERIFY(store.installed().isEmpty());
    }
    QVERIFY(!QFile::exists(directoryStore.path() + QStringLiteral("/installed.json")));
    {
        TexStore store(directoryStore.path());
        QVERIFY(store.load(&error));
        QVERIFY(store.begin(&error));
        QVERIFY2(store.add(package, archive, &error), qPrintable(error));
        QVERIFY2(store.commit(&error), qPrintable(error));
        QVERIFY(store.installed().contains(QStringLiteral("braket")));
    }
    {
        TexStore store(directoryStore.path());
        QVERIFY2(store.load(&error), qPrintable(error));
        QVERIFY(store.installed().contains(QStringLiteral("braket")));
        QVERIFY(store.texmfHome().contains(QStringLiteral("tx-")));
        QVERIFY(store.texmfHome(QStringLiteral("/bundled/fonts")).startsWith(QStringLiteral("{/bundled/fonts,")));
        QVERIFY(store.begin(&error));
        QVERIFY(!store.add(package, archive, &error));
    }
}

void TexStoreTests::cleansUpFailedManifestCommit()
{
    const QString directory = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_ARCHIVES"));
    if (directory.isEmpty())
        QSKIP("No test archives supplied");
    QFile input(directory + QStringLiteral("/braket.tar.xz"));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const QByteArray archive = input.readAll();
    TexCatalog::Package package;
    package.name = QStringLiteral("braket");
    package.archiveSize = archive.size();
    package.archiveSha512 = QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex();
    QTemporaryDir directoryStore;
    QVERIFY(directoryStore.isValid());
    QString error;
    TexStore store(directoryStore.path());
    QVERIFY(store.load(&error));
    QVERIFY(store.begin(&error));
    QVERIFY2(store.add(package, archive, &error), qPrintable(error));
    QVERIFY(QDir().mkdir(directoryStore.path() + QStringLiteral("/installed.json")));
    QVERIFY(!store.commit(&error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QDir(directoryStore.path()).entryList(QStringList() << QStringLiteral("tx-*"),
                                                 QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

QTEST_GUILESS_MAIN(TexStoreTests)
#include "texstore_tests.moc"
