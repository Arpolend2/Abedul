#include "texcatalog.h"

#include <QFile>
#include <QtTest>

class TexCatalogTests : public QObject
{
    Q_OBJECT

private:
    QByteArray catalog() const;

private slots:
    void resolvesDependencies();
    void rejectsInvalidMetadata();
    void refusesAmbiguousFiles();
    void realCatalog();
};

QByteArray TexCatalogTests::catalog() const
{
    const QByteArray hash(128, 'a');
    return QByteArray("name 00texlive.config\ncategory TLCore\ndepend release/2026\n\n"
                      "name braket\ncategory Package\ndepend helper\ncontainersize 2012\n"
                      "containerchecksum ") + hash + QByteArray("\nrunfiles size=1\n"
                      " RELOC/tex/latex/braket/braket.sty\n\n"
                      "name helper\ncategory Package\ncontainersize 10\ncontainerchecksum ")
            + hash + QByteArray("\nrunfiles size=1\n RELOC/tex/latex/helper/helper.sty\n");
}

void TexCatalogTests::resolvesDependencies()
{
    TexCatalog index;
    QString error;
    QVERIFY2(index.load(catalog(), &error), qPrintable(error));
    QList<TexCatalog::Package> result;
    QVERIFY2(index.resolveFile(QStringLiteral("braket.sty"), {}, &result, &error), qPrintable(error));
    QCOMPARE(result.size(), 2);
    QCOMPARE(result.at(0).name, QStringLiteral("helper"));
    QCOMPARE(result.at(1).name, QStringLiteral("braket"));
    QCOMPARE(result.at(1).archiveSize, qint64(2012));
    QVERIFY2(index.resolveFile(QStringLiteral("braket.sty"), {QStringLiteral("helper")}, &result, &error),
             qPrintable(error));
    QCOMPARE(result.size(), 1);
    QCOMPARE(result.first().name, QStringLiteral("braket"));
}

void TexCatalogTests::rejectsInvalidMetadata()
{
    TexCatalog index;
    QString error;
    QList<TexCatalog::Package> result;
    QVERIFY(!index.load(QByteArray("name 00texlive.config\ndepend release/2025\n"), &error));
    QVERIFY(!error.isEmpty());
    QByteArray bad = catalog();
    bad.replace("containersize 2012", "containersize 999999999");
    QVERIFY(index.load(bad, &error));
    QVERIFY(!index.resolveFile(QStringLiteral("braket.sty"), {}, &result, &error));
    QVERIFY(result.isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(!index.resolveFile(QStringLiteral("../braket.sty"), {}, &result, &error));
    bad = catalog();
    bad.replace("name helper\ncategory Package\n", "name helper\ncategory Package\ndepend braket\n");
    QVERIFY(index.load(bad, &error));
    QVERIFY(!index.resolveFile(QStringLiteral("braket.sty"), {}, &result, &error));
    QVERIFY(error.contains(QStringLiteral("cycle")));
}

void TexCatalogTests::refusesAmbiguousFiles()
{
    TexCatalog index;
    QString error;
    const QByteArray duplicate = catalog() + QByteArray("\nname other\ncategory Package\ncontainersize 1\n"
        "containerchecksum ") + QByteArray(128, 'b') + QByteArray("\nrunfiles size=1\n"
        " RELOC/tex/latex/other/braket.sty\n");
    QVERIFY(index.load(duplicate, &error));
    QList<TexCatalog::Package> result;
    QVERIFY(!index.resolveFile(QStringLiteral("braket.sty"), {}, &result, &error));
    QVERIFY(error.contains(QStringLiteral("Multiple")));
}

void TexCatalogTests::realCatalog()
{
    const QString path = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TLPDB"));
    if (path.isEmpty())
        QSKIP("No TeX Live catalog supplied");
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    TexCatalog index;
    QString error;
    QVERIFY2(index.load(file.readAll(), &error), qPrintable(error));
    QList<TexCatalog::Package> result;
    QVERIFY2(index.resolveFile(QStringLiteral("braket.sty"), {}, &result, &error), qPrintable(error));
    QCOMPARE(result.last().name, QStringLiteral("braket"));
    QVERIFY2(index.resolveFile(QStringLiteral("biblatex.sty"), {}, &result, &error), qPrintable(error));
    QCOMPARE(result.last().name, QStringLiteral("biblatex"));
}

QTEST_GUILESS_MAIN(TexCatalogTests)
#include "texcatalog_tests.moc"
