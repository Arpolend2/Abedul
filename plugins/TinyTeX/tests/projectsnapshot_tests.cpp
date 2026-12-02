#include "projectsnapshot.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtTest>

class ProjectSnapshotTests : public QObject
{
    Q_OBJECT

private slots:
    void stagesFilesAndCleansUp();
    void rejectsUnsafeSnapshots();
    void enforcesLimits();
};

void ProjectSnapshotTests::stagesFilesAndCleansUp()
{
    QString source;
    {
        ProjectSnapshot snapshot;
        QString error;
        const ProjectSnapshot::Files files{
            {QStringLiteral("main.tex"), QByteArray("main")},
            {QStringLiteral("chapters/one.tex"), QByteArray("chapter")}
        };
        QVERIFY2(snapshot.prepare(QStringLiteral("main.tex"), files, &error), qPrintable(error));
        source = snapshot.sourceDirectory();
        QFile file(QDir(source).filePath(QStringLiteral("chapters/one.tex")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("chapter"));
        QVERIFY(!snapshot.prepare(QStringLiteral("main.tex"), files, &error));
    }
    QVERIFY(!QFileInfo::exists(source));
}

void ProjectSnapshotTests::rejectsUnsafeSnapshots()
{
    QString error;
    ProjectSnapshot::Files files{{QStringLiteral("main.tex"), QByteArray("main")}};
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("../main.tex"), files, &error));
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("missing.tex"), files, &error));
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("-shell-escape.tex"),
                                      {{QStringLiteral("-shell-escape.tex"), QByteArray()}}, &error));
    files.insert(QStringLiteral("chapter/../secret"), QByteArray());
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
    files.remove(QStringLiteral("chapter/../secret"));
    files.insert(QStringLiteral("chapter/\nname"), QByteArray());
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
    files.remove(QStringLiteral("chapter/\nname"));
    files.insert(QStringLiteral("A"), QByteArray());
    files.insert(QStringLiteral("a/b.tex"), QByteArray());
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
}

void ProjectSnapshotTests::enforcesLimits()
{
    QString error;
    ProjectSnapshot::Files files{{QStringLiteral("main.tex"), QByteArray(8 * 1024 * 1024, 'x')}};
    QVERIFY(ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
    files.insert(QStringLiteral("other"), QByteArray("x"));
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
    files.clear();
    files.insert(QStringLiteral("main.tex"), QByteArray());
    for (int i = 0; i < 512; ++i)
        files.insert(QString::number(i), QByteArray());
    QVERIFY(!ProjectSnapshot::validate(QStringLiteral("main.tex"), files, &error));
}

QTEST_APPLESS_MAIN(ProjectSnapshotTests)
#include "projectsnapshot_tests.moc"
