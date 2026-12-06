#include "typstclient.h"
#include "tinytexclient.h"
#include "localprojectclient.h"
#include "localprojects.h"
#include "latexhighlighter.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>
#include <cstdio>

class FakeTypst : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.typst")
public:
    explicit FakeTypst(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    QString root;
    QMap<QString, QByteArray> files;
    bool success = true;
    bool invalidPdf = false;
    bool delayReply = false;
    QString diagnostics = QStringLiteral("diagnostic");
    QString response = QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[\"typst\"],\"offline\":true}");
    QString progressOwner;
public slots:
    QString Probe() const {
        return response;
    }
    QString GetPackageProgress(const QDBusMessage &request, QString &package, QString &detail,
                               quint64 &downloaded, quint64 &total) const {
        const bool active = !progressOwner.isEmpty() && request.service() == progressOwner;
        package = active ? QStringLiteral("example:1.0.0") : QString();
        detail.clear();
        downloaded = active ? 25 : 0;
        total = active ? 100 : 0;
        return active ? QStringLiteral("downloading") : QString();
    }
    bool Compile(const QString &requestedRoot, const QMap<QString, QByteArray> &requestedFiles,
                 const QDBusMessage &request, QByteArray &pdf, QString &log, QString &error) {
        root = requestedRoot;
        files = requestedFiles;
        if (delayReply) {
            request.setDelayedReply(true);
            progressOwner = request.service();
            QTimer::singleShot(1200, this, [this, request] {
                progressOwner.clear();
                if (!QDBusConnection::sessionBus().send(
                        request.createReply(QVariantList{true, QByteArray("%PDF-test"), diagnostics, QString()})))
                    qFatal("Could not send compilation reply");
            });
            return false;
        }
        log = diagnostics;
        if (!success) {
            error = QStringLiteral("compile");
            return false;
        }
        pdf = invalidPdf ? QByteArray("not a PDF") : QByteArray("%PDF-test");
        return true;
    }
signals:
    void PackageStatus(const QString &state, const QString &packageName, const QString &detail,
                       qulonglong downloaded, qulonglong total);
};

class TypstClientTests : public QObject
{
    Q_OBJECT
private slots:
    void compilation();
    void highlighting();
    void progressDuringRemoteCompile();
};

void TypstClientTests::compilation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createTypedProject(QStringLiteral("Typst"), QStringLiteral("typst")));
    QVERIFY(projects.createProject(QStringLiteral("TeX")));
    TinyTeXClient tiny(&projects);
    TypstClient typst(&projects);
    LocalProjectClient editor(&projects, &tiny);
    editor.setTypstClient(&typst);
    QObject object;
    FakeTypst fake(&object);
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerObject(QStringLiteral("/ru/abedul/typst"), &object,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.abedul.typst")));
    fake.response = QStringLiteral("{\"protocol\":1,\"ready\":false,\"reason\":\"runtime missing\",\"engines\":[]}");
    typst.probe();
    QTRY_VERIFY(!typst.busy());
    QVERIFY(!typst.ready());
    QCOMPARE(typst.error(), QStringLiteral("runtime missing"));
    fake.response = QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[\"typst\"],\"offline\":true}");
    typst.probe();
    QTRY_VERIFY(!typst.busy());
    QVERIFY2(typst.ready(), qPrintable(typst.error()));
    editor.openMainProjectSource(QStringLiteral("Typst"));
    QCOMPARE(editor.sourcePath(), QStringLiteral("main.typ"));
    editor.compileProjectPdf(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(!typst.busy());
    QVERIFY2(!editor.pdfPath().isEmpty(), qPrintable(editor.pdfError()));
    QCOMPARE(fake.root, QStringLiteral("main.typ"));
    QCOMPARE(fake.files.size(), 1);
    QVERIFY(fake.files.contains(QStringLiteral("main.typ")));
    fake.success = false;
    editor.compileProjectPdf(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(!typst.busy());
    QVERIFY(editor.pdfPath().isEmpty());
    QVERIFY(editor.pdfError().contains(QStringLiteral("compile")));
    QCOMPARE(typst.log(), QStringLiteral("diagnostic"));
    fake.diagnostics = QStringLiteral(
        "main.typ:10:1: error: expected expression\n"
        "./main.typ:11:2: error: expected expression\n"
        "../outside.typ:1:1: error: not in the project\n"
        "main.typ:999999999999:1: error: invalid position\n"
        "Only fixed-version @preview packages can be downloaded.");
    editor.compileProjectPdf(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(!typst.busy());
    QVERIFY(editor.pdfError().contains(QStringLiteral("main.typ:10:1: error: expected expression")));
    QVERIFY(!editor.pdfError().contains(QStringLiteral("@preview")));
    QCOMPARE(typst.log(), fake.diagnostics);
    QCOMPARE(typst.diagnostics().size(), 2);
    QCOMPARE(typst.diagnostics().first().toMap().value(QStringLiteral("path")).toString(), QStringLiteral("main.typ"));
    QCOMPARE(typst.diagnostics().first().toMap().value(QStringLiteral("line")).toInt(), 10);
    QCOMPARE(typst.diagnostics().at(1).toMap().value(QStringLiteral("column")).toInt(), 2);
    fake.success = true;
    fake.invalidPdf = true;
    editor.compileProjectPdf(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(!typst.busy());
    QVERIFY(editor.pdfPath().isEmpty());
    QVERIFY(editor.pdfError().contains(QStringLiteral("invalid PDF")));
    fake.invalidPdf = false;
    fake.diagnostics.clear();
    editor.compileProjectPdf(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(!typst.busy());
    QVERIFY(editor.pdfError().isEmpty());
    QVERIFY(typst.diagnostics().isEmpty());
    QVERIFY(!editor.pdfPath().isEmpty());
    QVERIFY(projects.deleteProject(QStringLiteral("Typst")));
    QVERIFY(typst.projectName().isEmpty());
    QVERIFY(typst.pdfPath().isEmpty());
    QVERIFY(typst.log().isEmpty());
    QVERIFY(editor.sourceProject().isEmpty());
    QVERIFY(projects.createTypedProject(QStringLiteral("Typst"), QStringLiteral("typst")));
    editor.openMainProjectSource(QStringLiteral("Typst"));
    QVERIFY(editor.pdfPath().isEmpty());
    editor.openMainProjectSource(QStringLiteral("TeX"));
    QCOMPARE(editor.sourcePath(), QStringLiteral("main.tex"));
    bus.unregisterService(QStringLiteral("ru.abedul.typst"));
    bus.unregisterObject(QStringLiteral("/ru/abedul/typst"));
}

void TypstClientTests::highlighting()
{
    QTextDocument document;
    LatexSyntaxHighlighter highlighter(&document);
    highlighter.typstMode = true;
    highlighter.commandColor = Qt::blue;
    highlighter.commentColor = Qt::green;
    highlighter.mathColor = Qt::red;
    highlighter.argumentColor = Qt::magenta;
    document.setPlainText(QStringLiteral("#set text(size: 12pt) // #not-code\n/* outer\n/* inner */ end */ #show\n`#raw` $x + y$"));
    highlighter.rehighlight();
    const QTextBlock first = document.begin();
    const auto firstFormats = first.layout()->additionalFormats();
    QVERIFY(!firstFormats.isEmpty());
    QCOMPARE(firstFormats.first().format.foreground().color(), QColor(Qt::blue));
    QCOMPARE(firstFormats.last().format.foreground().color(), QColor(Qt::green));
    const QTextBlock second = first.next();
    QCOMPARE(second.userState(), 1);
    const QTextBlock third = second.next();
    QCOMPARE(third.userState(), 0);
    QCOMPARE(third.layout()->additionalFormats().last().format.foreground().color(), QColor(Qt::blue));
    const QTextBlock fourth = third.next();
    QCOMPARE(fourth.layout()->additionalFormats().first().format.foreground().color(), QColor(Qt::magenta));
    QCOMPARE(fourth.layout()->additionalFormats().last().format.foreground().color(), QColor(Qt::red));
    document.setPlainText(QStringLiteral("$x\n+ y$\n#text"));
    highlighter.rehighlight();
    QCOMPARE(document.firstBlock().userState(), -3);
    QCOMPARE(document.firstBlock().next().userState(), 0);
    QCOMPARE(document.firstBlock().next().layout()->additionalFormats().first().format.foreground().color(), QColor(Qt::red));
}

void TypstClientTests::progressDuringRemoteCompile()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createTypedProject(QStringLiteral("Typst"), QStringLiteral("typst")));
    TypstClient client(&projects);
    QSignalSpy progress(&client, &TypstClient::packageProgress);
    QProcess service;
    service.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--service")});
    QVERIFY(service.waitForStarted());
    QVERIFY(service.waitForReadyRead(5000));
    QCOMPARE(service.readLine().trimmed(), QByteArray("ready"));
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.ready(), qPrintable(client.error()));
    client.compileProject(QStringLiteral("Typst"), QStringLiteral("main.typ"));
    QTRY_VERIFY(progress.count() || !client.busy());
    QCOMPARE(progress.count(), 1);
    QCOMPARE(progress.first().at(0).toString(), QStringLiteral("downloading"));
    QCOMPARE(progress.first().at(1).toString(), QStringLiteral("example:1.0.0"));
    QCOMPARE(progress.first().at(3).toULongLong(), qulonglong(25));
    QCOMPARE(progress.first().at(4).toULongLong(), qulonglong(100));
    QVERIFY(client.compiling());
    QVERIFY(projects.deleteProject(QStringLiteral("Typst")));
    QVERIFY(projects.createTypedProject(QStringLiteral("Typst"), QStringLiteral("typst")));
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.error().isEmpty(), qPrintable(client.error()));
    QVERIFY(client.projectName().isEmpty());
    QVERIFY(client.pdfPath().isEmpty());
    QVERIFY(client.log().isEmpty());
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    if (argc == 2 && QByteArray(argv[1]) == "--service") {
        qDBusRegisterMetaType<QMap<QString, QByteArray>>();
        QObject object;
        FakeTypst fake(&object);
        fake.delayReply = true;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/ru/abedul/typst"), &object,
                                QDBusConnection::ExportAdaptors)
                || !bus.registerService(QStringLiteral("ru.abedul.typst")))
            return 1;
        std::puts("ready");
        std::fflush(stdout);
        return application.exec();
    }
    TypstClientTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "typstclient_tests.moc"
