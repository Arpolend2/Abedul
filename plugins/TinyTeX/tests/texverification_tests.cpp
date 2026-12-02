#include "texverification.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TexVerificationTests : public QObject
{
    Q_OBJECT

private slots:
    void realSignature();
};

void TexVerificationTests::realSignature()
{
    const QString directory = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_VERIFY_DIR"));
    if (directory.isEmpty())
        QSKIP("No signed TeX Live catalog supplied");
    QFile file(directory + QStringLiteral("/texlive.tlpdb"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray catalog = file.readAll();
    const QString verifier = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_GPGV"));
    const QString keyring = directory + QStringLiteral("/pubring.gpg");
    const QString signature = directory + QStringLiteral("/texlive.tlpdb.sha512.asc");
    const QString checksum = directory + QStringLiteral("/texlive.tlpdb.sha512");
    QString error;
    QVERIFY2(TexVerification::verifyCatalog(QString(), QString(), QString(), verifier,
                                            keyring, signature, checksum, catalog, &error),
             qPrintable(error));
    QByteArray altered = catalog;
    altered[0] = altered.at(0) == 'x' ? 'y' : 'x';
    QVERIFY(!TexVerification::verifyCatalog(QString(), QString(), QString(), verifier,
                                            keyring, signature, checksum, altered, &error));
    QVERIFY(error.contains(QStringLiteral("checksum")));
    QFile originalSignature(signature);
    QVERIFY(originalSignature.open(QIODevice::ReadOnly));
    QByteArray forgedSignature = originalSignature.readAll();
    const int body = forgedSignature.indexOf("\n\n");
    QVERIFY(body >= 0 && body + 2 < forgedSignature.size());
    forgedSignature[body + 2] = forgedSignature.at(body + 2) == 'A' ? 'B' : 'A';
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString forgedPath = temporary.path() + QStringLiteral("/forged.asc");
    QFile forgedFile(forgedPath);
    QVERIFY(forgedFile.open(QIODevice::WriteOnly));
    QCOMPARE(forgedFile.write(forgedSignature), qint64(forgedSignature.size()));
    forgedFile.close();
    QVERIFY(!TexVerification::verifyCatalog(QString(), QString(), QString(), verifier,
                                            keyring, forgedPath, checksum, catalog, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!TexVerification::verifyCatalog(QString(), QString(), QString(),
                                             QStringLiteral("/nonexistent/gpgv"), keyring,
                                             signature, checksum, catalog, &error));
    QVERIFY(error.contains(QStringLiteral("unavailable")));
}

QTEST_GUILESS_MAIN(TexVerificationTests)
#include "texverification_tests.moc"
