#include "texinstaller.h"

#include "texcatalog.h"
#include "texarchive.h"
#include "texdownload.h"
#include "texstore.h"
#include "texverification.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

namespace {
const int MaxCatalogBytes = 32 * 1024 * 1024;
const int MaxArchiveBytes = 32 * 1024 * 1024;
const int MaxCmSuperArchiveBytes = 80 * 1024 * 1024;
const qint64 CmSuperArchiveSize = 64562404;
const char CmSuperSha512[] =
        "45638ebf4ef2ffb7c4b74669ea089a9f8d3ab4b98e555b3f9b2e9bd9732b48fd"
        "ba61dc91188e2c8962b8bfa3caaab31c10d1ccd3e0aa9e26197b148e59576f8f";
const int MaxPackagesPerRun = 64;
const char Repository[] = "https://mirror.ctan.org/systems/texlive/tlnet/";

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool writePrivateFile(const QString &path, const QByteArray &contents)
{
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly)
            && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && file.write(contents) == contents.size() && file.commit();
}

bool retryableCatalogVerificationError(const QString &error)
{
    return error == QStringLiteral("The TeX Live catalog checksum does not match.")
            || error == QStringLiteral("The TeX Live catalog signature is invalid.")
            || error == QStringLiteral("The TeX Live catalog signature is not trusted.");
}

bool retryableMirrorDownloadError(const QString &error)
{
    return error.startsWith(QStringLiteral("Could not download TeX Live data:"))
            || error == QStringLiteral("The TeX Live download timed out.")
            || error == QStringLiteral("The TeX Live download exceeds its size limit.")
            || error == QStringLiteral("The TeX Live download redirect is invalid.")
            || error == QStringLiteral("The CTAN selector did not resolve to a mirror.")
            || error == QStringLiteral("The CTAN selector returned a previously failed mirror.");
}

bool readCachedFile(const QString &path, int maximum, QByteArray *contents)
{
    const QFileInfo info(path);
    QFile file(path);
    if (!info.isFile() || info.isSymLink() || info.size() > maximum || !file.open(QIODevice::ReadOnly))
        return false;
    *contents = file.read(maximum + 1);
    return file.error() == QFileDevice::NoError && !contents->isEmpty() && contents->size() <= maximum;
}

bool readCachedCatalog(const QString &directory, QByteArray *checksum, QByteArray *signature,
                       QByteArray *catalog)
{
    const QFileInfo info(directory);
    if (!info.isDir() || info.isSymLink())
        return false;
    const QDir cache(directory);
    return readCachedFile(cache.filePath(QStringLiteral("texlive.tlpdb.sha512")), 1024, checksum)
            && readCachedFile(cache.filePath(QStringLiteral("texlive.tlpdb.sha512.asc")), 16384, signature)
            && readCachedFile(cache.filePath(QStringLiteral("texlive.tlpdb")), MaxCatalogBytes, catalog);
}

bool removeCatalogCache(const QString &directory)
{
    const QFileInfo info(directory);
    if (!info.exists() && !info.isSymLink())
        return true;
    if (info.isSymLink() || !info.isDir())
        return QFile::remove(directory);
    return QDir(directory).removeRecursively();
}

void saveCatalogCache(const QString &directory, const QByteArray &checksum, const QByteArray &signature,
                      const QByteArray &catalog)
{
    const QFileInfo info(directory);
    const QDir cache(directory);
    if ((info.exists() && (info.isSymLink() || !info.isDir())) || !QDir().mkpath(directory)
            || !writePrivateFile(cache.filePath(QStringLiteral("texlive.tlpdb")), catalog)
            || !writePrivateFile(cache.filePath(QStringLiteral("texlive.tlpdb.sha512.asc")), signature)
            || !writePrivateFile(cache.filePath(QStringLiteral("texlive.tlpdb.sha512")), checksum)) {
        qWarning("Could not save the verified TeX Live catalog");
        removeCatalogCache(directory);
    }
}

bool installationInterrupted(const QString &error)
{
    return error == QStringLiteral("The TeX package installation timed out or was cancelled.")
            || error == QStringLiteral("The TeX Live download was cancelled.");
}

bool installedDistributionPackages(const QString &texRoot, QSet<QString> *installed, QString *error)
{
    const QString path = QDir(texRoot).filePath(QStringLiteral("tlpkg/texlive.tlpdb"));
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() > MaxCatalogBytes || !file.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("The bundled TeX Live package database is unavailable."));
    const QByteArray contents = file.read(MaxCatalogBytes + 1);
    if (file.error() != QFileDevice::NoError || contents.size() > MaxCatalogBytes)
        return fail(error, QStringLiteral("Could not read the bundled TeX Live package database."));
    static const QRegularExpression namePattern(QStringLiteral("^name ([A-Za-z0-9][A-Za-z0-9_.+-]{0,127})$"));
    for (const QByteArray &line : contents.split('\n')) {
        const QRegularExpressionMatch match = namePattern.match(QString::fromLatin1(line.trimmed()));
        if (match.hasMatch())
            installed->insert(match.captured(1));
    }
    if (installed->isEmpty())
        return fail(error, QStringLiteral("The bundled TeX Live package database is empty."));
    return true;
}
}

TexInstaller::TexInstaller(const QString &file, const QString &runtimeRoot, const QString &texRoot,
                           const QString &storage,
                           const QString &verifier, const QString &launcher, int timeoutMs, QObject *parent)
    : TexInstaller(file, runtimeRoot, texRoot, storage, verifier, launcher, timeoutMs, nullptr, parent)
{
}

TexInstaller::TexInstaller(const QString &file, const QString &runtimeRoot, const QString &texRoot,
                           const QString &storage, const QString &verifier, const QString &launcher,
                           int timeoutMs, QNetworkAccessManager *networkManager, QObject *parent)
    : QThread(parent), m_file(file), m_runtimeRoot(runtimeRoot), m_texRoot(texRoot), m_storage(storage),
      m_verifier(verifier), m_launcher(launcher), m_networkManager(networkManager), m_timeoutMs(timeoutMs)
{
}

TexInstaller::~TexInstaller()
{
    requestInterruption();
    wait();
}

bool TexInstaller::succeeded() const
{
    return m_succeeded;
}

QString TexInstaller::error() const
{
    return m_error;
}

void TexInstaller::setVerifiedCatalog(const QByteArray &catalog)
{
    m_verifiedCatalog = catalog;
}

QByteArray TexInstaller::verifiedCatalog() const
{
    return m_verifiedCatalog;
}

QString TexInstaller::cmSuperRequest()
{
    return QStringLiteral("cm-super");
}

void TexInstaller::run()
{
    m_succeeded = install(&m_error);
    if (!m_succeeded)
        emit status(QStringLiteral("error"), QString(), m_error, 0, 0);
}

bool TexInstaller::install(QString *error)
{
    QElapsedTimer elapsed;
    elapsed.start();
    const QFileInfo verifier(m_verifier);
    if (m_timeoutMs <= 0 || !verifier.isAbsolute() || !verifier.isFile() || !verifier.isExecutable())
        return fail(error, QStringLiteral("The TeX Live signature verifier is unavailable."));
    if (!QDir().mkpath(m_storage))
        return fail(error, QStringLiteral("Could not create the TeX package storage directory."));
    TexStore store(m_storage);
    if (!store.load(error))
        return false;
    QSet<QString> installed = store.installed();
    if (!installedDistributionPackages(m_texRoot, &installed, error))
        return false;
    QTemporaryDir temporary;
    if (!temporary.isValid())
        return fail(error, QStringLiteral("Could not create a TeX Live download directory."));
    TexDownload downloader(m_networkManager);
    QString currentPackage;
    QString currentDetail;
    quint64 currentDownloaded = 0;
    quint64 currentTotal = 0;
    connect(&downloader, &TexDownload::progress, &downloader,
            [this, &currentPackage, &currentDetail, &currentDownloaded, &currentTotal](
                quint64 downloaded, quint64 total) {
        currentDownloaded = downloaded;
        currentTotal = total;
        emit status(QStringLiteral("downloading"), currentPackage, currentDetail, downloaded, total);
    });
    const auto download = [this, &elapsed, &downloader, &currentPackage, &currentDetail,
                           &currentDownloaded, &currentTotal, error](
            const QString &path, const QString &package, const QString &detail,
            qint64 limit, QByteArray *bytes) {
        const qint64 remaining = m_timeoutMs - elapsed.elapsed();
        if (remaining <= 0 || isInterruptionRequested())
            return fail(error, QStringLiteral("The TeX package installation timed out or was cancelled."));
        currentPackage = package;
        currentDetail = detail;
        currentDownloaded = 0;
        currentTotal = 0;
        emit status(QStringLiteral("downloading"), currentPackage, currentDetail, 0, 0);
        return downloader.get(QUrl(QString::fromLatin1(Repository) + path), limit, bytes, error,
                              static_cast<int>(qMin<qint64>(180000, remaining)));
    };
    if (m_file == cmSuperRequest()) {
        if (store.installed().contains(cmSuperRequest()))
            return fail(error, QStringLiteral("The CM-Super fonts are already installed."));
        TexCatalog::Package package;
        package.name = cmSuperRequest();
        package.archiveSize = CmSuperArchiveSize;
        package.archiveSha512 = QByteArray(CmSuperSha512);
        const QString path = QStringLiteral("archive/cm-super.tar.xz");
        downloader.beginRetryGroup();
        QByteArray archive;
        while (true) {
            if (!download(path, package.name, path, MaxCmSuperArchiveBytes, &archive)) {
                if (error && retryableMirrorDownloadError(*error) && downloader.retryOnAnotherMirror())
                    continue;
                return false;
            }
            if (!TexArchive::verify(archive, package, error)) {
                if (downloader.retryOnAnotherMirror())
                    continue;
                return false;
            }
            break;
        }
        emit status(QStringLiteral("installing"), package.name, path,
                    static_cast<quint64>(archive.size()), currentTotal);
        return store.begin(error) && store.add(package, archive, error) && store.commit(error);
    }
    const QString catalogName = QStringLiteral("TeX Live catalog");
    const QString checksumPath = QDir(temporary.path()).filePath(QStringLiteral("texlive.tlpdb.sha512"));
    const QString signaturePath = checksumPath + QStringLiteral(".asc");
    const QString keyring = QDir(m_texRoot).filePath(QStringLiteral("tlpkg/gpg/pubring.gpg"));
    const QString cacheDirectory = QDir(m_storage).filePath(QStringLiteral("catalog"));
    bool catalogReused = false;
    // The catalog is kept on disk and re-verified on every use; it is replaced only after an error.
    const auto obtainCatalog = [&](bool allowReuse) {
        emit status(QStringLiteral("resolving"), catalogName, QString(), 0, 0);
        QByteArray checksum;
        QByteArray signature;
        QByteArray catalogBytes;
        if (allowReuse) {
            if (!m_verifiedCatalog.isEmpty()) {
                catalogReused = true;
                return true;
            }
            if (readCachedCatalog(cacheDirectory, &checksum, &signature, &catalogBytes)) {
                QString cacheError;
                if (writePrivateFile(checksumPath, checksum) && writePrivateFile(signaturePath, signature)
                        && TexVerification::verifyCatalog(m_launcher, m_runtimeRoot, m_texRoot, m_verifier,
                                                          keyring, signaturePath, checksumPath,
                                                          catalogBytes, &cacheError)) {
                    m_verifiedCatalog = catalogBytes;
                    catalogReused = true;
                    return true;
                }
                removeCatalogCache(cacheDirectory);
            }
        }
        downloader.beginRetryGroup();
        while (true) {
            if (!download(QStringLiteral("tlpkg/texlive.tlpdb.sha512"), catalogName,
                          QStringLiteral("tlpkg/texlive.tlpdb.sha512"), 1024, &checksum)
                    || !download(QStringLiteral("tlpkg/texlive.tlpdb.sha512.asc"), catalogName,
                                 QStringLiteral("tlpkg/texlive.tlpdb.sha512.asc"), 16384, &signature)
                    || !download(QStringLiteral("tlpkg/texlive.tlpdb"), catalogName,
                                 QStringLiteral("tlpkg/texlive.tlpdb"), MaxCatalogBytes, &catalogBytes)) {
                if (error && retryableMirrorDownloadError(*error)
                        && downloader.retryOnAnotherMirror())
                    continue;
                return false;
            }
            emit status(QStringLiteral("resolving"), catalogName, currentDetail,
                        static_cast<quint64>(catalogBytes.size()), currentTotal);
            if (!writePrivateFile(checksumPath, checksum) || !writePrivateFile(signaturePath, signature))
                return fail(error, QStringLiteral("Could not save the TeX Live catalog signature."));
            if (TexVerification::verifyCatalog(m_launcher, m_runtimeRoot, m_texRoot, m_verifier, keyring,
                                               signaturePath, checksumPath, catalogBytes, error))
                break;
            if (!error || !retryableCatalogVerificationError(*error)
                    || !downloader.retryOnAnotherMirror())
                return false;
        }
        m_verifiedCatalog = catalogBytes;
        catalogReused = false;
        saveCatalogCache(cacheDirectory, checksum, signature, catalogBytes);
        return true;
    };
    const auto installPackages = [&](TexStore &store) {
        TexCatalog catalog;
        if (!catalog.load(m_verifiedCatalog, error))
            return false;
        QList<TexCatalog::Package> packages;
        if (!catalog.resolveFile(m_file, installed, &packages, error))
            return false;
        if (packages.isEmpty())
            return fail(error, QStringLiteral("The package providing %1 is already installed.").arg(m_file));
        if (packages.size() > MaxPackagesPerRun)
            return fail(error, QStringLiteral("Too many TeX packages are required."));
        if (!store.begin(error))
            return false;
        for (const TexCatalog::Package &package : packages) {
            if (elapsed.elapsed() >= m_timeoutMs || isInterruptionRequested())
                return fail(error, QStringLiteral("The TeX package installation timed out or was cancelled."));
            const QString archivePath = QStringLiteral("archive/") + package.name + QStringLiteral(".tar.xz");
            downloader.beginRetryGroup();
            while (true) {
                QByteArray archive;
                if (!download(archivePath, package.name, archivePath, MaxArchiveBytes, &archive)) {
                    if (error && retryableMirrorDownloadError(*error)
                            && downloader.retryOnAnotherMirror())
                        continue;
                    return false;
                }
                if (!TexArchive::verify(archive, package, error)) {
                    if (downloader.retryOnAnotherMirror())
                        continue;
                    return false;
                }
                currentDownloaded = static_cast<quint64>(archive.size());
                emit status(QStringLiteral("installing"), package.name, archivePath,
                            currentDownloaded, currentTotal);
                if (!store.add(package, archive, error))
                    return false;
                break;
            }
        }
        return store.commit(error);
    };

    if (!obtainCatalog(true))
        return false;
    if (installPackages(store))
        return true;
    if (!catalogReused || (error && installationInterrupted(*error)))
        return false;
    // A reused catalog may be outdated: refresh it once and retry with a clean transaction.
    const QString originalError = error ? *error : QString();
    const QByteArray previousCatalog = m_verifiedCatalog;
    m_verifiedCatalog.clear();
    if (!obtainCatalog(false)) {
        m_verifiedCatalog = previousCatalog;
        return fail(error, originalError);
    }
    TexStore retryStore(m_storage);
    return retryStore.load(error) && installPackages(retryStore);
}
