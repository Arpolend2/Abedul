#include "texinstaller.h"

#include "texcatalog.h"
#include "texarchive.h"
#include "texdownload.h"
#include "texstore.h"
#include "texverification.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QDirIterator>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <cstring>
#include <functional>

namespace {
struct FakeResponse
{
    int status;
    QUrl redirect;
    QByteArray body;
    QNetworkReply::NetworkError error;
};

class FakeReply : public QNetworkReply
{
public:
    FakeReply(const QNetworkRequest &request, QNetworkAccessManager::Operation operation,
              const FakeResponse &response, QObject *parent)
        : QNetworkReply(parent), m_body(response.body)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(operation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        if (!response.redirect.isEmpty())
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
        if (response.error != QNetworkReply::NoError)
            setError(response.error, QStringLiteral("controlled network failure"));
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this]() {
            if (!m_body.isEmpty()) {
                emit readyRead();
                emit downloadProgress(m_body.size(), m_body.size());
            }
            m_finished = true;
            setFinished(true);
            emit finished();
        });
    }

    void abort() override
    {
        if (m_finished)
            return;
        m_finished = true;
        setError(QNetworkReply::OperationCanceledError, QStringLiteral("aborted"));
        setFinished(true);
        emit finished();
    }

    qint64 bytesAvailable() const override
    {
        return m_body.size() - m_offset + QNetworkReply::bytesAvailable();
    }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const qint64 remaining = m_body.size() - m_offset;
        if (remaining <= 0)
            return -1;
        const qint64 count = qMin(remaining, maxSize);
        std::memcpy(data, m_body.constData() + m_offset, static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

private:
    QByteArray m_body;
    qint64 m_offset = 0;
    bool m_finished = false;
};

class FakeNetworkAccessManager : public QNetworkAccessManager
{
public:
    using ResponseFactory = std::function<FakeResponse(const QUrl &)>;

    explicit FakeNetworkAccessManager(const ResponseFactory &factory)
        : m_factory(factory)
    {
    }

    QList<QUrl> requests() const
    {
        return m_requests;
    }

protected:
    QNetworkReply *createRequest(QNetworkAccessManager::Operation operation,
                                 const QNetworkRequest &request, QIODevice *) override
    {
        m_requests.append(request.url());
        return new FakeReply(request, operation, m_factory(request.url()), this);
    }

private:
    ResponseFactory m_factory;
    QList<QUrl> m_requests;
};

struct InstallerFixture
{
    QString root;
    QString verifier;
    QByteArray catalog;
    QByteArray checksum;
    QByteArray signature;
    QByteArray bundledCatalog;
    QByteArray bundledChecksum;
    QByteArray keyring;
    QList<TexCatalog::Package> packages;
    QHash<QString, QByteArray> archives;
};

bool readFile(const QString &path, QByteArray *contents)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *contents = file.readAll();
    return file.error() == QFileDevice::NoError;
}

bool loadFixture(InstallerFixture *fixture, QString *error)
{
    fixture->root = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_INSTALLER_FIXTURE_DIR"));
    fixture->verifier = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_GPGV"));
    if (fixture->root.isEmpty() || fixture->verifier.isEmpty()) {
        *error = QStringLiteral("Set ABEDUL_TEST_INSTALLER_FIXTURE_DIR and ABEDUL_TEST_GPGV.");
        return false;
    }
    if (!readFile(QDir(fixture->root).filePath(QStringLiteral("texlive.tlpdb")), &fixture->catalog)
            || !readFile(QDir(fixture->root).filePath(QStringLiteral("texlive.tlpdb.sha512")),
                         &fixture->checksum)
            || !readFile(QDir(fixture->root).filePath(QStringLiteral("texlive.tlpdb.sha512.asc")),
                         &fixture->signature)
            || !readFile(QDir(fixture->root).filePath(QStringLiteral("bundled-tlpdb")),
                         &fixture->bundledCatalog)
            || !readFile(QDir(fixture->root).filePath(QStringLiteral("pubring.gpg")),
                         &fixture->keyring)) {
        *error = QStringLiteral("The installer fixture is missing signed catalog or bundled TeX files.");
        return false;
    }
    const QFileInfo verifierInfo(fixture->verifier);
    if (!verifierInfo.isAbsolute() || !verifierInfo.isFile() || !verifierInfo.isExecutable()) {
        *error = QStringLiteral("The installer fixture verifier is not executable.");
        return false;
    }

    QSet<QString> installed;
    static const QRegularExpression namePattern(QStringLiteral("^name ([A-Za-z0-9][A-Za-z0-9_.+-]{0,127})$"));
    for (const QByteArray &line : fixture->bundledCatalog.split('\n')) {
        const QRegularExpressionMatch match = namePattern.match(QString::fromLatin1(line.trimmed()));
        if (match.hasMatch())
            installed.insert(match.captured(1));
    }
    TexCatalog catalog;
    if (!catalog.load(fixture->catalog, error)
            || !catalog.resolveFile(QStringLiteral("braket.sty"), installed,
                                    &fixture->packages, error)
            || fixture->packages.isEmpty())
        return false;
    for (const TexCatalog::Package &package : fixture->packages) {
        QByteArray archive;
        const QString path = QDir(fixture->root).filePath(
            QStringLiteral("archive/") + package.name + QStringLiteral(".tar.xz"));
        if (!readFile(path, &archive)) {
            *error = QStringLiteral("Missing archive fixture for TeX Live package %1.").arg(package.name);
            return false;
        }
        fixture->archives.insert(package.name, archive);
    }
    fixture->bundledChecksum = QCryptographicHash::hash(
        fixture->bundledCatalog, QCryptographicHash::Sha512).toHex()
            + QByteArrayLiteral("  texlive.tlpdb\n");
    return true;
}

bool prepareTexRoot(const InstallerFixture &fixture, const QString &workspace, QString *texRoot)
{
    *texRoot = QDir(workspace).filePath(QStringLiteral("texroot"));
    const QString gpgDirectory = QDir(*texRoot).filePath(QStringLiteral("tlpkg/gpg"));
    return QDir().mkpath(gpgDirectory)
            && QFile::copy(QDir(fixture.root).filePath(QStringLiteral("bundled-tlpdb")),
                           QDir(*texRoot).filePath(QStringLiteral("tlpkg/texlive.tlpdb")))
            && QFile::copy(QDir(fixture.root).filePath(QStringLiteral("pubring.gpg")),
                           QDir(gpgDirectory).filePath(QStringLiteral("pubring.gpg")));
}

QUrl mirrorRedirect(const QUrl &selectorUrl, const QString &host)
{
    QUrl target = selectorUrl;
    target.setHost(host);
    return target;
}

FakeResponse success(const QByteArray &body)
{
    return FakeResponse{200, QUrl(), body, QNetworkReply::NoError};
}

FakeResponse networkFailure()
{
    return FakeResponse{503, QUrl(), QByteArray(), QNetworkReply::RemoteHostClosedError};
}

class InstallerResponses
{
public:
    enum Mode {
        BadsigAndArchiveFallback,
        NetworkFailover,
        Exhausted,
        StaleCatalogUntilRefresh
    };

    InstallerResponses(const InstallerFixture &fixture, Mode mode)
        : m_fixture(fixture), m_mode(mode)
    {
    }

    FakeResponse respond(const QUrl &url)
    {
        const QString path = url.path();
        if (url.host() == QStringLiteral("mirror.ctan.org")) {
            if (m_mode == StaleCatalogUntilRefresh)
                return FakeResponse{307, mirrorRedirect(url, m_mirrors.at(m_nextMirror++ % m_mirrors.size())),
                                    QByteArray(), QNetworkReply::NoError};
            if (m_nextMirror >= m_mirrors.size())
                return networkFailure();
            return FakeResponse{307, mirrorRedirect(url, m_mirrors.at(m_nextMirror++)),
                                QByteArray(), QNetworkReply::NoError};
        }
        if (m_mode == Exhausted)
            return networkFailure();
        if (m_mode == NetworkFailover && url.host() == QStringLiteral("mirror-a.example"))
            return networkFailure();
        if (m_mode == BadsigAndArchiveFallback && url.host() == QStringLiteral("mirror-a.example")) {
            if (path.endsWith(QStringLiteral("/tlpkg/texlive.tlpdb.sha512")))
                return success(m_fixture.bundledChecksum);
            if (path.endsWith(QStringLiteral("/tlpkg/texlive.tlpdb")))
                return success(m_fixture.bundledCatalog);
        }
        if (path.endsWith(QStringLiteral("/tlpkg/texlive.tlpdb.sha512")))
            return success(m_fixture.checksum);
        if (path.endsWith(QStringLiteral("/tlpkg/texlive.tlpdb.sha512.asc")))
            return success(m_fixture.signature);
        if (path.endsWith(QStringLiteral("/tlpkg/texlive.tlpdb"))) {
            m_catalogRequested = true;
            return success(m_fixture.catalog);
        }
        if (path.contains(QStringLiteral("/archive/"))) {
            const QString package = QFileInfo(path).completeBaseName().remove(QStringLiteral(".tar"));
            const QByteArray archive = m_fixture.archives.value(package);
            if (archive.isEmpty())
                return FakeResponse{404, QUrl(), QByteArray(), QNetworkReply::ContentNotFoundError};
            int &count = m_archiveRequests[url.host()];
            ++count;
            if ((m_mode == BadsigAndArchiveFallback
                    && url.host() == QStringLiteral("mirror-b.example") && count == 1)
                    || (m_mode == StaleCatalogUntilRefresh && !m_catalogRequested)) {
                QByteArray altered = archive;
                altered[0] = static_cast<char>(altered.at(0) ^ 1);
                return success(altered);
            }
            return success(archive);
        }
        return FakeResponse{404, QUrl(), QByteArray(), QNetworkReply::ContentNotFoundError};
    }

private:
    const InstallerFixture &m_fixture;
    Mode m_mode;
    QStringList m_mirrors{QStringLiteral("mirror-a.example"),
                          QStringLiteral("mirror-b.example"),
                          QStringLiteral("mirror-c.example")};
    QHash<QString, int> m_archiveRequests;
    int m_nextMirror = 0;
    bool m_catalogRequested = false;
};

bool verifySignatures(const InstallerFixture &fixture, QString *error)
{
    QTemporaryDir temporary;
    if (!temporary.isValid())
        return false;
    const QString checksumPath = QDir(temporary.path()).filePath(QStringLiteral("texlive.tlpdb.sha512"));
    const QString signaturePath = checksumPath + QStringLiteral(".asc");
    QFile checksumFile(checksumPath);
    QFile signatureFile(signaturePath);
    if (!checksumFile.open(QIODevice::WriteOnly)
            || checksumFile.write(fixture.checksum) != fixture.checksum.size())
        return false;
    checksumFile.close();
    if (!signatureFile.open(QIODevice::WriteOnly)
            || signatureFile.write(fixture.signature) != fixture.signature.size())
        return false;
    signatureFile.close();
    const QString keyring = QDir(fixture.root).filePath(QStringLiteral("pubring.gpg"));
    if (!TexVerification::verifyCatalog(QString(), QString(), QString(), fixture.verifier,
                                        keyring, signaturePath, checksumPath, fixture.catalog, error))
        return false;

    if (!checksumFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || checksumFile.write(fixture.bundledChecksum) != fixture.bundledChecksum.size())
        return false;
    checksumFile.close();
    QProcess verifier;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("HOME"), temporary.path());
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    verifier.setProcessEnvironment(environment);
    verifier.setStandardInputFile(QProcess::nullDevice());
    verifier.start(fixture.verifier, QStringList{QStringLiteral("--homedir"), temporary.path(),
                  QStringLiteral("--keyring"), keyring, QStringLiteral("--status-fd"),
                  QStringLiteral("1"), signaturePath, checksumPath});
    if (!verifier.waitForStarted(10000) || !verifier.waitForFinished(10000))
        return false;
    const QByteArray status = verifier.readAllStandardOutput();
    if (verifier.exitStatus() != QProcess::NormalExit || verifier.exitCode() == 0
            || !status.contains("[GNUPG:] BADSIG "))
        return false;
    return !TexVerification::verifyCatalog(QString(), QString(), QString(), fixture.verifier,
                                            keyring, signaturePath, checksumPath,
                                            fixture.bundledCatalog, error);
}

bool hasPackageRequests(const QList<QUrl> &requests, const QString &package)
{
    const QString suffix = QStringLiteral("/archive/") + package + QStringLiteral(".tar.xz");
    for (const QUrl &url : requests) {
        if (url.path().endsWith(suffix))
            return true;
    }
    return false;
}

int fullCatalogRequests(const QList<QUrl> &requests)
{
    int count = 0;
    for (const QUrl &url : requests) {
        if (url.path().endsWith(QStringLiteral("/tlpkg/texlive.tlpdb")))
            ++count;
    }
    return count;
}

bool copyCatalogCache(const QString &fromStorage, const QString &toStorage)
{
    const QDir from(QDir(fromStorage).filePath(QStringLiteral("catalog")));
    const QDir to(QDir(toStorage).filePath(QStringLiteral("catalog")));
    if (!QDir().mkpath(to.path()))
        return false;
    for (const QString &name : {QStringLiteral("texlive.tlpdb"), QStringLiteral("texlive.tlpdb.sha512"),
                                QStringLiteral("texlive.tlpdb.sha512.asc")}) {
        if (!QFile::copy(from.filePath(name), to.filePath(name)))
            return false;
    }
    return true;
}
}

class TexInstallerTests : public QObject
{
    Q_OBJECT

private slots:
    void retriesBadsigAndInstallsOnlyVerifiedArchive();
    void retriesNetworkFailure();
    void stopsAfterMirrorAttemptsAreExhausted();
    void reusesVerifiedCatalogWithinRequest();
    void reusesCatalogFromDiskUntilError();
    void installsPinnedCmSuper();
};

void TexInstallerTests::retriesBadsigAndInstallsOnlyVerifiedArchive()
{
    InstallerFixture fixture;
    QString fixtureError;
    if (!loadFixture(&fixture, &fixtureError))
        QSKIP(qPrintable(fixtureError));
    QString verificationError;
    QVERIFY2(verifySignatures(fixture, &verificationError),
             qPrintable(QStringLiteral("Signed fixture verification failed: ") + verificationError));

    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    QString texRoot;
    QVERIFY(prepareTexRoot(fixture, workspace.path(), &texRoot));
    InstallerResponses scenario(fixture, InstallerResponses::BadsigAndArchiveFallback);
    FakeNetworkAccessManager network([&scenario](const QUrl &url) { return scenario.respond(url); });
    const QString storage = QDir(workspace.path()).filePath(QStringLiteral("storage"));
    TexInstaller installer(QStringLiteral("braket.sty"), QString(), texRoot, storage, fixture.verifier,
                           QString(), 180000, &network, nullptr);
    QString error;

    QVERIFY2(installer.install(&error), qPrintable(error));
    TexStore store(storage);
    QVERIFY2(store.load(&error), qPrintable(error));
    for (const TexCatalog::Package &package : fixture.packages)
        QVERIFY2(store.installed().contains(package.name), qPrintable(package.name));
    const QList<QUrl> requests = network.requests();
    QVERIFY(hasPackageRequests(requests, fixture.packages.first().name));
    QCOMPARE(requests.first().host(), QStringLiteral("mirror.ctan.org"));
    const int badSignatureMirror = requests.indexOf(QUrl(QStringLiteral(
        "https://mirror-a.example/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512.asc")));
    const int validSignatureMirror = requests.indexOf(QUrl(QStringLiteral(
        "https://mirror-b.example/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512.asc")));
    const QString archiveSuffix = QStringLiteral("/systems/texlive/tlnet/archive/")
            + fixture.packages.first().name + QStringLiteral(".tar.xz");
    const int mismatchedArchiveMirror = requests.indexOf(
        QUrl(QStringLiteral("https://mirror-b.example") + archiveSuffix));
    const int verifiedArchiveMirror = requests.indexOf(
        QUrl(QStringLiteral("https://mirror-c.example") + archiveSuffix));
    QVERIFY(badSignatureMirror >= 0);
    QVERIFY(validSignatureMirror > badSignatureMirror);
    QVERIFY(mismatchedArchiveMirror >= 0);
    QVERIFY(verifiedArchiveMirror > mismatchedArchiveMirror);
    QDirIterator files(storage, QStringList{QStringLiteral("braket.sty")}, QDir::Files,
                       QDirIterator::Subdirectories);
    QVERIFY(files.hasNext());
    QVERIFY(QFileInfo::exists(QDir(storage).filePath(QStringLiteral("installed.json"))));
}

void TexInstallerTests::retriesNetworkFailure()
{
    InstallerFixture fixture;
    QString fixtureError;
    if (!loadFixture(&fixture, &fixtureError))
        QSKIP(qPrintable(fixtureError));
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    QString texRoot;
    QVERIFY(prepareTexRoot(fixture, workspace.path(), &texRoot));
    InstallerResponses scenario(fixture, InstallerResponses::NetworkFailover);
    FakeNetworkAccessManager network([&scenario](const QUrl &url) { return scenario.respond(url); });
    const QString storage = QDir(workspace.path()).filePath(QStringLiteral("storage"));
    TexInstaller installer(QStringLiteral("braket.sty"), QString(), texRoot, storage, fixture.verifier,
                           QString(), 180000, &network, nullptr);
    QString error;

    QVERIFY2(installer.install(&error), qPrintable(error));
    const QList<QUrl> requests = network.requests();
    QCOMPARE(requests.first().host(), QStringLiteral("mirror.ctan.org"));
    const int failedMirror = requests.indexOf(QUrl(QStringLiteral(
        "https://mirror-a.example/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512")));
    const int retryMirror = requests.indexOf(QUrl(QStringLiteral(
        "https://mirror-b.example/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512")));
    QVERIFY(failedMirror >= 0);
    QVERIFY(retryMirror > failedMirror);
}

void TexInstallerTests::stopsAfterMirrorAttemptsAreExhausted()
{
    InstallerFixture fixture;
    QString fixtureError;
    if (!loadFixture(&fixture, &fixtureError))
        QSKIP(qPrintable(fixtureError));
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    QString texRoot;
    QVERIFY(prepareTexRoot(fixture, workspace.path(), &texRoot));
    InstallerResponses scenario(fixture, InstallerResponses::Exhausted);
    FakeNetworkAccessManager network([&scenario](const QUrl &url) { return scenario.respond(url); });
    const QString storage = QDir(workspace.path()).filePath(QStringLiteral("storage"));
    TexInstaller installer(QStringLiteral("braket.sty"), QString(), texRoot, storage, fixture.verifier,
                           QString(), 180000, &network, nullptr);
    QString error;

    QVERIFY(!installer.install(&error));
    QCOMPARE(error, QStringLiteral("Could not download TeX Live data: controlled network failure"));
    const QList<QUrl> requests = network.requests();
    int selectorRequests = 0;
    for (const QUrl &url : requests) {
        if (url.host() == QStringLiteral("mirror.ctan.org"))
            ++selectorRequests;
    }
    QCOMPARE(selectorRequests, static_cast<int>(TexDownload::MaxMirrorAttempts));
    QCOMPARE(requests.at(1).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(requests.at(3).host(), QStringLiteral("mirror-b.example"));
    QCOMPARE(requests.at(5).host(), QStringLiteral("mirror-c.example"));
    QVERIFY(!QFileInfo::exists(QDir(storage).filePath(QStringLiteral("installed.json"))));
    QVERIFY(installer.verifiedCatalog().isEmpty());
}

void TexInstallerTests::reusesVerifiedCatalogWithinRequest()
{
    InstallerFixture fixture;
    QString fixtureError;
    if (!loadFixture(&fixture, &fixtureError))
        QSKIP(qPrintable(fixtureError));
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    QString texRoot;
    QVERIFY(prepareTexRoot(fixture, workspace.path(), &texRoot));
    const auto catalogRequests = [](const QList<QUrl> &requests) {
        int count = 0;
        for (const QUrl &url : requests) {
            if (url.path().contains(QStringLiteral("/tlpkg/texlive.tlpdb")))
                ++count;
        }
        return count;
    };

    InstallerResponses firstScenario(fixture, InstallerResponses::NetworkFailover);
    FakeNetworkAccessManager firstNetwork([&firstScenario](const QUrl &url) {
        return firstScenario.respond(url);
    });
    TexInstaller first(QStringLiteral("braket.sty"), QString(), texRoot,
                       QDir(workspace.path()).filePath(QStringLiteral("first")), fixture.verifier,
                       QString(), 180000, &firstNetwork, nullptr);
    QString error;
    QVERIFY2(first.install(&error), qPrintable(error));
    QCOMPARE(first.verifiedCatalog(), fixture.catalog);
    QVERIFY(catalogRequests(firstNetwork.requests()) > 0);

    InstallerResponses secondScenario(fixture, InstallerResponses::NetworkFailover);
    FakeNetworkAccessManager secondNetwork([&secondScenario](const QUrl &url) {
        return secondScenario.respond(url);
    });
    const QString storage = QDir(workspace.path()).filePath(QStringLiteral("second"));
    TexInstaller second(QStringLiteral("braket.sty"), QString(), texRoot, storage, fixture.verifier,
                        QString(), 180000, &secondNetwork, nullptr);
    second.setVerifiedCatalog(first.verifiedCatalog());
    QVERIFY2(second.install(&error), qPrintable(error));
    QCOMPARE(catalogRequests(secondNetwork.requests()), 0);
    QVERIFY(hasPackageRequests(secondNetwork.requests(), fixture.packages.first().name));
    TexStore store(storage);
    QVERIFY2(store.load(&error), qPrintable(error));
    for (const TexCatalog::Package &package : fixture.packages)
        QVERIFY2(store.installed().contains(package.name), qPrintable(package.name));
}

void TexInstallerTests::reusesCatalogFromDiskUntilError()
{
    InstallerFixture fixture;
    QString fixtureError;
    if (!loadFixture(&fixture, &fixtureError))
        QSKIP(qPrintable(fixtureError));
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    QString texRoot;
    QVERIFY(prepareTexRoot(fixture, workspace.path(), &texRoot));
    QString error;
    const auto install = [&](const QString &storageName, InstallerResponses::Mode mode, QList<QUrl> *requests) {
        InstallerResponses scenario(fixture, mode);
        FakeNetworkAccessManager network([&scenario](const QUrl &url) { return scenario.respond(url); });
        TexInstaller installer(QStringLiteral("braket.sty"), QString(), texRoot,
                               QDir(workspace.path()).filePath(storageName), fixture.verifier,
                               QString(), 180000, &network, nullptr);
        const bool ok = installer.install(&error);
        *requests = network.requests();
        return ok;
    };
    const QString first = QDir(workspace.path()).filePath(QStringLiteral("first"));
    QList<QUrl> requests;
    QVERIFY2(install(QStringLiteral("first"), InstallerResponses::NetworkFailover, &requests), qPrintable(error));
    QCOMPARE(fullCatalogRequests(requests), 1);
    QFile cached(QDir(first).filePath(QStringLiteral("catalog/texlive.tlpdb")));
    QVERIFY(cached.open(QIODevice::ReadOnly));
    QCOMPARE(cached.readAll(), fixture.catalog);
    cached.close();

    const QString reused = QDir(workspace.path()).filePath(QStringLiteral("reused"));
    QVERIFY(copyCatalogCache(first, reused));
    QVERIFY2(install(QStringLiteral("reused"), InstallerResponses::NetworkFailover, &requests), qPrintable(error));
    QCOMPARE(fullCatalogRequests(requests), 0);
    QVERIFY(hasPackageRequests(requests, fixture.packages.first().name));

    const QString stale = QDir(workspace.path()).filePath(QStringLiteral("stale"));
    QVERIFY(copyCatalogCache(first, stale));
    QVERIFY2(install(QStringLiteral("stale"), InstallerResponses::StaleCatalogUntilRefresh, &requests),
             qPrintable(error));
    QCOMPARE(fullCatalogRequests(requests), 1);
    int refreshed = -1;
    for (int i = 0; i < requests.size() && refreshed < 0; ++i) {
        if (requests.at(i).path().endsWith(QStringLiteral("/tlpkg/texlive.tlpdb")))
            refreshed = i;
    }
    QVERIFY(refreshed > 0);
    QVERIFY(hasPackageRequests(requests.mid(0, refreshed), fixture.packages.first().name));
    QVERIFY(hasPackageRequests(requests.mid(refreshed), fixture.packages.first().name));
    TexStore store(stale);
    QVERIFY2(store.load(&error), qPrintable(error));
    for (const TexCatalog::Package &package : fixture.packages)
        QVERIFY2(store.installed().contains(package.name), qPrintable(package.name));

    const QString corrupt = QDir(workspace.path()).filePath(QStringLiteral("corrupt"));
    QVERIFY(copyCatalogCache(first, corrupt));
    QFile damaged(QDir(corrupt).filePath(QStringLiteral("catalog/texlive.tlpdb")));
    QVERIFY(damaged.open(QIODevice::ReadWrite));
    QVERIFY(damaged.seek(10));
    QVERIFY(damaged.write("#") == 1);
    damaged.close();
    QVERIFY2(install(QStringLiteral("corrupt"), InstallerResponses::NetworkFailover, &requests), qPrintable(error));
    QCOMPARE(fullCatalogRequests(requests), 1);
    QVERIFY(damaged.open(QIODevice::ReadOnly));
    QCOMPARE(damaged.readAll(), fixture.catalog);
}

void TexInstallerTests::installsPinnedCmSuper()
{
    const QString archivePath = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_CM_SUPER_ARCHIVE"));
    const QString verifier = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_GPGV"));
    if (archivePath.isEmpty() || verifier.isEmpty())
        QSKIP("Set ABEDUL_TEST_CM_SUPER_ARCHIVE and ABEDUL_TEST_GPGV.");
    QByteArray archive;
    QVERIFY(readFile(archivePath, &archive));
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    const QString texRoot = QDir(workspace.path()).filePath(QStringLiteral("texroot"));
    QVERIFY(QDir().mkpath(QDir(texRoot).filePath(QStringLiteral("tlpkg"))));
    QFile bundled(QDir(texRoot).filePath(QStringLiteral("tlpkg/texlive.tlpdb")));
    QVERIFY(bundled.open(QIODevice::WriteOnly));
    QVERIFY(bundled.write("name placeholder\n") > 0);
    bundled.close();
    FakeNetworkAccessManager network([&archive](const QUrl &url) {
        if (url.host() == QStringLiteral("mirror.ctan.org"))
            return FakeResponse{307, mirrorRedirect(url, QStringLiteral("mirror-a.example")),
                                QByteArray(), QNetworkReply::NoError};
        return success(archive);
    });
    const QString storage = QDir(workspace.path()).filePath(QStringLiteral("storage"));
    TexInstaller installer(TexInstaller::cmSuperRequest(), QString(), texRoot, storage, verifier,
                           QString(), 180000, &network, nullptr);
    QString error;
    QVERIFY2(installer.install(&error), qPrintable(error));
    QCOMPARE(network.requests().size(), 2);
    QVERIFY(network.requests().last().path().endsWith(QStringLiteral("/archive/cm-super.tar.xz")));
    TexStore store(storage);
    QVERIFY2(store.load(&error), qPrintable(error));
    QVERIFY(store.installed().contains(QStringLiteral("cm-super")));
    QDirIterator fonts(storage, QStringList{QStringLiteral("sfrm1000.pfb")}, QDir::Files,
                       QDirIterator::Subdirectories);
    QVERIFY(fonts.hasNext());
    TexInstaller again(TexInstaller::cmSuperRequest(), QString(), texRoot, storage, verifier,
                       QString(), 180000, &network, nullptr);
    QVERIFY(!again.install(&error));
    QCOMPARE(network.requests().size(), 2);

    QTemporaryDir otherOutput;
    QVERIFY(otherOutput.isValid());
    TexCatalog::Package otherPackage;
    otherPackage.name = QStringLiteral("other");
    otherPackage.archiveSize = archive.size();
    otherPackage.archiveSha512 = QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex();
    QVERIFY(!TexArchive::extract(archive, otherPackage, otherOutput.path(), &error));
    QVERIFY(error.contains(QStringLiteral("too large")));

    FakeNetworkAccessManager badNetwork([](const QUrl &url) {
        if (url.host() == QStringLiteral("mirror.ctan.org"))
            return FakeResponse{307, mirrorRedirect(url, QStringLiteral("mirror-b.example")),
                                QByteArray(), QNetworkReply::NoError};
        return success(QByteArrayLiteral("invalid archive"));
    });
    const QString badStorage = QDir(workspace.path()).filePath(QStringLiteral("bad-storage"));
    TexInstaller invalid(TexInstaller::cmSuperRequest(), QString(), texRoot, badStorage, verifier,
                         QString(), 180000, &badNetwork, nullptr);
    QVERIFY(!invalid.install(&error));
    QVERIFY(!QFileInfo::exists(QDir(badStorage).filePath(QStringLiteral("installed.json"))));
}

QTEST_GUILESS_MAIN(TexInstallerTests)
#include "texinstaller_tests.moc"
