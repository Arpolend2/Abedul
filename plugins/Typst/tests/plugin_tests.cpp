#include "compilejob.h"
#include "service.h"
#include "cachecontroller.h"
#include "packagearchive.h"
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSignalSpy>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QTest>
#include <cstring>
#include <zlib.h>

namespace {
QByteArray gzip(const QByteArray &bytes)
{
    z_stream stream{};
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return QByteArray();
    QByteArray result(compressBound(bytes.size()) + 64, '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.constData()));
    stream.avail_in = bytes.size();
    stream.next_out = reinterpret_cast<Bytef *>(result.data());
    stream.avail_out = result.size();
    const int status = deflate(&stream, Z_FINISH);
    result.resize(stream.total_out);
    deflateEnd(&stream);
    return status == Z_STREAM_END ? result : QByteArray();
}

void tarFile(QByteArray *tar, const QByteArray &name, const QByteArray &data, char type = '0')
{
    QByteArray header(512, '\0');
    std::memcpy(header.data(), name.constData(), qMin(100, name.size()));
    const QByteArray size = QByteArray::number(data.size(), 8).rightJustified(11, '0');
    std::memcpy(header.data() + 124, size.constData(), 11);
    header[156] = type;
    std::memcpy(header.data() + 257, "ustar", 5);
    std::memset(header.data() + 148, ' ', 8);
    unsigned sum = 0;
    for (const char c : header)
        sum += static_cast<unsigned char>(c);
    const QByteArray checksum = QByteArray::number(sum, 8).rightJustified(6, '0');
    std::memcpy(header.data() + 148, checksum.constData(), 6);
    header[154] = '\0';
    tar->append(header);
    tar->append(data);
    tar->append(QByteArray((512 - data.size() % 512) % 512, '\0'));
}

QByteArray package(const QString &spec, const QByteArray &extra = QByteArray(), char type = '0')
{
    QByteArray tar;
    tarFile(&tar, ".", QByteArray(), '5');
    tarFile(&tar, "typst.toml", QStringLiteral(
        "[package]\nname = \"%1\"\nversion = \"%2\"\nentrypoint = \"lib.typ\"\n")
        .arg(spec.section(':', 0, 0), spec.section(':', 1, 1)).toUtf8());
    tarFile(&tar, "lib.typ", "#let value = 42");
    if (!extra.isEmpty())
        tarFile(&tar, extra, QByteArray(), type);
    return gzip(tar + QByteArray(1024, '\0'));
}

class MemoryReply : public QNetworkReply
{
    QByteArray m_data;
    qint64 m_position = 0;
    bool m_unknownTotal = false;
public:
    MemoryReply(const QNetworkRequest &request, const QByteArray &data, int status, bool hang, QObject *parent,
                bool immediate = false, bool unknownTotal = false, int responseDelay = 0)
        : QNetworkReply(parent), m_data(data), m_unknownTotal(unknownTotal)
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        open(QIODevice::ReadOnly);
        if (status != 200)
            setError(ContentNotFoundError, QStringLiteral("fixture offline/not found"));
        if (immediate) {
            setFinished(true);
        } else if (!hang) {
            QTimer::singleShot(responseDelay, this, [this]() {
                if (isFinished()) return;
                const qint64 total = m_unknownTotal ? -1 : m_data.size();
                emit downloadProgress(m_data.size() / 2, total);
                if (isFinished()) return;
                emit downloadProgress(m_data.size(), total);
                if (isFinished()) return;
                emit readyRead();
                if (isFinished()) return;
                setFinished(true);
                emit finished();
            });
        }
    }
    void abort() override
    {
        if (isFinished()) return;
        setError(OperationCanceledError, QStringLiteral("fixture cancelled"));
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override
    {
        return m_data.size() - m_position + QNetworkReply::bytesAvailable();
    }
protected:
    qint64 readData(char *data, qint64 length) override
    {
        const qint64 size = qMin<qint64>(length, m_data.size() - m_position);
        if (!size) return -1;
        std::memcpy(data, m_data.constData() + m_position, size);
        m_position += size;
        return size;
    }
};

class MemoryNetwork : public QNetworkAccessManager
{
public:
    QMap<QString, QByteArray> archives;
    QStringList requested;
    bool hang = false;
    bool immediate = false;
    bool unknownTotal = false;
    int responseDelay = 0;
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        requested.append(request.url().toString());
        const QString name = request.url().fileName();
        return new MemoryReply(request, archives.value(name), archives.contains(name) ? 200 : 404,
                               hang, this, immediate, unknownTotal, responseDelay);
    }
};
}

class Identity : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.omp.am.Identify")
public:
    Identity(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    QString self;
    QString clientBinary = QStringLiteral("/usr/bin/ru.abedul.abedul");
    QString clientKey = QStringLiteral("same-key");
public slots:
    QString IdentifyByBusName(const QString &name, QString &key)
    {
        key = name == self ? QStringLiteral("same-key") : clientKey;
        return name == self ? QStringLiteral("/usr/bin/ru.abedul.typst") : clientBinary;
    }
};

class PackageStatusReceiver : public QObject
{
    Q_OBJECT
public slots:
    void receive(const QString &state, const QString &package, const QString &detail,
                 quint64 downloaded, quint64 total)
    {
        emit status(state, package, detail, downloaded, total);
    }
signals:
    void status(const QString &state, const QString &package, const QString &detail,
                quint64 downloaded, quint64 total);
};

class PluginTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_temp;
    QString m_runtime;
    QString m_launcher;
    void write(const QString &path, const QByteArray &data, bool executable = false)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), qint64(data.size()));
        file.close();
        if (executable)
            QVERIFY(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    }
    QDBusMessage call(const QDBusConnection &client, const QString &method, const QVariantList &args)
    {
        QDBusMessage request = QDBusMessage::createMethodCall(QStringLiteral("ru.abedul.typst"),
            QStringLiteral("/ru/abedul/typst"), QStringLiteral("ru.abedul.typst"), method);
        request.setArguments(args);
        QDBusPendingCallWatcher watcher(client.asyncCall(request, 10000));
        QElapsedTimer timer;
        timer.start();
        while (!watcher.isFinished() && timer.elapsed() < 11000)
            QTest::qWait(5);
        return watcher.reply();
    }
private slots:
    void initTestCase()
    {
        QVERIFY(m_temp.isValid());
        m_runtime = QDir(m_temp.path()).filePath(QStringLiteral("runtime"));
        QVERIFY(QDir().mkpath(m_runtime));
        write(QDir(m_runtime).filePath(QStringLiteral("typst")), "#!/bin/sh\necho 'typst 0.15.1 (test)'\n", true);
        m_launcher = QDir(m_temp.path()).filePath(QStringLiteral("launcher"));
        write(m_launcher, "#!/bin/sh\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n", true);
        qDBusRegisterMetaType<QMap<QString, QByteArray>>();
    }
    void snapshotPaths()
    {
        QString detail;
        const ProjectSnapshot::Files valid{{QStringLiteral("chapters/main.typ"), "= Test"},
                                          {QStringLiteral("image.svg"), "<svg/>"}};
        QVERIFY(ProjectSnapshot::validate(QStringLiteral("chapters/main.typ"), valid, &detail));
        const QStringList bad{QStringLiteral("../main.typ"), QStringLiteral("/main.typ"),
            QStringLiteral("-main.typ"), QStringLiteral("a\\main.typ"), QStringLiteral("a//main.typ"),
            QStringLiteral("a/./main.typ"), QStringLiteral("a:main.typ"),
            QStringLiteral("bad\nmain.typ"), QStringLiteral("main.tex")};
        for (const QString &path : bad) {
            QVERIFY(!ProjectSnapshot::validate(path, {{path, "x"}}, &detail));
            QVERIFY(!detail.isEmpty());
        }
        QVERIFY(!ProjectSnapshot::validate("main.typ", {{"main.typ", "x"}, {"Main.typ", "y"}}, &detail));
        QVERIFY(!ProjectSnapshot::validate("main.typ", {{"main.typ", "x"}, {"dir", "x"}, {"dir/a", "y"}}, &detail));
        QVERIFY(!ProjectSnapshot::validate("main.typ", {{"other.typ", "x"}}, &detail));
    }
    void packageArchiveValidation()
        {
            QString error;
            qint64 expanded = 0;
            QTemporaryDir valid;
            QVERIFY2(PackageArchive::extract(package("test-pkg:0.1.0"), "test-pkg:0.1.0",
                                            valid.path(), &expanded, &error), qPrintable(error));
            QVERIFY(expanded > 0);
            for (const bool unsafe : {false, true}) {
                QByteArray tar;
                tarFile(&tar, "typst.toml", "[package]\nname='test-pkg'\nversion='0.1.0'\nentrypoint='lib.typ'\n");
                tarFile(&tar, "lib.typ", "#let value = 42");
                const QByteArray name = (unsafe ? QByteArray("../") : QByteArray("nested/"))
                    + QByteArray(150, 'a') + ".typ";
                tarFile(&tar, "././@LongLink", name + '\0', 'L');
                tarFile(&tar, "placeholder", "content");
                QTemporaryDir directory;
                const bool ok = PackageArchive::extract(gzip(tar + QByteArray(1024, '\0')), "test-pkg:0.1.0",
                                                         directory.path(), &expanded, &error);
                QCOMPARE(ok, !unsafe);
            }
            for (const QByteArray &name : {QByteArray("../outside"), QByteArray("/outside"),
                                           QByteArray("bad\\path"), QByteArray("lib.typ")}) {
                QTemporaryDir bad;
                QVERIFY(!PackageArchive::extract(package("test-pkg:0.1.0", name), "test-pkg:0.1.0",
                                                 bad.path(), &expanded, &error));
                QVERIFY(!error.isEmpty());
            }
            for (const char type : {'1', '2', '3', '4', '6', 'x'}) {
                QTemporaryDir bad;
                QVERIFY(!PackageArchive::extract(package("test-pkg:0.1.0", "unsafe", type), "test-pkg:0.1.0",
                                                 bad.path(), &expanded, &error));
            }
            QTemporaryDir mismatch;
            QVERIFY(!PackageArchive::extract(package("wrong:0.1.0"), "test-pkg:0.1.0",
                                             mismatch.path(), &expanded, &error));
            QTemporaryDir truncated;
            QByteArray broken = package("test-pkg:0.1.0");
            broken.chop(3);
            QVERIFY(!PackageArchive::extract(broken, "test-pkg:0.1.0",
                                             truncated.path(), &expanded, &error));
            QTemporaryDir bomb;
            QVERIFY(!PackageArchive::extract(gzip(QByteArray(32 * 1024 * 1024 + 1, '\0')), "test-pkg:0.1.0",
                                             bomb.path(), &expanded, &error));
            QVERIFY(error.contains("32 MiB"));
            QCOMPARE(PackageArchive::missingSpec(
                "main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/cetz-0.3.4.tar.gz: Dns Failed)"),
                QString("cetz:0.3.4"));
            QVERIFY(PackageArchive::missingSpec("https://evil.example/preview/cetz-0.3.4.tar.gz").isEmpty());
            QVERIFY(!PackageArchive::validSpec("../evil:0.1.0"));
            QVERIFY(!PackageArchive::validSpec("test:latest"));
        }
        void packageDownloadFailure_data()
        {
            QTest::addColumn<int>("mode");
            QTest::newRow("network") << 0;
            QTest::newRow("archive") << 1;
            QTest::newRow("oversized") << 2;
            QTest::newRow("deadline") << 3;
            QTest::newRow("cancelled") << 4;
        }
        void packageDownloadFailure()
        {
            QFETCH(int, mode);
            MemoryNetwork network;
            if (mode == 1) network.archives["test-0.1.0.tar.gz"] = "not gzip";
            if (mode == 2) network.archives["test-0.1.0.tar.gz"] = QByteArray(8 * 1024 * 1024 + 1, 'x');
            network.hang = mode == 3 || mode == 4;
            QTemporaryDir cache, output;
            PackageStore store(nullptr, &network);
            QSignalSpy result(&store, &PackageStore::finished);
            QSignalSpy progress(&store, &PackageStore::status);
            store.obtain("test:0.1.0", cache.path(), output.path(), mode == 4 ? 1000 : 20);
            if (mode == 4)
                store.cancel();
            QTRY_COMPARE(result.size(), 1);
            QVERIFY(!result.at(0).at(0).toBool());
            QVERIFY(!result.at(0).at(2).toString().isEmpty());
            QVERIFY(!QFileInfo(QDir(cache.path()).filePath("test-0.1.0.tar.gz")).exists());
            QVERIFY(!progress.isEmpty());
            QCOMPARE(progress.last().at(0).toString(), QStringLiteral("error"));
            QCOMPARE(progress.last().at(1).toString(), QStringLiteral("test:0.1.0"));
            QCOMPARE(progress.last().at(3).toULongLong(), qulonglong(0));
            QCOMPARE(progress.last().at(4).toULongLong(), qulonglong(0));
        }
        void packageProgressAndReset()
        {
            for (const bool unknownTotal : {false, true}) {
                MemoryNetwork network;
                network.archives["first-0.1.0.tar.gz"] = package("first:0.1.0");
                network.archives["second-0.1.0.tar.gz"] = package("second:0.1.0");
                network.unknownTotal = unknownTotal;
                QTemporaryDir cache, output;
                PackageStore store(nullptr, &network);
                QSignalSpy result(&store, &PackageStore::finished);
                QSignalSpy progress(&store, &PackageStore::status);

                store.obtain("first:0.1.0", cache.path(), output.path(), 1000);
                QTRY_COMPARE(result.size(), 1);
                QVERIFY(result.first().at(0).toBool());
                QVERIFY(progress.size() >= 4);
                QCOMPARE(progress.first().at(0).toString(), QStringLiteral("downloading"));
                QCOMPARE(progress.first().at(1).toString(), QStringLiteral("first:0.1.0"));
                QCOMPARE(progress.first().at(3).toULongLong(), qulonglong(0));
                QCOMPARE(progress.first().at(4).toULongLong(), qulonglong(0));
                bool sawNetworkProgress = false;
                bool sawDownloadCompletion = false;
                for (const QVariantList &event : progress) {
                    if (event.at(0).toString() == QStringLiteral("downloading")
                            && event.at(3).toULongLong() > 0) {
                        sawNetworkProgress = true;
                        if (unknownTotal)
                            QCOMPARE(event.at(4).toULongLong(), qulonglong(0));
                        else
                            QCOMPARE(event.at(4).toULongLong(),
                                     qulonglong(network.archives.value("first-0.1.0.tar.gz").size()));
                    }
                    if (event.at(0).toString() == QStringLiteral("installing")
                            && event.at(3).toULongLong() == 0 && event.at(4).toULongLong() == 0)
                        sawDownloadCompletion = true;
                }
                QVERIFY(sawNetworkProgress);
                QVERIFY(sawDownloadCompletion);

                store.obtain("second:0.1.0", cache.path(), output.path(), 1000);
                QTRY_COMPARE(result.size(), 2);
                QVERIFY(result.last().at(0).toBool());
                int secondStart = 0;
                while (secondStart < progress.size()
                       && progress.at(secondStart).at(1).toString() != QStringLiteral("second:0.1.0"))
                    ++secondStart;
                QVERIFY(secondStart < progress.size());
                QCOMPARE(progress.at(secondStart).at(0).toString(), QStringLiteral("downloading"));
                QCOMPARE(progress.at(secondStart).at(3).toULongLong(), qulonglong(0));
                QCOMPARE(progress.at(secondStart).at(4).toULongLong(), qulonglong(0));
                QCOMPARE(network.requested.size(), 2);
            }
        }
        void packageRetryAndOfflineCache()
        {
            MemoryNetwork network;
            network.archives["test-0.1.0.tar.gz"] = package("test:0.1.0");
            const QByteArray script = "#!/bin/sh\n"
                "if [ ! -f \"$2/packages/preview/test/0.1.0/lib.typ\" ]; then\n"
                "echo 'main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/test-0.1.0.tar.gz: Dns Failed)'\n"
                "exit 1; fi\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n";
            write(m_launcher, script, true);
            QTemporaryDir cache;
            for (int run = 0; run < 2; ++run) {
                if (run) network.archives.clear();
                CompileJob job(nullptr, &network);
                QSignalSpy result(&job, &CompileJob::finished);
                job.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}}, 2000, cache.path());
                QTRY_COMPARE(result.size(), 1);
                QVERIFY2(result.at(0).at(0).toBool(), qPrintable(result.at(0).at(2).toString()));
            }
            QCOMPARE(network.requested, QStringList{"https://packages.typst.org/preview/test-0.1.0.tar.gz"});
            write(m_launcher, script.left(script.indexOf("if [")) +
                  "head -c 100000 /dev/zero | tr '\\000' x; echo\n"
                  "echo 'main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/test-0.1.0.tar.gz: Dns Failed)'; exit 1\n", true);
            CompileJob repeated(nullptr, &network);
            QSignalSpy result(&repeated, &CompileJob::finished);
            repeated.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}}, 2000, cache.path());
            QTRY_COMPARE(result.size(), 1);
            QVERIFY(result.at(0).at(2).toString().contains("repeated"));
            QVERIFY(result.at(0).at(2).toString().toUtf8().size() <= 65536);
        }
        void packageDeadlineIsShared()
        {
            MemoryNetwork network;
            network.archives["test-0.1.0.tar.gz"] = package("test:0.1.0");
            write(m_launcher, "#!/bin/sh\nsleep 0.125\n"
                  "if [ ! -f \"$2/packages/preview/test/0.1.0/lib.typ\" ]; then\n"
                  "echo 'main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/test-0.1.0.tar.gz: Dns Failed)'; exit 1\n"
                  "fi\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n", true);
            QTemporaryDir cache;
            CompileJob job(nullptr, &network);
            QSignalSpy result(&job, &CompileJob::finished);
            job.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}}, 200, cache.path());
            QTRY_COMPARE(result.size(), 1);
            QCOMPARE(result.at(0).at(3).toString(), QString("timeout"));
            QCOMPARE(network.requested.size(), 1);
        }
        void corruptCacheDoesNotDownload()
        {
            MemoryNetwork network;
            network.archives["test-0.1.0.tar.gz"] = package("test:0.1.0");
            QTemporaryDir cache, output;
            write(QDir(cache.path()).filePath("test-0.1.0.tar.gz"), "broken");
            PackageStore store(nullptr, &network);
            QSignalSpy result(&store, &PackageStore::finished);
            store.obtain("test:0.1.0", cache.path(), output.path(), 1000);
            QCOMPARE(result.size(), 1);
            QVERIFY(!result.at(0).at(0).toBool());
            QCOMPARE(result.at(0).at(1).toString(), QString("storage"));
            QVERIFY(network.requested.isEmpty());
        }
        void packageImmediateReplyAndCacheQuota()
        {
            for (const bool full : {false, true}) {
                MemoryNetwork network;
                network.immediate = true;
                network.archives["test-0.1.0.tar.gz"] = package("test:0.1.0");
                QTemporaryDir cache, output;
                if (full) {
                    QFile existing(QDir(cache.path()).filePath("existing.tar.gz"));
                    QVERIFY(existing.open(QIODevice::WriteOnly));
                    QVERIFY(existing.resize(128 * 1024 * 1024));
                }
                PackageStore store(nullptr, &network);
                QSignalSpy result(&store, &PackageStore::finished);
                store.obtain("test:0.1.0", cache.path(), output.path(), 1000);
                QCOMPARE(result.size(), 1);
                QCOMPARE(result.at(0).at(0).toBool(), !full);
                if (full) {
                    QCOMPARE(result.at(0).at(1).toString(), QString("storage"));
                    QVERIFY(result.at(0).at(2).toString().contains("full"));
                    QVERIFY(!QFileInfo(QDir(cache.path()).filePath("test-0.1.0.tar.gz")).exists());
                }
            }
        }
        void packageResolutionLimit()
        {
            MemoryNetwork network;
            for (int n = 0; n < 33; ++n)
                network.archives[QString("pkg%1-0.1.0.tar.gz").arg(n)] = package(QString("pkg%1:0.1.0").arg(n));
            write(m_launcher, "#!/bin/sh\nn=0\n"
                  "if [ -f \"$2/attempt\" ]; then n=$(cat \"$2/attempt\"); fi\n"
                  "printf '%s\\n' \"$((n+1))\" > \"$2/attempt\"\n"
                  "printf 'main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/pkg%s-0.1.0.tar.gz: Dns Failed)\\n' \"$n\"\nexit 1\n", true);
            QTemporaryDir cache;
            CompileJob job(nullptr, &network);
            QSignalSpy result(&job, &CompileJob::finished);
            job.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}}, 5000, cache.path());
            QTRY_COMPARE(result.size(), 1);
            QCOMPARE(result.at(0).at(3).toString(), QString("compile"));
            QVERIFY(result.at(0).at(2).toString().contains("32 packages"));
            QCOMPARE(network.requested.size(), 32);
        }
        void actualTransitivePackagesAndOffline()
        {
            const QString runtime = QString::fromLocal8Bit(qgetenv("TYPST_TEST_RUNTIME"));
            const QString fixtures = QString::fromLocal8Bit(qgetenv("TYPST_TEST_PACKAGES"));
            const bool live = qgetenv("TYPST_LIVE_PACKAGES") == "1";
            if (runtime.isEmpty() || (fixtures.isEmpty() && !live))
                QSKIP("Set TYPST_TEST_RUNTIME and TYPST_TEST_PACKAGES for official CeTZ/oxifmt archives.");
            MemoryNetwork network;
            if (!live) {
                for (const char *name : {"cetz-0.3.4.tar.gz", "oxifmt-0.2.1.tar.gz"}) {
                    QFile archive(QDir(fixtures).filePath(QString::fromLatin1(name)));
                    QVERIFY(archive.open(QIODevice::ReadOnly));
                    network.archives[QString::fromLatin1(name)] = archive.readAll();
                }
            }
            QTemporaryDir cache;
            const QString launcher = QDir(QCoreApplication::applicationDirPath()).filePath("ru.abedul.typst-launcher");
            for (int run = 0; run < 2; ++run) {
                if (run) network.archives.clear();
                CompileJob job(nullptr, live && run == 0 ? nullptr : &network);
                QSignalSpy result(&job, &CompileJob::finished);
                QSignalSpy progress(&job, &CompileJob::packageStatus);
                job.start(launcher, runtime, "main.typ",
                          {{"main.typ", "#import \"@preview/cetz:0.3.4\"\n#cetz.canvas({ import cetz.draw: *; circle((0,0), radius:1) })"}},
                          60000, cache.path());
                QElapsedTimer elapsed;
                elapsed.start();
                while (result.isEmpty() && elapsed.elapsed() < 65000)
                    QTest::qWait(5);
                QCOMPARE(result.size(), 1);
                QVERIFY2(result.at(0).at(0).toBool(), qPrintable(result.at(0).at(2).toString()));
                QVERIFY(result.at(0).at(1).toByteArray().startsWith("%PDF-"));
                for (const char *name : {"cetz-0.3.4.tar.gz", "oxifmt-0.2.1.tar.gz"})
                    QVERIFY(QFileInfo(QDir(cache.path()).filePath(QString::fromLatin1(name))).isFile());
                int cached = 0;
                for (const QVariantList &signal : progress) {
                    if (signal.at(0).toString() == QStringLiteral("cached")) ++cached;
                }
                QCOMPARE(cached, run == 0 ? 0 : 2);
            }
            QCOMPARE(network.requested, live ? QStringList() :
                     QStringList({"https://packages.typst.org/preview/cetz-0.3.4.tar.gz",
                                  "https://packages.typst.org/preview/oxifmt-0.2.1.tar.gz"}));
        }
    void snapshotLimitsAndWrites()
    {
        QString detail;
        ProjectSnapshot::Files files{{"main.typ", QByteArray(8 * 1024 * 1024, 'x')}};
        QVERIFY(ProjectSnapshot::validate("main.typ", files, &detail));
        files["extra"] = "x";
        QVERIFY(!ProjectSnapshot::validate("main.typ", files, &detail));
        files.clear();
        files["main.typ"] = "= Test";
        for (int n = 0; n < 511; ++n)
            files[QString::number(n)] = QByteArray();
        QVERIFY(ProjectSnapshot::validate("main.typ", files, &detail));
        files["overflow"] = QByteArray();
        QVERIFY(!ProjectSnapshot::validate("main.typ", files, &detail));
        ProjectSnapshot snapshot;
        QVERIFY(snapshot.prepare("chapter/main.typ", {{"chapter/main.typ", "= Nested"}}, &detail));
        QFile source(QDir(snapshot.sourceDirectory()).filePath("chapter/main.typ"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.readAll(), QByteArray("= Nested"));
        QVERIFY(!snapshot.prepare("main.typ", {{"main.typ", "x"}}, &detail));
    }
    void compileFailureModes_data()
    {
        QTest::addColumn<QByteArray>("script");
        QTest::addColumn<QString>("error");
        QTest::addColumn<int>("timeout");
        QTest::newRow("success") << QByteArray("#!/bin/sh\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n") << QString() << 2000;
        QTest::newRow("diagnostic") << QByteArray("#!/bin/sh\necho 'main.typ:10:1: error: expected expression'; exit 1\n") << QString("compile") << 2000;
        QTest::newRow("package-error") << QByteArray("#!/bin/sh\necho 'main.typ:1:8: error: package not found (searched for @local/example:1.0.0)'; exit 1\n") << QString("compile") << 2000;
        QTest::newRow("isolation") << QByteArray("#!/bin/sh\necho isolation-failure; exit 125\n") << QString("launch") << 2000;
        QTest::newRow("timeout") << QByteArray("#!/bin/sh\nwhile :; do :; done\n") << QString("timeout") << 30;
        QTest::newRow("missing") << QByteArray("#!/bin/sh\nexit 0\n") << QString("output") << 2000;
        QTest::newRow("not-pdf") << QByteArray("#!/bin/sh\necho bad > \"$2/output/abedul.pdf\"\n") << QString("output") << 2000;
        QTest::newRow("symlink") << QByteArray("#!/bin/sh\nln -s /dev/null \"$2/output/abedul.pdf\"\n") << QString("output") << 2000;
        QTest::newRow("oversized") << QByteArray("#!/bin/sh\ntruncate -s 16777217 \"$2/output/abedul.pdf\"\n") << QString("output") << 2000;
    }
    void compileFailureModes()
    {
        QFETCH(QByteArray, script);
        QFETCH(QString, error);
        QFETCH(int, timeout);
        write(m_launcher, script, true);
        CompileJob job;
        QSignalSpy finished(&job, &CompileJob::finished);
        job.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}}, timeout);
        QTRY_COMPARE(finished.size(), 1);
        const QVariantList reply = finished.at(0);
        QCOMPARE(reply.at(3).toString(), error);
        QCOMPARE(reply.at(0).toBool(), error.isEmpty());
        if (error.isEmpty())
            QVERIFY(reply.at(1).toByteArray().startsWith("%PDF-"));
        else
            QVERIFY(reply.at(1).toByteArray().isEmpty());
        const QString log = reply.at(2).toString();
        if (QByteArray(QTest::currentDataTag()) == "diagnostic") {
            QVERIFY(log.contains(QStringLiteral("main.typ:10:1: error: expected expression")));
            QVERIFY(!log.contains(QStringLiteral("@preview")));
        }
        if (QByteArray(QTest::currentDataTag()) == "package-error")
            QVERIFY(log.contains(QStringLiteral("Only fixed-version @preview")));
    }
    void boundedUtf8Log()
    {
        write(m_launcher, "#!/bin/sh\nhead -c 100000 /dev/zero | tr '\\000' x\nexit 1\n", true);
        CompileJob job;
        QSignalSpy finished(&job, &CompileJob::finished);
        job.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}});
        QTRY_COMPARE(finished.size(), 1);
        const QByteArray log = finished.at(0).at(2).toString().toUtf8();
        QVERIFY(log.size() <= 65536);
        QVERIFY(log.endsWith("[log truncated]"));
        write(m_launcher, "#!/bin/sh\nprintf '\\000\\377\\376'; exit 1\n", true);
        CompileJob malformed;
        QSignalSpy malformedFinished(&malformed, &CompileJob::finished);
        malformed.start(m_launcher, m_runtime, "main.typ", {{"main.typ", "= Test"}});
        QTRY_COMPARE(malformedFinished.size(), 1);
        QVERIFY(malformedFinished.at(0).at(2).toString().toUtf8().size() <= 65536);
        QVERIFY(!malformedFinished.at(0).at(2).toString().contains(QLatin1Char('\0')));
    }
    void unavailableAndInvalid()
    {
        CompileJob job;
        QSignalSpy finished(&job, &CompileJob::finished);
        job.start("/nonexistent-launcher", m_runtime, "main.typ", {{"main.typ", "= Test"}});
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.at(0).at(3).toString(), QString("unavailable"));
        CompileJob invalid;
        QSignalSpy invalidFinished(&invalid, &CompileJob::finished);
        invalid.start(m_launcher, m_runtime, "../main.typ", {{"../main.typ", "= Test"}});
        QCOMPARE(invalidFinished.at(0).at(3).toString(), QString("invalid-input"));
    }
    void cacheSizeReader()
    {
        QTemporaryDir cache;
        QVERIFY(cache.isValid());
        write(QDir(cache.path()).filePath("one.tar.gz"), "123456");
        write(QDir(cache.path()).filePath("packages.lock"), "ignored");
        CacheSizeReader reader(this);
        qint64 size = -2;
        const auto done = [&size](qint64 value) { size = value; };
        reader.start(cache.path(), QStringLiteral("packages.lock"), done);
        QTRY_COMPARE(size, qint64(6));
        size = -2;
        reader.start(cache.path(), QStringLiteral("packages.lock"), done);
        reader.start(QDir(cache.path()).filePath("missing"), QStringLiteral("packages.lock"), done);
        QCoreApplication::processEvents();
        QCOMPARE(size, qint64(0));
#if defined(Q_OS_UNIX)
        QVERIFY(QFile::link(cache.path(), QDir(cache.path()).filePath("unsafe")));
        reader.start(cache.path(), QStringLiteral("packages.lock"), done);
        QTRY_COMPARE(size, qint64(-1));
#endif
    }
    void dbusContractAndIdentity()
    {
        write(m_launcher, "#!/bin/sh\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n", true);
        QDBusConnection bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        QObject identityObject;
        Identity identity(&identityObject);
        identity.self = bus.baseService();
        QVERIFY(bus.registerService("ru.omp.am"));
        QVERIFY(bus.registerObject("/ru/omp/am", &identityObject, QDBusConnection::ExportAdaptors));
        QObject object;
        QTemporaryDir cacheDirectory;
        QVERIFY(cacheDirectory.isValid());
        const QString cachePath = QDir(cacheDirectory.path()).filePath(QStringLiteral("packages"));
        QVERIFY(QDir().mkpath(cachePath));
        MemoryNetwork packageNetwork;
        packageNetwork.archives["test-0.1.0.tar.gz"] = package("test:0.1.0");
        packageNetwork.unknownTotal = true;
        TypstService service(&object, bus, m_launcher, m_runtime, cachePath, &packageNetwork);
        QVERIFY(bus.registerService("ru.abedul.typst"));
        QVERIFY(bus.registerObject("/ru/abedul/typst", &object, QDBusConnection::ExportAdaptors));
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "test-client");
        const QDBusMessage probe = call(client, "Probe", {});
        QCOMPARE(probe.signature(), QString("s"));
        const QJsonObject json = QJsonDocument::fromJson(probe.arguments().at(0).toString().toUtf8()).object();
        QVERIFY(json.value("ready").toBool());
        QCOMPARE(json.value("version").toString(), QString("0.15.1"));
        const ProjectSnapshot::Files files{{"main.typ", "= Test"}};
        const QVariantList args{QString("main.typ"), QVariant::fromValue(files)};
        const QDBusMessage success = call(client, "Compile", args);
        QCOMPARE(success.signature(), QString("bayss"));
        QVERIFY(success.arguments().at(0).toBool());
        QVERIFY(success.arguments().at(1).toByteArray().startsWith("%PDF-"));
        identity.clientKey = "wrong-key";
        const QDBusMessage deniedKey = call(client, "Compile", args);
        QVERIFY(!deniedKey.arguments().at(0).toBool());
        QCOMPARE(deniedKey.arguments().at(3).toString(), QString("unauthorized"));
        identity.clientKey = "same-key";
        identity.clientBinary = "/usr/bin/untrusted";
        QCOMPARE(call(client, "Compile", args).arguments().at(3).toString(), QString("unauthorized"));
        identity.clientBinary = "/opt/app/ru.abedul.abedul/1.0/bin/ru.abedul.abedul";
        QVERIFY(call(client, "Compile", args).arguments().at(0).toBool());

        write(m_launcher, "#!/bin/sh\n"
              "if [ ! -f \"$2/packages/preview/test/0.1.0/lib.typ\" ]; then\n"
              "echo 'main.typ:1:8: error: failed to download package (https://packages.typst.org/preview/test-0.1.0.tar.gz: Dns Failed)'\n"
              "exit 1; fi\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n", true);
        PackageStatusReceiver statusReceiver;
        QSignalSpy dbusProgress(&statusReceiver, &PackageStatusReceiver::status);
        QVERIFY(client.connect(QString(), QStringLiteral("/ru/abedul/typst"),
                               QStringLiteral("ru.abedul.typst"), QStringLiteral("PackageStatus"),
                               &statusReceiver,
                               SLOT(receive(QString,QString,QString,quint64,quint64))));
        packageNetwork.responseDelay = 1000;
        QDBusMessage packageRequest = QDBusMessage::createMethodCall(QStringLiteral("ru.abedul.typst"),
            QStringLiteral("/ru/abedul/typst"), QStringLiteral("ru.abedul.typst"), QStringLiteral("Compile"));
        packageRequest.setArguments(args);
        QDBusPendingCallWatcher pendingCompile(client.asyncCall(packageRequest, 10000));
        QTRY_VERIFY(!dbusProgress.isEmpty());
        const QDBusMessage ownerProgress = call(client, "GetPackageProgress", {});
        QCOMPARE(ownerProgress.signature(), QString("ssstt"));
        QCOMPARE(ownerProgress.arguments().at(0).toString(), QString("downloading"));
        QCOMPARE(ownerProgress.arguments().at(1).toString(), QString("test:0.1.0"));
        const QVariantList emptyProgress{QString(), QString(), QString(), qulonglong(0), qulonglong(0)};
        const auto observer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "progress-observer");
        QCOMPARE(call(observer, "GetPackageProgress", {}).arguments(), emptyProgress);
        QDBusConnection::disconnectFromBus("progress-observer");
        QTRY_VERIFY(pendingCompile.isFinished());
        const QDBusMessage packageCompile = pendingCompile.reply();
        QCOMPARE(call(client, "GetPackageProgress", {}).arguments(), emptyProgress);
        QCOMPARE(packageCompile.signature(), QString("bayss"));
        QVERIFY(packageCompile.arguments().at(0).toBool());
        QVERIFY(dbusProgress.size() >= 5);
        QCOMPARE(dbusProgress.first().at(0).toString(), QStringLiteral("downloading"));
        QCOMPARE(dbusProgress.first().at(1).toString(), QStringLiteral("test:0.1.0"));
        QCOMPARE(dbusProgress.first().at(3).toULongLong(), qulonglong(0));
        QCOMPARE(dbusProgress.first().at(4).toULongLong(), qulonglong(0));
        bool forwardedBytesWithoutTotal = false;
        bool forwardedDownloadCompletion = false;
        bool forwardedContinue = false;
        for (const QVariantList &event : dbusProgress) {
            const QString state = event.at(0).toString();
            const qulonglong downloaded = event.at(3).toULongLong();
            const qulonglong total = event.at(4).toULongLong();
            if (state == QStringLiteral("downloading") && downloaded > 0 && total == 0)
                forwardedBytesWithoutTotal = true;
            if (state == QStringLiteral("installing") && downloaded == 0 && total == 0)
                forwardedDownloadCompletion = true;
            if (state == QStringLiteral("retrying") && downloaded == 0 && total == 0)
                forwardedContinue = true;
        }
        QVERIFY(forwardedBytesWithoutTotal);
        QVERIFY(forwardedDownloadCompletion);
        QVERIFY(forwardedContinue);
        client.disconnect(QString(), QStringLiteral("/ru/abedul/typst"),
                          QStringLiteral("ru.abedul.typst"), QStringLiteral("PackageStatus"),
                          &statusReceiver,
                          SLOT(receive(QString,QString,QString,quint64,quint64)));

        const QString cachedArchive = QDir(cachePath).filePath(QStringLiteral("preview-test.tar.gz"));
        const QString projectSentinel = QDir(cacheDirectory.path()).filePath(QStringLiteral("user-project.typ"));
        write(cachedArchive, "cached");
        write(projectSentinel, "project");
        identity.clientBinary = "/usr/bin/ru.abedul.typst";
        QLockFile cacheLock(QDir(cachePath).filePath(QStringLiteral("packages.lock")));
        QVERIFY(cacheLock.tryLock(0));
        const QDBusMessage lockedCache = call(client, "ClearCache", {});
        QVERIFY(!lockedCache.arguments().at(0).toBool());
        QCOMPARE(lockedCache.arguments().at(2).toString(), QString("busy"));
        QVERIFY(QFileInfo::exists(cachedArchive));
        cacheLock.unlock();
        identity.clientBinary = "/usr/bin/untrusted";
        const QDBusMessage unauthorizedCache = call(client, "ClearCache", {});
        QVERIFY(!unauthorizedCache.arguments().at(0).toBool());
        QCOMPARE(unauthorizedCache.arguments().at(2).toString(), QString("unauthorized"));
        QVERIFY(QFileInfo::exists(cachedArchive));
        identity.clientBinary = "/usr/bin/ru.abedul.typst";
        const QDBusMessage cleared = call(client, "ClearCache", {});
        QCOMPARE(cleared.signature(), QString("bts"));
        QVERIFY(cleared.arguments().at(0).toBool());
        QCOMPARE(cleared.arguments().at(1).toULongLong(),
                 qulonglong(package("test:0.1.0").size() + 6));
        QVERIFY(!QFileInfo::exists(cachedArchive));
        QVERIFY(QFileInfo::exists(projectSentinel));

#if defined(Q_OS_UNIX)
        const QString outsideFile = QDir(cacheDirectory.path()).filePath(QStringLiteral("outside.txt"));
        const QString cacheLink = QDir(cachePath).filePath(QStringLiteral("link"));
        write(cachedArchive, "must remain");
        write(outsideFile, "outside");
        QVERIFY(QFile::link(outsideFile, cacheLink));
        const QDBusMessage unsafeCache = call(client, "ClearCache", {});
        QVERIFY(!unsafeCache.arguments().at(0).toBool());
        QCOMPARE(unsafeCache.arguments().at(2).toString(), QString("storage"));
        QVERIFY(QFileInfo::exists(cachedArchive));
        QVERIFY(QFileInfo::exists(outsideFile));
        QVERIFY(QFile::remove(cacheLink));
#endif

        identity.clientBinary = "/usr/bin/ru.abedul.typst";
        write(cachedArchive, "controller");
        CacheController cacheController;
        QSignalSpy cacheFinished(&cacheController, &CacheController::finished);
        cacheController.clear();
        QVERIFY(cacheController.busy());
        QElapsedTimer cacheTimer;
        cacheTimer.start();
        while (cacheFinished.isEmpty() && cacheTimer.elapsed() < 10000)
            QTest::qWait(10);
        QCOMPARE(cacheFinished.size(), 1);
        QVERIFY(cacheFinished.first().at(0).toBool());
        QCOMPARE(cacheFinished.first().at(2).toULongLong(), qulonglong(10));
        cacheTimer.restart();
        while (cacheController.busy() && cacheTimer.elapsed() < 1000)
            QTest::qWait(10);
        QVERIFY(!cacheController.busy());
        QVERIFY(!QFileInfo::exists(cachedArchive));

        QSignalSpy busyChanges(&service, &TypstService::BusyChanged);
        write(m_launcher, "#!/bin/sh\nsleep 1\nprintf '%%PDF-1.7\\nfixture' > \"$2/output/abedul.pdf\"\n", true);
        write(cachedArchive, "busy");
        identity.clientBinary = "/usr/bin/ru.abedul.abedul";
        QDBusMessage compileRequest = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.typst"), QStringLiteral("/ru/abedul/typst"),
            QStringLiteral("ru.abedul.typst"), QStringLiteral("Compile"));
        compileRequest.setArguments(args);
        QDBusPendingCallWatcher compileWatcher(client.asyncCall(compileRequest, 10000));
        QElapsedTimer busyTimer;
        busyTimer.start();
        while (busyChanges.isEmpty() && busyTimer.elapsed() < 3000)
            QTest::qWait(10);
        QVERIFY(!busyChanges.isEmpty());
        QVERIFY(busyChanges.first().first().toBool());
        const QJsonObject busyProbe =
            QJsonDocument::fromJson(call(client, "Probe", {}).arguments().at(0).toString().toUtf8()).object();
        QVERIFY(busyProbe.value("busy").toBool());
        const QDBusMessage busyClear = call(client, "ClearCache", {});
        QVERIFY(!busyClear.arguments().at(0).toBool());
        QCOMPARE(busyClear.arguments().at(2).toString(), QString("busy"));
        QVERIFY(QFileInfo::exists(cachedArchive));
        busyTimer.restart();
        while (!compileWatcher.isFinished() && busyTimer.elapsed() < 10000)
            QTest::qWait(10);
        QVERIFY(compileWatcher.isFinished());
        QVERIFY(compileWatcher.reply().arguments().at(0).toBool());
        QVERIFY(busyChanges.count() >= 2);

        bus.unregisterObject("/ru/abedul/typst");
        bus.unregisterObject("/ru/omp/am");
        QVERIFY(bus.unregisterService("ru.abedul.typst"));
        QVERIFY(bus.unregisterService("ru.omp.am"));
        QDBusConnection::disconnectFromBus("test-client");
    }
    void wrongVersionProbe()
    {
        write(QDir(m_runtime).filePath("typst"), "#!/bin/sh\necho 'typst 0.14.0'\n", true);
        QObject object;
        TypstService service(&object, QDBusConnection::sessionBus(), m_launcher, m_runtime);
        const QJsonObject probe = QJsonDocument::fromJson(service.Probe().toUtf8()).object();
        QVERIFY(!probe.value("ready").toBool());
        QCOMPARE(probe.value("version").toString(), QString("0.14.0"));
    }
    void actualRuntime()
    {
        const QString runtime = QString::fromLocal8Bit(qgetenv("TYPST_TEST_RUNTIME"));
        if (runtime.isEmpty())
            QSKIP("Set TYPST_TEST_RUNTIME to the official v0.15.1 host runtime directory.");
        const QString launcher = QDir(QCoreApplication::applicationDirPath()).filePath("ru.abedul.typst-launcher");
        QObject object;
        TypstService service(&object, QDBusConnection::sessionBus(), launcher, runtime);
        const QJsonObject probe = QJsonDocument::fromJson(service.Probe().toUtf8()).object();
        QVERIFY2(probe.value("ready").toBool(), qPrintable(probe.value("reason").toString()));
        QCOMPARE(probe.value("version").toString(), QString("0.15.1"));
        CompileJob job;
        QSignalSpy finished(&job, &CompileJob::finished);
        job.start(launcher, runtime, "chapter/main.typ",
                  {{"chapter/main.typ", "#include \"../text.typ\""}, {"text.typ", "= Offline Typst"}});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(finished.at(0).at(0).toBool(), qPrintable(finished.at(0).at(2).toString()));
        QVERIFY(finished.at(0).at(1).toByteArray().startsWith("%PDF-"));
    }
};

QTEST_GUILESS_MAIN(PluginTests)
#include "plugin_tests.moc"
