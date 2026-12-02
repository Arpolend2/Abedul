#include "texarchive.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TexArchiveTests : public QObject
{
    Q_OBJECT

private slots:
    void checksArchiveDigestWithoutExtraction();
    void extractsAndRejectsUnsafeArchives();
};

void TexArchiveTests::checksArchiveDigestWithoutExtraction()
{
    const QByteArray archive = QByteArrayLiteral("package archive bytes");
    TexCatalog::Package package;
    package.name = QStringLiteral("example");
    package.archiveSize = archive.size();
    package.archiveSha512 = QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex();
    QString error;

    QVERIFY2(TexArchive::verify(archive, package, &error), qPrintable(error));
    QVERIFY(!TexArchive::verify(archive + 'x', package, &error));
    QVERIFY(error.contains(QStringLiteral("checksum")));
    package.archiveSha512 = QByteArray(128, '0');
    QVERIFY(!TexArchive::verify(archive, package, &error));
    QVERIFY(error.contains(QStringLiteral("checksum")));
}

void TexArchiveTests::extractsAndRejectsUnsafeArchives()
{
    const QString directory = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_ARCHIVES"));
    if (directory.isEmpty())
        QSKIP("No test archives supplied");
    const QStringList names{QStringLiteral("braket"), QStringLiteral("biblatex"),
                            QStringLiteral("traversal"), QStringLiteral("symlink")};
    for (const QString &name : names) {
        QFile input(directory + QLatin1Char('/') + name + QStringLiteral(".tar.xz"));
        QVERIFY2(input.open(QIODevice::ReadOnly), qPrintable(input.fileName()));
        QByteArray bytes = input.readAll();
        TexCatalog::Package package;
        package.name = name;
        package.archiveSize = bytes.size();
        package.archiveSha512 = QCryptographicHash::hash(bytes, QCryptographicHash::Sha512).toHex();
        QTemporaryDir output;
        QVERIFY(output.isValid());
        QString error;
        QVERIFY2(TexArchive::verify(bytes, package, &error), qPrintable(error));
        const bool ok = TexArchive::extract(bytes, package, output.path(), &error);
        const bool safe = name == QStringLiteral("braket") || name == QStringLiteral("biblatex");
        QCOMPARE(ok, safe);
        if (safe) {
            const QString sty = output.path() + QStringLiteral("/tex/latex/") + name
                    + QLatin1Char('/') + name + QStringLiteral(".sty");
            QVERIFY2(QFile::exists(sty), qPrintable(sty));
            QTemporaryDir other;
            QVERIFY(other.isValid());
            bytes[bytes.size() / 2] = bytes.at(bytes.size() / 2) ^ 1;
            QVERIFY(!TexArchive::verify(bytes, package, &error));
            QVERIFY(error.contains(QStringLiteral("checksum")));
            QVERIFY(!TexArchive::extract(bytes, package, other.path(), &error));
            QVERIFY(error.contains(QStringLiteral("checksum")));
        } else {
            QVERIFY(!error.isEmpty());
        }
    }
}

QTEST_GUILESS_MAIN(TexArchiveTests)
#include "texarchive_tests.moc"
