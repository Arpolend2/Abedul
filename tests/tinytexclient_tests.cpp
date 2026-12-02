#include "tinytexclient.h"
#include "localprojects.h"
#include "localprojectclient.h"
#include "localsynctex.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>
#include <zlib.h>

#include <cstdio>

static QByteArray gzip(const QByteArray &input)
{
    z_stream stream = {};
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        qFatal("Could not initialize gzip");
    QByteArray output(1024, '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = uInt(input.size());
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = uInt(output.size());
    if (deflate(&stream, Z_FINISH) != Z_STREAM_END)
        qFatal("Could not compress test data");
    output.resize(int(stream.total_out));
    deflateEnd(&stream);
    return output;
}

static QByteArray fixture(const QString &path)
{
    QFile file(QStringLiteral(LOCAL_SYNCTEX_FIXTURE_DIR) + QLatin1Char('/') + path);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Could not open SyncTeX fixture");
    return file.readAll();
}

static QByteArray fixtureSyncText()
{
    const QByteArray input = fixture(QStringLiteral("abedul.synctex.gz"));
    z_stream stream = {};
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        qFatal("Could not initialize fixture decompression");
    QByteArray output(16384, '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = uInt(input.size());
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = uInt(output.size());
    if (inflate(&stream, Z_FINISH) != Z_STREAM_END)
        qFatal("Could not decompress SyncTeX fixture");
    output.resize(int(stream.total_out));
    inflateEnd(&stream);
    return output;
}

class FakeTinyTeX : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.tinytex")
public:
    explicit FakeTinyTeX(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    QString response = QStringLiteral("{\"protocol\":1,\"ready\":false,\"reason\":\"not installed\",\"engines\":[]}");
    bool success = true;
    bool syncAvailable = true;
    bool malformedSyncResponse = false;
    bool delayReply = false;
    int calls = 0;
    QString root;
    QByteArray syncFixture;
    QString fixtureSource;
    TinyTeXClient::Files files;

signals:
    void PackageStatus(const QString &state, const QString &packageName, const QString &detail,
                       qulonglong downloaded, qulonglong total);

public slots:
    QString Probe() const { return response; }
    bool Compile(const QString &requestedRoot, const QMap<QString, QByteArray> &requestedFiles,
                 const QDBusMessage &request, QByteArray &pdf, QString &log, QString &error)
    {
        ++calls;
        root = requestedRoot;
        files = requestedFiles;
        if (delayReply) {
            QDBusMessage signal = QDBusMessage::createTargetedSignal(
                        request.service(), QStringLiteral("/ru/abedul/tinytex"),
                        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("PackageStatus"));
            signal << QStringLiteral("downloading") << QStringLiteral("braket")
                   << QString() << qulonglong(25) << qulonglong(100);
            if (!QDBusConnection::sessionBus().send(signal))
                qFatal("Could not send package status");
            QThread::msleep(250);
        }
        log = QStringLiteral("compile log");
        if (!success) {
            error = QStringLiteral("invalid document");
            return false;
        }
        pdf = QByteArray("%PDF-test");
        return true;
    }

    bool CompileWithSync(const QString &requestedRoot, const QMap<QString, QByteArray> &requestedFiles,
                         const QDBusMessage &request, QByteArray &pdf, QByteArray &sync,
                         QString &snapshotSource, QString &log, QString &error)
    {
        const bool ok = Compile(requestedRoot, requestedFiles, request, pdf, log, error);
        if (ok && syncAvailable) {
            sync = syncFixture.isEmpty() ? gzip(QByteArray("sync-test")) : syncFixture;
            snapshotSource = fixtureSource.isEmpty() ? QStringLiteral("/tmp/snapshot/source") : fixtureSource;
            if (malformedSyncResponse)
                error = QStringLiteral("unexpected error");
        } else if (ok) {
            error = QStringLiteral("SyncTeX not produced");
        }
        return ok;
    }
};

class LegacyTinyTeX : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.tinytex")
public:
    explicit LegacyTinyTeX(QObject *parent) : QDBusAbstractAdaptor(parent) {}
public slots:
    QString Probe() const
    {
        return QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[]}");
    }
    bool Compile(const QString &, const QMap<QString, QByteArray> &, QByteArray &pdf,
                 QString &log, QString &error)
    {
        pdf = QByteArray("%PDF-legacy");
        log.clear();
        error.clear();
        return true;
    }
signals:
    void PackageStatus(const QString &, const QString &, const QString &, qulonglong, qulonglong);
};

class TinyTeXClientTests : public QObject
{
    Q_OBJECT
private slots:
    void probeAndCompile();
    void editsAndCompilesLocalProject();
    void progressDuringRemoteCompile();
    void legacyPlugin();
    void localSyncTeX();
    void staleSnapshot();
};

void TinyTeXClientTests::localSyncTeX()
{
    const QByteArray sync = fixture(QStringLiteral("abedul.synctex.gz"));
    const QString source = QString::fromUtf8(fixture(QStringLiteral("snapshotSource.txt"))).trimmed();
    const LocalSyncTeX::Files files{
        {QStringLiteral("main.tex"), fixture(QStringLiteral("snapshot/main.tex"))},
        {QStringLiteral("chapter/part.tex"), fixture(QStringLiteral("snapshot/chapter/part.tex"))}};
    for (const QString &path : {QStringLiteral("main.tex"), QStringLiteral("chapter/part.tex")}) {
        QVariantList positions;
        QString error;
        QVERIFY2(LocalSyncTeX::sourceToPdf(sync, source, files, path,
                                          path == QStringLiteral("main.tex") ? 3 : 1, 0,
                                          &positions, &error), qPrintable(error));
        QVERIFY(!positions.isEmpty());
        const QVariantMap p = positions.first().toMap();
        QCOMPARE(p.value(QStringLiteral("page")).toInt(), 1);
        QVERIFY(qIsFinite(p.value(QStringLiteral("h")).toDouble()));
        QVERIFY(qIsFinite(p.value(QStringLiteral("v")).toDouble()));
        QVariantList inverse;
        QVERIFY2(LocalSyncTeX::pdfToSource(sync, source, files, 1,
                                          p.value(QStringLiteral("h")).toDouble(),
                                          p.value(QStringLiteral("v")).toDouble(),
                                          &inverse, &error), qPrintable(error));
        QCOMPARE(inverse.first().toMap().value(QStringLiteral("file")).toString(),
                 path);
        QCOMPARE(inverse.first().toMap().value(QStringLiteral("line")).toInt(),
                 path == QStringLiteral("main.tex") ? 4 : 1);
    }
    QVariantList positions;
    QString error;
    QVERIFY(!LocalSyncTeX::sourceToPdf(sync, source, files, QStringLiteral("missing.tex"),
                                      1, 0, &positions, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!LocalSyncTeX::sourceToPdf(sync, source + QStringLiteral("-different"), files,
                                      QStringLiteral("main.tex"), 3, 0, &positions, &error));
    QVERIFY(!error.isEmpty());
    LocalSyncTeX::Files subset = files;
    subset.remove(QStringLiteral("chapter/part.tex"));
    QVERIFY(LocalSyncTeX::sourceToPdf(sync, source, files, QStringLiteral("chapter/part.tex"),
                                     1, 0, &positions, &error));
    const QVariantMap p = positions.first().toMap();
    QVERIFY(!LocalSyncTeX::pdfToSource(sync, source, subset, 1,
                                      p.value(QStringLiteral("h")).toDouble(),
                                      p.value(QStringLiteral("v")).toDouble(), &positions, &error));
    QVERIFY(positions.isEmpty());
    QVERIFY(!error.isEmpty());
    QByteArray relative = fixtureSyncText();
    relative.replace(source.toUtf8() + "/./", "./");
    const QByteArray relativeGzip = gzip(relative);
    QVERIFY2(LocalSyncTeX::sourceToPdf(relativeGzip, QStringLiteral("/another/source"), files,
                                      QStringLiteral("chapter/part.tex"), 1, 0, &positions, &error),
             qPrintable(error));
    const QVariantMap relativePosition = positions.first().toMap();
    QVERIFY2(LocalSyncTeX::pdfToSource(relativeGzip, QStringLiteral("/another/source"), files, 1,
                                      relativePosition.value(QStringLiteral("h")).toDouble(),
                                      relativePosition.value(QStringLiteral("v")).toDouble(),
                                      &positions, &error), qPrintable(error));
    QCOMPARE(positions.first().toMap().value(QStringLiteral("file")).toString(),
             QStringLiteral("chapter/part.tex"));
}

void TinyTeXClientTests::staleSnapshot()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QString projectPath = QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper"));
    QVERIFY(QDir().mkpath(QDir(projectPath).filePath(QStringLiteral("chapter"))));
    for (const QString &path : {QStringLiteral("main.tex"), QStringLiteral("chapter/part.tex")}) {
        QFile output(QDir(projectPath).filePath(path));
        QVERIFY(output.open(QIODevice::WriteOnly));
        const QByteArray data = fixture(QStringLiteral("snapshot/") + path);
        QCOMPARE(output.write(data), qint64(data.size()));
    }
    TinyTeXClient tiny(&projects);
    LocalProjectClient client(&projects, &tiny);
    QObject object;
    FakeTinyTeX fake(&object);
    fake.response = QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[]}");
    fake.syncFixture = fixture(QStringLiteral("abedul.synctex.gz"));
    fake.fixtureSource = QString::fromUtf8(fixture(QStringLiteral("snapshotSource.txt"))).trimmed();
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &object,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.abedul.tinytex")));
    tiny.probe();
    QTRY_VERIFY(!tiny.busy());
    client.compileProjectPdf(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(!tiny.busy());
    QVERIFY2(tiny.error().isEmpty(), qPrintable(tiny.error()));
    const QString main = QString::fromUtf8(fake.files.value(QStringLiteral("main.tex")));
    QVERIFY(client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QSignalSpy errors(&client, &LocalProjectClient::syncError);
    QSignalSpy forward(&client, &LocalProjectClient::syncPdfPositions);
    QSignalSpy inverse(&client, &LocalProjectClient::syncSourcePositions);
    client.syncSourceToPdf(QStringLiteral("Paper"), QStringLiteral("chapter/part.tex"), 1, 0);
    QCOMPARE(forward.count(), 1);
    const QVariantMap p = forward.first().first().toList().first().toMap();
    client.syncPdfToSource(QStringLiteral("Paper"), 1, p.value(QStringLiteral("h")).toDouble(),
                           p.value(QStringLiteral("v")).toDouble());
    QCOMPARE(inverse.count(), 1);
    QVERIFY(!client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                      main + QStringLiteral("unsaved edit")));
    QFile changed(QDir(projectPath).filePath(QStringLiteral("chapter/part.tex")));
    QVERIFY(changed.open(QIODevice::WriteOnly | QIODevice::Append));
    QCOMPARE(changed.write("changed"), qint64(7));
    changed.close();
    QVERIFY(!client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    client.syncSourceToPdf(QStringLiteral("Paper"), QStringLiteral("main.tex"), 3, 0);
    client.syncPdfToSource(QStringLiteral("Paper"), 1, 100, 100);
    QCOMPARE(forward.count(), 1);
    QCOMPARE(inverse.count(), 1);
    QVERIFY(errors.count() >= 4);
    QVERIFY(!tiny.pdfPath().isEmpty());
    QVERIFY(changed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray original = fake.files.value(QStringLiteral("chapter/part.tex"));
    QCOMPARE(changed.write(original), qint64(original.size()));
    changed.close();
    QVERIFY(client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QFile added(QDir(projectPath).filePath(QStringLiteral("extra.tex")));
    QVERIFY(added.open(QIODevice::WriteOnly));
    QCOMPARE(added.write("extra"), qint64(5));
    added.close();
    QVERIFY(!client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QVERIFY(projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("extra.tex")));
    QVERIFY(client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QVERIFY(projects.renameLocalEntity(QStringLiteral("Paper"), QStringLiteral("chapter/part.tex"),
                                       QStringLiteral("renamed.tex")));
    QVERIFY(!client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QVERIFY(projects.renameLocalEntity(QStringLiteral("Paper"), QStringLiteral("chapter/renamed.tex"),
                                       QStringLiteral("part.tex")));
    QVERIFY(client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QVERIFY(projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("chapter/part.tex")));
    QVERIFY(!client.syncSourceCurrent(QStringLiteral("Paper"), QStringLiteral("main.tex"), main));
    QVERIFY(projects.deleteProject(QStringLiteral("Paper")));
    QVERIFY(tiny.projectName().isEmpty());
    QVERIFY(tiny.pdfPath().isEmpty());
    QVERIFY(tiny.syncData().isEmpty());
    QVERIFY(tiny.snapshotFiles().isEmpty());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    client.openMainProjectSource(QStringLiteral("Paper"));
    QVERIFY(client.pdfPath().isEmpty());
    bus.unregisterService(QStringLiteral("ru.abedul.tinytex"));
    bus.unregisterObject(QStringLiteral("/ru/abedul/tinytex"));
}

void TinyTeXClientTests::editsAndCompilesLocalProject()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    TinyTeXClient tiny(&projects);
    LocalProjectClient client(&projects, &tiny);
    QSignalSpy opened(&client, &LocalProjectClient::sourceTextChanged);
    QSignalSpy saved(&client, &LocalProjectClient::sourceSaved);
    client.openMainProjectSource(QStringLiteral("Paper"));
    QCOMPARE(opened.count(), 1);
    QCOMPARE(client.sourcePath(), QStringLiteral("main.tex"));
    const QString original = client.sourceText();
    client.saveProjectSource(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                             original, true, QStringLiteral("local edit"));
    QCOMPARE(saved.count(), 1);
    client.saveProjectSource(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                             original, true, QStringLiteral("another edit"));
    QCOMPARE(saved.count(), 1);
    QVERIFY(!client.sourceError().isEmpty());
    client.openProjectSource(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QCOMPARE(client.sourceText(), QStringLiteral("local edit"));
    QVERIFY(client.sourceError().isEmpty());
}

void TinyTeXClientTests::probeAndCompile()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QDir(directory.path()).filePath(QStringLiteral("manifest.json")), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    TinyTeXClient client(&projects);
    QObject object;
    FakeTinyTeX fake(&object);
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.isConnected());
    QVERIFY(bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &object,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.abedul.tinytex")));
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY(!client.ready());
    QCOMPARE(client.error(), QStringLiteral("not installed"));
    fake.response = QStringLiteral("{\"protocol\":1,\"ready\":\"yes\",\"reason\":\"\",\"engines\":[]}");
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY(!client.ready());
    QVERIFY(!client.error().isEmpty());

    fake.response = QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[\"pdflatex\"]}");
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.ready(), qPrintable(client.error()));
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QVERIFY(client.compiling());
    QCOMPARE(client.projectName(), QStringLiteral("Paper"));
    QTRY_VERIFY(!client.busy());
    QVERIFY(!client.compiling());
    QVERIFY2(client.error().isEmpty(), qPrintable(client.error()));
    QCOMPARE(fake.root, QStringLiteral("main.tex"));
    QCOMPARE(fake.files.size(), 1);
    QVERIFY(fake.files.value(QStringLiteral("main.tex")).contains("\\begin{document}"));
    QCOMPARE(client.log(), QStringLiteral("compile log"));
    QCOMPARE(client.syncData(), gzip(QByteArray("sync-test")));
    QCOMPARE(client.snapshotSource(), QStringLiteral("/tmp/snapshot/source"));
    QCOMPARE(client.snapshotFiles(), fake.files);
    QVERIFY(client.syncError().isEmpty());
    const QString pdfPath = client.pdfPath();
    QFile pdf(pdfPath);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    QCOMPARE(pdf.readAll(), QByteArray("%PDF-test"));
    pdf.close();

    fake.syncAvailable = false;
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.error().isEmpty());
    QCOMPARE(client.syncError(), QStringLiteral("SyncTeX not produced"));
    QVERIFY(!client.pdfPath().isEmpty());
    QVERIFY(client.syncData().isEmpty());

    fake.syncAvailable = true;
    fake.malformedSyncResponse = true;
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.error().isEmpty());
    QVERIFY(!client.syncError().isEmpty());
    QVERIFY(!client.pdfPath().isEmpty());
    fake.malformedSyncResponse = false;

    client.compileProject(QStringLiteral("missing"), QStringLiteral("main.tex"));
    QVERIFY(!client.error().isEmpty());
    QVERIFY(client.pdfPath().isEmpty());
    QVERIFY(!QFile::exists(pdfPath));
    QCOMPARE(fake.calls, 3);

    fake.success = false;
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.error(), QStringLiteral("invalid document"));
    QCOMPARE(client.log(), QStringLiteral("compile log"));
    QVERIFY(client.pdfPath().isEmpty());

    bus.unregisterService(QStringLiteral("ru.abedul.tinytex"));
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY(!client.ready());
    QVERIFY(!client.error().isEmpty());
}

void TinyTeXClientTests::legacyPlugin()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    TinyTeXClient client(&projects);
    QObject object;
    LegacyTinyTeX legacy(&object);
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &object,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.abedul.tinytex")));
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.ready());
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.error().isEmpty(), qPrintable(client.error()));
    QVERIFY(!client.pdfPath().isEmpty());
    QVERIFY(!client.syncError().isEmpty());
    QVERIFY(client.syncData().isEmpty());
    bus.unregisterService(QStringLiteral("ru.abedul.tinytex"));
    bus.unregisterObject(QStringLiteral("/ru/abedul/tinytex"));
}

void TinyTeXClientTests::progressDuringRemoteCompile()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    TinyTeXClient client(&projects);
    QSignalSpy progress(&client, &TinyTeXClient::packageProgress);
    QProcess service;
    service.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--service")});
    QVERIFY(service.waitForStarted());
    QVERIFY(service.waitForReadyRead(5000));
    QCOMPARE(service.readLine().trimmed(), QByteArray("ready"));
    client.probe();
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.ready(), qPrintable(client.error()));
    client.compileProject(QStringLiteral("Paper"), QStringLiteral("main.tex"));
    QTRY_VERIFY(progress.count() || !client.busy());
    QVERIFY2(progress.count() == 1,
             qPrintable(client.error() + QString::fromUtf8(service.readAllStandardError())));
    QCOMPARE(progress.first().at(0).toString(), QStringLiteral("downloading"));
    QCOMPARE(progress.first().at(1).toString(), QStringLiteral("braket"));
    QCOMPARE(progress.first().at(3).toULongLong(), qulonglong(25));
    QCOMPARE(progress.first().at(4).toULongLong(), qulonglong(100));
    QVERIFY(client.compiling());
    QVERIFY(projects.deleteProject(QStringLiteral("Paper")));
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.error().isEmpty(), qPrintable(client.error()));
    QVERIFY(client.projectName().isEmpty());
    QVERIFY(client.pdfPath().isEmpty());
    QVERIFY(client.log().isEmpty());
    QVERIFY(client.snapshotFiles().isEmpty());
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc == 2 && QByteArray(argv[1]) == "--service") {
        qDBusRegisterMetaType<TinyTeXClient::Files>();
        QObject object;
        FakeTinyTeX fake(&object);
        fake.response = QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\",\"engines\":[\"pdflatex\"]}");
        fake.delayReply = true;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &object,
                                QDBusConnection::ExportAdaptors)
                || !bus.registerService(QStringLiteral("ru.abedul.tinytex")))
            return 1;
        std::puts("ready");
        std::fflush(stdout);
        return application.exec();
    }
    TinyTeXClientTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tinytexclient_tests.moc"
