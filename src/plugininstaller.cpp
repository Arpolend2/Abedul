#include "plugininstaller.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>

namespace {
const qint64 metadataLimit = 2 * 1024 * 1024;
const qint64 packageLimit = qint64(1024) * 1024 * 1024;

bool safeUrl(const QUrl &url)
{
    const QString host = url.host().toLower();
    return url.isValid() && url.scheme() == QStringLiteral("https")
            && url.userInfo().isEmpty() && url.port() == -1 && !url.hasFragment()
            && (host == QStringLiteral("api.github.com")
                || host == QStringLiteral("github.com")
                || host == QStringLiteral("release-assets.githubusercontent.com")
                || host == QStringLiteral("objects.githubusercontent.com"));
}
}

PluginInstaller::PluginInstaller(const QString &architecture, QObject *parent,
                                 QNetworkAccessManager *network, const QString &downloadsPath)
    : QObject(parent), m_architecture(architecture), m_downloadsPath(downloadsPath),
      m_network(network ? network : &m_ownedNetwork)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(30000);
    m_deadline.setSingleShot(true);
    m_deadline.setInterval(30 * 60 * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this]() { fail(tr("The download timed out.")); });
    connect(&m_deadline, &QTimer::timeout, this, [this]() { fail(tr("The download timed out.")); });
}

PluginInstaller::~PluginInstaller()
{
    resetReply();
    delete m_file;
}

void PluginInstaller::download(const QString &plugin)
{
    if (m_busy)
        return;
    m_plugin = plugin;
    m_status.clear();
    m_error.clear();
    m_fileUrl = QUrl();
    m_received = m_total = 0;
    m_metadata.clear();
    m_hash.reset();
    m_latestRelease = QJsonObject();
    m_latestPublished = QDateTime();
    m_latestAmbiguous = false;
    m_page = 1;
    m_redirects = 0;
    m_downloading = false;
    if ((plugin != QStringLiteral("tinytex") && plugin != QStringLiteral("typst")
         && plugin != QStringLiteral("python"))
            || (m_architecture != QStringLiteral("aarch64") && m_architecture != QStringLiteral("armv7hl"))) {
        fail(tr("This build has no supported package identity or architecture."));
        return;
    }
    m_busy = true;
    m_status = tr("Checking the latest plugin release on GitHub…");
    emit changed();
    m_deadline.start();
    requestReleasePage();
}

void PluginInstaller::requestReleasePage()
{
    m_metadata.clear();
    m_redirects = 0;
    request(QUrl(QStringLiteral("https://api.github.com/repos/Arpolend2/Abedul/releases?per_page=100&page=%1")
                 .arg(m_page)));
}

void PluginInstaller::request(const QUrl &url)
{
    if (!safeUrl(url) || ++m_redirects > 6) {
        fail(tr("The release returned an unsafe or excessive redirect."));
        return;
    }
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Abedul");
    req.setRawHeader("Accept", "application/vnd.github+json");
#if QT_VERSION >= QT_VERSION_CHECK(5, 9, 0)
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
#endif
    m_reply = m_network->get(req);
    m_reply->setReadBufferSize(64 * 1024);
    connect(m_reply, &QNetworkReply::readyRead, this, &PluginInstaller::consume);
    connect(m_reply, &QNetworkReply::finished, this, &PluginInstaller::finishReply);
    m_timeout.start();
}

void PluginInstaller::consume()
{
    if (!m_reply || m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
        return;
    m_timeout.start();
    const QByteArray data = m_reply->readAll();
    if (!m_downloading) {
        m_metadata.append(data);
        if (m_metadata.size() > metadataLimit)
            fail(tr("Release metadata is too large."));
        return;
    }
    if (data.size() > m_total - m_received || !m_file || m_file->write(data) != data.size()) {
        fail(tr("The package is too large or could not be saved."));
        return;
    }
    m_hash.addData(data);
    m_received += data.size();
    emit changed();
}

void PluginInstaller::finishReply()
{
    if (!m_reply)
        return;
    const int statusCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl redirect = m_reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    if (!redirect.isEmpty() && statusCode >= 300 && statusCode < 400) {
        const QUrl next = m_reply->url().resolved(redirect);
        resetReply();
        request(next);
        return;
    }
    if (m_reply->error() != QNetworkReply::NoError || statusCode != 200) {
        const QString detail = m_reply->errorString();
        fail(tr("GitHub request failed: %1").arg(detail));
        return;
    }
    consume();
    if (!m_reply)
        return;
    resetReply();
    if (m_downloading) {
        if (m_received != m_total || m_hash.result().toHex() != m_digest) {
            fail(tr("Package size or SHA-256 does not match GitHub metadata."));
            return;
        }
        const QString path = m_file->fileName();
        if (!m_file->commit()) {
            fail(tr("Could not save the verified package."));
            return;
        }
        delete m_file;
        m_file = nullptr;
        m_fileUrl = QUrl::fromLocalFile(path);
        m_status = tr("Package downloaded and verified. Open it to install.");
        m_busy = false;
        m_deadline.stop();
        emit changed();
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(m_metadata, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray() || doc.array().size() > 100) {
        fail(tr("GitHub returned incomplete or invalid release metadata."));
        return;
    }
    const QJsonArray releases = doc.array();
    const QRegularExpression tagPattern(QStringLiteral("^%1-v[0-9]+\\.[0-9]+\\.[0-9]+-[0-9]+$")
                                        .arg(m_plugin));
    for (const QJsonValue &value : releases) {
        if (!value.isObject()) {
            fail(tr("GitHub returned incomplete or invalid release metadata."));
            return;
        }
        const QJsonObject candidate = value.toObject();
        const QString tag = candidate.value(QStringLiteral("tag_name")).toString();
        if (!tagPattern.match(tag).hasMatch())
            continue;
        if (!candidate.value(QStringLiteral("draft")).isBool()
                || !candidate.value(QStringLiteral("prerelease")).isBool()) {
            fail(tr("GitHub returned incomplete or invalid release metadata."));
            return;
        }
        if (candidate.value(QStringLiteral("draft")).toBool()
                || candidate.value(QStringLiteral("prerelease")).toBool())
            continue;
        const QDateTime published = QDateTime::fromString(
                    candidate.value(QStringLiteral("published_at")).toString(), Qt::ISODate);
        if (!published.isValid()) {
            fail(tr("GitHub returned incomplete or invalid release metadata."));
            return;
        }
        if (m_latestPublished.isValid() && published == m_latestPublished
                && tag != m_latestRelease.value(QStringLiteral("tag_name")).toString())
            m_latestAmbiguous = true;
        if (!m_latestPublished.isValid() || published > m_latestPublished) {
            m_latestPublished = published;
            m_latestRelease = candidate;
            m_latestAmbiguous = false;
        }
    }
    if (releases.size() == 100) {
        if (++m_page > 20) {
            fail(tr("There are too many GitHub releases to check."));
            return;
        }
        requestReleasePage();
        return;
    }
    if (m_latestRelease.isEmpty()) {
        fail(tr("No published release was found for this plugin."));
        return;
    }
    if (m_latestAmbiguous) {
        fail(tr("Could not identify a unique latest plugin release."));
        return;
    }
    selectPackage();
}

void PluginInstaller::selectPackage()
{
    const QJsonObject release = m_latestRelease;
    const QString tag = release.value(QStringLiteral("tag_name")).toString();
    const QJsonValue assetsValue = release.value(QStringLiteral("assets"));
    const QJsonArray assets = assetsValue.toArray();
    if (!assetsValue.isArray() || assets.size() >= 100) {
        fail(tr("GitHub returned incomplete or invalid release metadata."));
        return;
    }
    const QString version = tag.mid(m_plugin.size() + 2);
    const QString expectedName = QStringLiteral("ru.abedul.%1-%2.%3.rpm")
            .arg(m_plugin, version, m_architecture);
    int pluginCount = 0;
    QJsonObject selected;
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        if (name == expectedName) {
            ++pluginCount;
            selected = asset;
        }
    }
    if (pluginCount != 1) {
        fail(tr("No unique matching plugin package exists in this release (%1).").arg(expectedName));
        return;
    }
    m_assetName = selected.value(QStringLiteral("name")).toString();
    const QString digest = selected.value(QStringLiteral("digest")).toString();
    static const QRegularExpression digestPattern(QStringLiteral("^sha256:([0-9a-f]{64})$"));
    const auto digestMatch = digestPattern.match(digest);
    const QJsonValue size = selected.value(QStringLiteral("size"));
    const double sizeValue = size.toDouble(-1);
    const QString expectedUrl = QStringLiteral("https://github.com/Arpolend2/Abedul/releases/download/%1/%2")
            .arg(tag, m_assetName);
    if (!digestMatch.hasMatch() || !size.isDouble() || sizeValue < 1 || sizeValue > packageLimit
            || sizeValue != double(qint64(sizeValue))
            || selected.value(QStringLiteral("state")).toString() != QStringLiteral("uploaded")
            || selected.value(QStringLiteral("browser_download_url")).toString() != expectedUrl) {
        fail(tr("The plugin package has missing or invalid integrity metadata."));
        return;
    }
    m_digest = digestMatch.captured(1).toLatin1();
    m_total = qint64(sizeValue);
    const QString downloads = m_downloadsPath.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : m_downloadsPath;
    if (downloads.isEmpty() || !QDir().mkpath(downloads)) {
        fail(tr("The Downloads folder is unavailable."));
        return;
    }
    QString unique = QUuid::createUuid().toString();
    unique.remove(QLatin1Char('{'));
    unique.remove(QLatin1Char('}'));
    const QString path = QDir(downloads).filePath(unique + QLatin1Char('-') + m_assetName);
    m_file = new QSaveFile(path);
    m_file->setDirectWriteFallback(false);
    if (!m_file->open(QIODevice::WriteOnly)) {
        fail(tr("Could not write to the Downloads folder."));
        return;
    }
    m_downloading = true;
    m_redirects = 0;
    m_status = tr("Downloading plugin…");
    emit changed();
    request(QUrl(expectedUrl));
}

void PluginInstaller::resetReply()
{
    m_timeout.stop();
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void PluginInstaller::fail(const QString &message)
{
    resetReply();
    m_deadline.stop();
    if (m_file) {
        m_file->cancelWriting();
        delete m_file;
        m_file = nullptr;
    }
    m_busy = false;
    m_status.clear();
    m_error = message;
    emit changed();
}

void PluginInstaller::cancel()
{
    if (m_busy)
        fail(tr("Download cancelled."));
}
