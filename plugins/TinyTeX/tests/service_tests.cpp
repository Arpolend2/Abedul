#include "service.h"
#include "cachecontroller.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <zlib.h>

class IdentityAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.omp.am.Identify")
public:
    explicit IdentityAdaptor(QObject *parent, const QString &ownName)
        : QDBusAbstractAdaptor(parent), ownName(ownName) {}

    QString ownName;
    bool denyCaller = false;
    bool wrongKey = false;
    bool pluginCaller = false;

public slots:
    void IdentifyByBusName(const QString &name, QString &exe, QString &key)
    {
        const bool self = name == ownName;
        const QString app = self ? QStringLiteral("ru.abedul.tinytex")
                                 : (denyCaller ? QStringLiteral("ru.other.app")
                                               : (pluginCaller ? QStringLiteral("ru.abedul.tinytex")
                                                               : QStringLiteral("ru.abedul.abedul")));
        exe = QStringLiteral("/opt/app/") + app + QStringLiteral("/1/bin/") + app;
        key = self && wrongKey ? QStringLiteral("other-key") : QStringLiteral("same-key");
    }
};

class StatusReceiver : public QObject
{
    Q_OBJECT
public:
    QStringList states;
public slots:
    void received(const QString &state, const QString &, const QString &, qulonglong, qulonglong)
    {
        states.append(state);
    }
};

class ServiceTests : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir directory;
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                            QStringLiteral("service-test-client"));
    QObject identityObject;
    QObject serviceObject;
    IdentityAdaptor *identity = nullptr;
    TinyTeXService *service = nullptr;
    QString texRoot;
    QString launcher;
    QString engine;
    bool writeFile(const QString &path, const QByteArray &contents, bool executable = false);
    QDBusMessage compileMessage(const QString &root = QStringLiteral("main.tex"), bool sync = false);
    QDBusMessage waitForReply(QDBusPendingCallWatcher &watcher);

private slots:
    void initTestCase();
    void probeAndCompile();
    void compileWithSync();
    void rejectsUnauthenticatedCallers();
    void rejectsConcurrentRequests();
    void selectsCmSuperOnlyForKnownFonts();
    void cacheSizeReader();
    void clearsCache();
    void opensWindow();
    void realTexThroughDbus();
    void downloadsAndCompiles();
};

void ServiceTests::cacheSizeReader()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    CacheSizeReader reader(this);
    qint64 size = -2;
    const auto done = [&size](qint64 result) { size = result; };
    reader.start(QDir(root.path()).filePath("missing"), QString(), done);
    QCOMPARE(size, qint64(0));
    QVERIFY(writeFile(QDir(root.path()).filePath("nested/file"), "123456"));
    QVERIFY(writeFile(QDir(root.path()).filePath(".hidden"), "123"));
    reader.start(root.path(), QString(), done);
    QTRY_COMPARE(size, qint64(9));
    size = -2;
    reader.start(root.path(), QString(), done);
    reader.start(QDir(root.path()).filePath("missing"), QString(), done);
    QCoreApplication::processEvents();
    QCOMPARE(size, qint64(0));
#if defined(Q_OS_UNIX)
    QVERIFY(QFile::link(directory.path(), QDir(root.path()).filePath("link")));
    reader.start(root.path(), QString(), done);
    QTRY_COMPARE(size, qint64(-1));
#endif
}

void ServiceTests::opensWindow()
{
    int opened = 0;
    service->setWindowOpener([&opened]() { ++opened; return true; });
    const QDBusMessage request = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("ShowWindow"));
    QDBusPendingCallWatcher rejected(client.asyncCall(request));
    QDBusMessage result = waitForReply(rejected);
    QCOMPARE(result.signature(), QStringLiteral("bs"));
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("unauthorized"));
    QCOMPARE(opened, 0);

    identity->pluginCaller = true;
    QDBusPendingCallWatcher first(client.asyncCall(request));
    result = waitForReply(first);
    QVERIFY(result.arguments().at(0).toBool());
    QCOMPARE(opened, 1);
    QDBusPendingCallWatcher second(client.asyncCall(request));
    result = waitForReply(second);
    QVERIFY(result.arguments().at(0).toBool());
    QCOMPARE(opened, 2);
    service->setWindowOpener([]() { return false; });
    QDBusPendingCallWatcher failed(client.asyncCall(request));
    result = waitForReply(failed);
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("window"));
    service->setWindowOpener(std::function<bool()>());
    identity->pluginCaller = false;
}

void ServiceTests::clearsCache()
{
    const QString storage = QDir(directory.path()).filePath(QStringLiteral("store"));
    const QString cached = QDir(storage).filePath(QStringLiteral("tx-example/package.sty"));
    const QString outside = QDir(directory.path()).filePath(QStringLiteral("keep.txt"));
    QVERIFY(writeFile(cached, "cached"));
    QVERIFY(writeFile(outside, "keep"));
    QVERIFY(QFile::link(directory.path(), QDir(storage).filePath(QStringLiteral("outside-link"))));
    const QDBusMessage clear = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("ClearCache"));

    QDBusPendingCallWatcher unauthorized(client.asyncCall(clear));
    QDBusMessage result = waitForReply(unauthorized);
    QCOMPARE(result.signature(), QStringLiteral("bs"));
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("unauthorized"));
    QVERIFY(QFile::exists(cached));

    identity->pluginCaller = true;
    identity->wrongKey = true;
    QDBusPendingCallWatcher mismatchedKey(client.asyncCall(clear));
    result = waitForReply(mismatchedKey);
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("unauthorized"));
    QVERIFY(QFile::exists(cached));
    identity->wrongKey = false;

    QDBusPendingCallWatcher cleared(client.asyncCall(clear));
    result = waitForReply(cleared);
    QCOMPARE(result.signature(), QStringLiteral("bs"));
    QVERIFY(result.arguments().at(0).toBool());
    QVERIFY(!QFile::exists(cached));
    QVERIFY(QFile::exists(outside));

    QVERIFY(writeFile(cached, "cached again"));
    CacheController controller;
    QSignalSpy finished(&controller, &CacheController::finished);
    controller.clear();
    QVERIFY(controller.busy());
    if (finished.isEmpty())
        QVERIFY(finished.wait(10000));
    QCOMPARE(finished.size(), 1);
    QVERIFY(finished.at(0).at(0).toBool());
    QVERIFY(!controller.busy());
    QVERIFY(!QFile::exists(cached));

    QVERIFY(writeFile(cached, "owned service"));
    CacheController ownController;
    QSignalSpy ownFinished(&ownController, &CacheController::finished);
    ownController.clear();
    if (ownFinished.isEmpty())
        QVERIFY(ownFinished.wait(10000));
    QCOMPARE(ownFinished.size(), 1);
    QVERIFY(ownFinished.at(0).at(0).toBool());
    QVERIFY(!QFile::exists(cached));

    QVERIFY(QFile::link(directory.path(), storage));
    QDBusPendingCallWatcher symlink(client.asyncCall(clear));
    result = waitForReply(symlink);
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("storage"));
    QVERIFY(QFile::exists(outside));
    QVERIFY(QFile::remove(storage));

    QDBusPendingCallWatcher empty(client.asyncCall(clear));
    result = waitForReply(empty);
    QVERIFY(result.arguments().at(0).toBool());
    identity->pluginCaller = false;

    QDBusPendingCallWatcher compilation(client.asyncCall(compileMessage()));
    QDBusPendingCallWatcher busy(client.asyncCall(clear));
    result = waitForReply(busy);
    QCOMPARE(result.signature(), QStringLiteral("bs"));
    QVERIFY(!result.arguments().at(0).toBool());
    QCOMPARE(result.arguments().at(1).toString(), QStringLiteral("busy"));
    QVERIFY(waitForReply(compilation).arguments().at(0).toBool());
}

bool ServiceTests::writeFile(const QString &path, const QByteArray &contents, bool executable)
{
    if (!QDir().mkpath(QFileInfo(path).path()))
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size())
        return false;
    if (executable && !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    return true;
}

QDBusMessage ServiceTests::compileMessage(const QString &root, bool sync)
{
    QMap<QString, QByteArray> files;
    files.insert(QStringLiteral("main.tex"), QByteArray("source"));
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"),
        sync ? QStringLiteral("CompileWithSync") : QStringLiteral("Compile"));
    message << root << QVariant::fromValue(files);
    return message;
}

void ServiceTests::compileWithSync()
{
    QDBusPendingCallWatcher invalid(client.asyncCall(compileMessage(QStringLiteral("../bad.tex"), true)));
    QDBusMessage result = waitForReply(invalid);
    QCOMPARE(result.signature(), QStringLiteral("bayaysss"));
    QVERIFY(!result.arguments().at(0).toBool());
    QVERIFY(result.arguments().at(1).toByteArray().isEmpty());
    QVERIFY(result.arguments().at(2).toByteArray().isEmpty());
    QVERIFY(result.arguments().at(3).toString().isEmpty());
    QVERIFY(!result.arguments().at(5).toString().isEmpty());

    QDBusPendingCallWatcher missing(client.asyncCall(compileMessage(QStringLiteral("main.tex"), true)));
    result = waitForReply(missing);
    QCOMPARE(result.signature(), QStringLiteral("bayaysss"));
    QVERIFY(result.arguments().at(0).toBool());
    QVERIFY(result.arguments().at(1).toByteArray().startsWith("%PDF-"));
    QVERIFY(result.arguments().at(2).toByteArray().isEmpty());
    QVERIFY(result.arguments().at(3).toString().isEmpty());
    QVERIFY(result.arguments().at(5).toString().contains(QStringLiteral("SyncTeX")));

    identity->denyCaller = true;
    QDBusPendingCallWatcher unauthorized(client.asyncCall(compileMessage(QStringLiteral("main.tex"), true)));
    result = waitForReply(unauthorized);
    QCOMPARE(result.signature(), QStringLiteral("bayaysss"));
    QVERIFY(!result.arguments().at(0).toBool());
    QVERIFY(result.arguments().at(1).toByteArray().isEmpty());
    QVERIFY(result.arguments().at(2).toByteArray().isEmpty());
    QVERIFY(result.arguments().at(5).toString().contains(QStringLiteral("authenticated")));
    identity->denyCaller = false;
}

QDBusMessage ServiceTests::waitForReply(QDBusPendingCallWatcher &watcher)
{
    QSignalSpy spy(&watcher, &QDBusPendingCallWatcher::finished);
    if (!watcher.isFinished())
        spy.wait(10000);
    const QDBusMessage result = watcher.reply();
    if (result.type() == QDBusMessage::ErrorMessage)
        qWarning() << result.errorName() << result.errorMessage();
    return result;
}

void ServiceTests::initTestCase()
{
    QVERIFY(directory.isValid());
    QVERIFY(bus.isConnected());
    QVERIFY(client.isConnected());
    qDBusRegisterMetaType<QMap<QString, QByteArray>>();
    texRoot = QDir(directory.path()).filePath(QStringLiteral("tex"));
    engine = QDir(texRoot).filePath(QStringLiteral("bin/pdflatex"));
    launcher = QDir(directory.path()).filePath(QStringLiteral("launcher"));
    QVERIFY(writeFile(QDir(texRoot).filePath(QStringLiteral("texmf.cnf")), "config"));
    QVERIFY(writeFile(QDir(texRoot).filePath(QStringLiteral("texmf-var/web2c/pdftex/pdflatex.fmt")), "format"));
    QVERIFY(writeFile(launcher, "#!/bin/sh\nshift 3\nexec \"$@\"\n", true));
    QVERIFY(writeFile(engine, "#!/bin/sh\n"
                      "for arg in \"$@\"; do case \"$arg\" in -output-directory=*) out=${arg#*=};; esac; done\n"
                      "/bin/sleep 1\nprintf '%%PDF-1.4\\n' > \"$out/abedul.pdf\"\n", true));
    identity = new IdentityAdaptor(&identityObject, bus.baseService());
    QVERIFY(bus.registerObject(QStringLiteral("/ru/omp/am"), &identityObject,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.omp.am")));
    service = new TinyTeXService(&serviceObject, bus, launcher, directory.path(), texRoot, engine,
                                 QDir(directory.path()).filePath(QStringLiteral("store")),
                                 QStringLiteral("/nonexistent/gpgv"));
    QVERIFY(bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &serviceObject,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.abedul.tinytex")));
}

void ServiceTests::probeAndCompile()
{
    QDBusMessage probe = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("Probe"));
    QDBusPendingCallWatcher probeWatcher(client.asyncCall(probe));
    const QDBusMessage probeReply = waitForReply(probeWatcher);
    QCOMPARE(probeReply.type(), QDBusMessage::ReplyMessage);
    QVERIFY(probeReply.arguments().at(0).toString().contains(QStringLiteral("\"ready\":true")));

    QDBusPendingCallWatcher invalidWatcher(client.asyncCall(compileMessage(QStringLiteral("../bad.tex"))));
    const QDBusMessage invalid = waitForReply(invalidWatcher);
    QCOMPARE(invalid.signature(), QStringLiteral("bayss"));
    QVERIFY(!invalid.arguments().at(0).toBool());
    QVERIFY(!invalid.arguments().at(3).toString().isEmpty());

    QDBusPendingCallWatcher watcher(client.asyncCall(compileMessage()));
    const QDBusMessage reply = waitForReply(watcher);
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.signature(), QStringLiteral("bayss"));
    QVERIFY2(reply.arguments().at(0).toBool(), qPrintable(reply.arguments().at(3).toString()));
    QVERIFY(reply.arguments().at(1).toByteArray().startsWith("%PDF-"));
}

void ServiceTests::rejectsUnauthenticatedCallers()
{
    for (int scenario = 0; scenario < 2; ++scenario) {
        identity->denyCaller = scenario == 0;
        identity->wrongKey = scenario == 1;
        QDBusPendingCallWatcher watcher(client.asyncCall(compileMessage()));
        const QDBusMessage reply = waitForReply(watcher);
        QCOMPARE(reply.signature(), QStringLiteral("bayss"));
        QVERIFY(!reply.arguments().at(0).toBool());
        QVERIFY(reply.arguments().at(1).toByteArray().isEmpty());
        QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("authenticated")));
    }
    identity->denyCaller = false;
    identity->wrongKey = false;
    QVERIFY(bus.unregisterService(QStringLiteral("ru.omp.am")));
    QDBusPendingCallWatcher watcher(client.asyncCall(compileMessage()));
    const QDBusMessage reply = waitForReply(watcher);
    QCOMPARE(reply.signature(), QStringLiteral("bayss"));
    QVERIFY(!reply.arguments().at(0).toBool());
    QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("authenticated")));
    QVERIFY(bus.registerService(QStringLiteral("ru.omp.am")));
}

void ServiceTests::rejectsConcurrentRequests()
{
    QDBusPendingCallWatcher first(client.asyncCall(compileMessage()));
    QDBusPendingCallWatcher second(client.asyncCall(compileMessage()));
    const QDBusMessage busy = waitForReply(second);
    QCOMPARE(busy.signature(), QStringLiteral("bayss"));
    QVERIFY(!busy.arguments().at(0).toBool());
    QVERIFY(busy.arguments().at(3).toString().contains(QStringLiteral("already in progress")));
    const QDBusMessage finished = waitForReply(first);
    QCOMPARE(finished.signature(), QStringLiteral("bayss"));
    QVERIFY(finished.arguments().at(0).toBool());
}

void ServiceTests::selectsCmSuperOnlyForKnownFonts()
{
    QFile existing(engine);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    const QByteArray original = existing.readAll();
    existing.close();
    QVERIFY(writeFile(QDir(texRoot).filePath(QStringLiteral("texmf-abedul-fonts/cm-super-fonts.list")),
                      "sfrm1000.pfb\n"));
    QVERIFY(writeFile(engine, "#!/bin/sh\n"
                      "printf '!pdfTeX error: pdflatex (file sfrm1000.pfb): cannot open Type 1 font file for reading\\n'\n"
                      "exit 1\n", true));
    QDBusPendingCallWatcher knownWatcher(client.asyncCall(compileMessage()));
    const QDBusMessage known = waitForReply(knownWatcher);
    QVERIFY(writeFile(engine, "#!/bin/sh\n"
                      "printf '!pdfTeX error: pdflatex (file other.pfb): cannot open Type 1 font file for reading\\n'\n"
                      "exit 1\n", true));
    QDBusPendingCallWatcher otherWatcher(client.asyncCall(compileMessage()));
    const QDBusMessage other = waitForReply(otherWatcher);
    QVERIFY(writeFile(engine, original, true));

    QCOMPARE(known.signature(), QStringLiteral("bayss"));
    QVERIFY(!known.arguments().at(0).toBool());
    QVERIFY(known.arguments().at(3).toString().contains(QStringLiteral("signature verifier")));
    QCOMPARE(other.signature(), QStringLiteral("bayss"));
    QVERIFY(!other.arguments().at(0).toBool());
    QVERIFY(other.arguments().at(3).toString().contains(QStringLiteral("exit code 1")));
}

void ServiceTests::realTexThroughDbus()
{
    const QString realEngine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString realLauncher = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_OUTER_SANDBOX"));
    const QString realRuntimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString realRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    if (realEngine.isEmpty() || realLauncher.isEmpty() || realRuntimeRoot.isEmpty() || realRoot.isEmpty())
        QSKIP("No isolated TeX engine selected");
    QObject realObject;
    new TinyTeXService(&realObject, bus, realLauncher, realRuntimeRoot, realRoot, realEngine,
                       QDir(directory.path()).filePath(QStringLiteral("real-store")),
                       QStringLiteral("/nonexistent/gpgv"));
    const QString path = QStringLiteral("/ru/abedul/tinytex_real");
    QVERIFY(bus.registerObject(path, &realObject, QDBusConnection::ExportAdaptors));
    for (bool valid : {true, false}) {
        QMap<QString, QByteArray> files;
        files.insert(QStringLiteral("main.tex"), valid
            ? QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\nHello\n\\end{document}\n")
            : QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n\\undefinedcommand\n\\end{document}\n"));
        QDBusMessage message = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.tinytex"), path, QStringLiteral("ru.abedul.tinytex"),
            QStringLiteral("Compile"));
        message << QStringLiteral("main.tex") << QVariant::fromValue(files);
        QDBusPendingCallWatcher watcher(client.asyncCall(message));
        const QDBusMessage reply = waitForReply(watcher);
        QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(reply.signature(), QStringLiteral("bayss"));
        QCOMPARE(reply.arguments().at(0).toBool(), valid);
        if (valid)
            QVERIFY(reply.arguments().at(1).toByteArray().startsWith("%PDF-"));
        else {
            QVERIFY(reply.arguments().at(1).toByteArray().isEmpty());
            QVERIFY(reply.arguments().at(2).toString().contains(QStringLiteral("Undefined control sequence")));
            QVERIFY(!reply.arguments().at(3).toString().isEmpty());
        }
    }
    if (QFileInfo(QDir(realRoot).filePath(QStringLiteral("texmf-abedul-fonts"))).isDir()) {
        QMap<QString, QByteArray> files;
        files.insert(QStringLiteral("main.tex"), QByteArrayLiteral(
            "\\documentclass{article}\n\\begin{document}\n"
            "20\\textdegree C {\\large 20\\textdegree C}\n\\end{document}\n"));
        QDBusMessage message = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.tinytex"), path, QStringLiteral("ru.abedul.tinytex"),
            QStringLiteral("Compile"));
        message << QStringLiteral("main.tex") << QVariant::fromValue(files);
        QDBusPendingCallWatcher watcher(client.asyncCall(message));
        const QDBusMessage result = waitForReply(watcher);
        QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(result.signature(), QStringLiteral("bayss"));
        QVERIFY2(result.arguments().at(0).toBool(),
                 qPrintable(result.arguments().at(3).toString() + result.arguments().at(2).toString()));
        QVERIFY(result.arguments().at(1).toByteArray().startsWith("%PDF-"));
    }
    QMap<QString, QByteArray> files;
    files.insert(QStringLiteral("main.tex"), QByteArrayLiteral(
        "\\documentclass{article}\n\\begin{document}\n\\input{chapter/part}\n\\end{document}\n"));
    files.insert(QStringLiteral("chapter/part.tex"), QByteArrayLiteral("Hello SyncTeX\n"));
    QDBusMessage request = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), path, QStringLiteral("ru.abedul.tinytex"),
        QStringLiteral("CompileWithSync"));
    request << QStringLiteral("main.tex") << QVariant::fromValue(files);
    QDBusPendingCallWatcher watcher(client.asyncCall(request));
    const QDBusMessage syncReply = waitForReply(watcher);
    QCOMPARE(syncReply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(syncReply.signature(), QStringLiteral("bayaysss"));
    QVERIFY2(syncReply.arguments().at(0).toBool(), qPrintable(syncReply.arguments().at(5).toString()));
    QVERIFY(syncReply.arguments().at(1).toByteArray().startsWith("%PDF-"));
    QVERIFY2(syncReply.arguments().at(5).toString().isEmpty(),
             qPrintable(syncReply.arguments().at(5).toString() + syncReply.arguments().at(4).toString()));
    QVERIFY(syncReply.arguments().at(2).toByteArray().startsWith(QByteArray::fromHex("1f8b")));
    QVERIFY(syncReply.arguments().at(3).toString().endsWith(QStringLiteral("/source")));
    const QByteArray compressed = syncReply.arguments().at(2).toByteArray();
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
    stream.avail_in = static_cast<uInt>(compressed.size());
    QCOMPARE(inflateInit2(&stream, 15 + 16), Z_OK);
    QByteArray uncompressed(1024 * 1024, '\0');
    stream.next_out = reinterpret_cast<Bytef *>(uncompressed.data());
    stream.avail_out = static_cast<uInt>(uncompressed.size());
    const int status = inflate(&stream, Z_FINISH);
    uncompressed.resize(static_cast<int>(stream.total_out));
    inflateEnd(&stream);
    QCOMPARE(status, Z_STREAM_END);
    QVERIFY(uncompressed.contains("main.tex"));
    QVERIFY(uncompressed.contains("chapter/part.tex"));
    const QString fixture = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_SYNCTEX_FIXTURE"));
    if (!fixture.isEmpty()) {
        const QDir output(fixture);
        QVERIFY(writeFile(output.filePath(QStringLiteral("abedul.pdf")),
                          syncReply.arguments().at(1).toByteArray()));
        QVERIFY(writeFile(output.filePath(QStringLiteral("abedul.synctex.gz")), compressed));
        QVERIFY(writeFile(output.filePath(QStringLiteral("snapshotSource.txt")),
                          syncReply.arguments().at(3).toString().toUtf8() + '\n'));
        for (auto it = files.constBegin(); it != files.constEnd(); ++it)
            QVERIFY(writeFile(output.filePath(QStringLiteral("snapshot/") + it.key()), it.value()));
    }
    QDBusPendingCallWatcher secondWatcher(client.asyncCall(request));
    const QDBusMessage secondReply = waitForReply(secondWatcher);
    QCOMPARE(secondReply.signature(), QStringLiteral("bayaysss"));
    QVERIFY(secondReply.arguments().at(0).toBool());
    QVERIFY(!secondReply.arguments().at(2).toByteArray().isEmpty());
    QVERIFY(secondReply.arguments().at(3).toString() != syncReply.arguments().at(3).toString());
    bus.unregisterObject(path);
}

void ServiceTests::downloadsAndCompiles()
{
    const QString realEngine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString realLauncher = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_OUTER_SANDBOX"));
    const QString realRuntimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString realRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    const QString verifier = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_GPGV"));
    if (realEngine.isEmpty() || realLauncher.isEmpty() || realRuntimeRoot.isEmpty()
            || realRoot.isEmpty() || verifier.isEmpty())
        QSKIP("No network integration fixtures supplied");
    const QString storage = QDir(directory.path()).filePath(QStringLiteral("download-store"));
    const QString path = QStringLiteral("/ru/abedul/tinytex_download");
    QObject realObject;
    new TinyTeXService(&realObject, bus, realLauncher, realRuntimeRoot,
                       realRoot, realEngine, storage, verifier);
    QVERIFY(bus.registerObject(path, &realObject, QDBusConnection::ExportAdaptors));
    StatusReceiver receiver;
    QVERIFY(client.connect(QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
                           QStringLiteral("ru.abedul.tinytex"), QStringLiteral("PackageStatus"),
                           &receiver, SLOT(received(QString,QString,QString,qulonglong,qulonglong))));
    QMap<QString, QByteArray> files;
    files.insert(QStringLiteral("main.tex"), QByteArrayLiteral(
        "\\documentclass{article}\n\\usepackage{braket}\n"
        "\\begin{document}$\\braket{a|b}$ 20\\textdegree C\\end{document}\n"));
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), path, QStringLiteral("ru.abedul.tinytex"),
        QStringLiteral("CompileWithSync"));
    message << QStringLiteral("main.tex") << QVariant::fromValue(files);
    QDBusPendingCallWatcher watcher(client.asyncCall(message, 180000));
    QSignalSpy spy(&watcher, &QDBusPendingCallWatcher::finished);
    if (!watcher.isFinished())
        QVERIFY(spy.wait(180000));
    QDBusMessage result = watcher.reply();
    QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(result.signature(), QStringLiteral("bayaysss"));
    QVERIFY2(result.arguments().at(0).toBool(),
             qPrintable(result.arguments().at(5).toString() + result.arguments().at(4).toString()));
    QVERIFY(result.arguments().at(1).toByteArray().startsWith("%PDF-"));
    QVERIFY2(!result.arguments().at(2).toByteArray().isEmpty(),
             qPrintable(result.arguments().at(5).toString()));
    QVERIFY(receiver.states.contains(QStringLiteral("downloading")));
    QVERIFY(receiver.states.contains(QStringLiteral("installing")));
    QVERIFY(receiver.states.contains(QStringLiteral("retrying")));
    bus.unregisterObject(path);

    QObject offlineObject;
    new TinyTeXService(&offlineObject, bus, realLauncher, realRuntimeRoot,
                       realRoot, realEngine, storage,
                       QStringLiteral("/nonexistent/gpgv"));
    QVERIFY(bus.registerObject(path, &offlineObject, QDBusConnection::ExportAdaptors));
    QDBusMessage offlineMessage = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), path, QStringLiteral("ru.abedul.tinytex"),
        QStringLiteral("Compile"));
    offlineMessage << QStringLiteral("main.tex") << QVariant::fromValue(files);
    QDBusPendingCallWatcher offline(client.asyncCall(offlineMessage, 30000));
    result = waitForReply(offline);
    QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
    QVERIFY2(result.arguments().at(0).toBool(), qPrintable(result.arguments().at(3).toString()));
    bus.unregisterObject(path);
}

QTEST_GUILESS_MAIN(ServiceTests)
#include "service_tests.moc"
