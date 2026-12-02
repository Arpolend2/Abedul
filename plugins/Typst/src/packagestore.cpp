#include "packagestore.h"
#include "packagearchive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTemporaryDir>

namespace {
const qint64 MaxRequestArchives = 32 * 1024 * 1024;
const qint64 MaxRequestExpanded = 128 * 1024 * 1024;
const qint64 MaxStorageBytes = 128 * 1024 * 1024;

bool fail(QString *error, const QString &detail)
{
    *error = detail;
    return false;
}

QString archiveName(const QString &spec)
{
    QString name = spec;
    name.replace(QLatin1Char(':'), QLatin1Char('-'));
    return name + QStringLiteral(".tar.gz");
}
}

PackageStore::PackageStore(QObject *parent, QNetworkAccessManager *network)
    : QObject(parent), m_network(network ? network : new QNetworkAccessManager(this))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_timeout = true;
        cancel();
    });
}

void PackageStore::obtain(const QString &spec, const QString &storage,
                          const QString &destination, int timeoutMs)
{
    if (m_active) {
        qWarning("Typst package download is already active");
        return;
    }
    m_active = true;
    m_spec = spec;
    m_storage = storage;
    m_destination = destination;
    m_large = false;
    m_timeout = false;
    m_bytes.clear();
    if (!PackageArchive::validSpec(spec) || timeoutMs <= 0) {
        complete(false, QStringLiteral("compile"), QStringLiteral("Invalid package name/version or download deadline."));
        return;
    }
    const QFileInfo root(storage);
    if (!root.isAbsolute() || root.isSymLink() || !QDir().mkpath(storage)
            || !QFileInfo(storage).isDir()) {
        complete(false, QStringLiteral("storage"), QStringLiteral("The Typst package cache is unavailable."));
        return;
    }
    const QString path = QDir(storage).filePath(archiveName(spec));
    const QFileInfo cached(path);
    if (cached.exists() || cached.isSymLink()) {
        QFile file(path);
        if (cached.isSymLink() || !cached.isFile() || cached.size() > PackageArchive::MaxCompressedBytes
                || !file.open(QIODevice::ReadOnly)) {
            complete(false, QStringLiteral("storage"), QStringLiteral("The cached Typst package is unsafe or unreadable."));
            return;
        }
        const QByteArray bytes = file.read(PackageArchive::MaxCompressedBytes + 1);
        QString error;
        emit status(QStringLiteral("cached"), spec, QString(), bytes.size(), bytes.size());
        if (file.error() != QFileDevice::NoError || !install(bytes, &error)) {
            complete(false, QStringLiteral("storage"), error.isEmpty()
                     ? QStringLiteral("Could not read the cached Typst package.") : error);
            return;
        }
        complete(true, QString(), QString());
        return;
    }
    const QUrl url(QStringLiteral("https://packages.typst.org/preview/") + archiveName(spec));
    QNetworkRequest request(url);
#if QT_VERSION >= QT_VERSION_CHECK(5, 9, 0)
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
#endif
    request.setRawHeader("Accept-Encoding", "identity");
    m_timer.start(qMin(timeoutMs, 20000));
    emit status(QStringLiteral("downloading"), spec, QString(), 0, 0);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    if (!reply) {
        complete(false, QStringLiteral("compile"), QStringLiteral("Could not create the Typst download request."));
        return;
    }
    reply->setReadBufferSize(PackageArchive::MaxCompressedBytes + 1);
    connect(reply, &QNetworkReply::readyRead, this, &PackageStore::read);
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        emit status(QStringLiteral("downloading"), m_spec, QString(),
                    qMax<qint64>(0, received), qMax<qint64>(0, total));
        if (total > PackageArchive::MaxCompressedBytes || total > MaxRequestArchives - m_compressed) {
            m_large = true;
            cancel();
        }
    });
    connect(reply, &QNetworkReply::finished, this, &PackageStore::downloaded);
    if (m_reply == reply && reply->isFinished())
        downloaded();
}

void PackageStore::cancel()
{
    if (m_reply)
        m_reply->abort();
}

void PackageStore::read()
{
    if (!m_reply || !m_reply->isOpen())
        return;
    const qint64 limit = qMin<qint64>(PackageArchive::MaxCompressedBytes,
                                    MaxRequestArchives - m_compressed);
    const QByteArray chunk = m_reply->read(qMax<qint64>(0, limit - m_bytes.size()) + 1);
    if (chunk.size() > limit - m_bytes.size()) {
        m_large = true;
        cancel();
    } else {
        m_bytes.append(chunk);
    }
}

void PackageStore::downloaded()
{
    QNetworkReply *reply = m_reply.data();
    if (!reply) {
        qWarning("Typst package reply disappeared");
        return;
    }
    disconnect(reply, nullptr, this, nullptr);
    read();
    m_timer.stop();
    m_reply.clear();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool redirected = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
    const auto code = reply->error();
    const QString detail = reply->errorString().left(160);
    reply->deleteLater();
    if (m_large) {
        complete(false, QStringLiteral("compile"), QStringLiteral("Typst package download exceeds its size limit."));
    } else if (m_timeout) {
        complete(false, QStringLiteral("compile"), QStringLiteral("Typst package download timed out after at most 20 seconds."));
    } else if (redirected || status != 200 || code != QNetworkReply::NoError) {
        complete(false, QStringLiteral("compile"),
                 QStringLiteral("Could not download @preview/%1 from the official registry (HTTP %2): %3. "
                                "An uncached package requires Internet access; cached packages work offline.")
                 .arg(m_spec).arg(status).arg(detail));
    } else {
        QString error;
        if (!install(m_bytes, &error)) {
            complete(false, QStringLiteral("compile"), error);
        } else if (!save(m_bytes, &error)) {
            complete(false, QStringLiteral("storage"), error);
        } else {
            complete(true, QString(), QString());
        }
    }
}

bool PackageStore::install(const QByteArray &bytes, QString *error)
{
    if (bytes.size() > MaxRequestArchives - m_compressed)
        return fail(error, QStringLiteral("The request exceeds its 32 MiB package archive limit."));
    const QFileInfo root(m_destination);
    if (!root.isAbsolute() || root.isSymLink() || !QDir().mkpath(m_destination))
        return fail(error, QStringLiteral("The private package directory is unavailable."));
    const QString preview = QDir(m_destination).filePath(QStringLiteral("preview"));
    const QString parent = QDir(preview).filePath(m_spec.section(QLatin1Char(':'), 0, 0));
    if (QFileInfo(preview).isSymLink() || QFileInfo(parent).isSymLink() || !QDir().mkpath(parent))
        return fail(error, QStringLiteral("The private package namespace is unsafe."));
    QTemporaryDir staging(QDir(parent).filePath(QStringLiteral(".incoming-XXXXXX")));
    if (!staging.isValid())
        return fail(error, QStringLiteral("Could not stage the Typst package."));
    emit status(QStringLiteral("installing"), m_spec, QString(), 0, 0);
    qint64 expanded = 0;
    if (!PackageArchive::extract(bytes, m_spec, staging.path(), &expanded, error))
        return false;
    if (expanded > MaxRequestExpanded - m_expanded)
        return fail(error, QStringLiteral("The request exceeds its 128 MiB expanded package limit."));
    const QString destination = QDir(parent).filePath(m_spec.section(QLatin1Char(':'), 1, 1));
    if (QFileInfo(destination).exists() || QFileInfo(destination).isSymLink()
            || !QDir().rename(staging.path(), destination))
        return fail(error, QStringLiteral("Could not atomically install the Typst package."));
    staging.setAutoRemove(false);
    m_compressed += bytes.size();
    m_expanded += expanded;
    return true;
}

bool PackageStore::save(const QByteArray &bytes, QString *error)
{
    const QString lockPath = QDir(m_storage).filePath(QStringLiteral("packages.lock"));
    if (QFileInfo(lockPath).isSymLink())
        return fail(error, QStringLiteral("The Typst cache lock is unsafe."));
    QLockFile lock(lockPath);
    if (!lock.tryLock(0))
        return fail(error, QStringLiteral("The Typst cache is busy or cannot be locked."));
    qint64 total = bytes.size();
    int count = 0;
    for (const QFileInfo &file : QDir(m_storage).entryInfoList(
             QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        if (file.isSymLink() || !file.isFile())
            return fail(error, QStringLiteral("The Typst cache contains unsafe entries."));
        if (file.fileName() == QStringLiteral("packages.lock"))
            continue;
        if (file.size() > MaxStorageBytes - total || ++count >= 512)
            return fail(error, QStringLiteral("The Typst cache is full (128 MiB or 512 packages)."));
        total += file.size();
    }
    QSaveFile file(QDir(m_storage).filePath(archiveName(m_spec)));
    const QFileInfo destination(file.fileName());
    if (destination.exists() || destination.isSymLink())
        return fail(error, QStringLiteral("The package cache changed during download; retry compilation."));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)
            || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
            || file.write(bytes) != bytes.size() || !file.commit())
        return fail(error, QStringLiteral("Could not atomically save the Typst package cache."));
    return true;
}

void PackageStore::complete(bool ok, const QString &error, const QString &detail)
{
    m_timer.stop();
    m_active = false;
    if (!ok)
        emit status(QStringLiteral("error"), m_spec, detail, 0, 0);
    emit finished(ok, error, detail);
}
