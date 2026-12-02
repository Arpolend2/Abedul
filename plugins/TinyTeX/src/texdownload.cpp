#include "texdownload.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QThread>
#include <QVariant>

namespace {
const int MaxRedirects = 5;
const QString RepositoryPath = QStringLiteral("/systems/texlive/tlnet/");
const QString MirrorSelectorHost = QStringLiteral("mirror.ctan.org");

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool validRepositoryUrl(const QUrl &url, const QString &expectedPath, bool initial)
{
    const int repositoryPathIndex = url.path().indexOf(RepositoryPath);
    return url.isValid() && url.scheme() == QStringLiteral("https")
            && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasFragment()
            && !url.hasQuery() && (url.port() == -1 || url.port() == 443)
            && expectedPath.startsWith(RepositoryPath) && repositoryPathIndex >= 0
            && url.path().mid(repositoryPathIndex) == expectedPath
            && (!initial || url.host() == MirrorSelectorHost);
}

QUrl repositoryBase(const QUrl &url)
{
    const int repositoryPathIndex = url.path().indexOf(RepositoryPath);
    if (repositoryPathIndex < 0)
        return QUrl();
    QUrl base = url;
    base.setPath(url.path().left(repositoryPathIndex) + RepositoryPath);
    base.setQuery(QString());
    base.setFragment(QString());
    return base;
}

QUrl mirrorUrl(const QUrl &url, const QUrl &base)
{
    const int repositoryPathIndex = url.path().indexOf(RepositoryPath);
    if (repositoryPathIndex < 0)
        return QUrl();
    QUrl result = base;
    result.setPath(base.path() + url.path().mid(repositoryPathIndex + RepositoryPath.size()));
    return result;
}
}

TexDownload::TexDownload(QObject *parent)
    : QObject(parent), m_manager(new QNetworkAccessManager(this))
{
}

TexDownload::TexDownload(QNetworkAccessManager *manager, QObject *parent)
    : QObject(parent), m_manager(manager ? manager : new QNetworkAccessManager(this))
{
}

bool TexDownload::get(const QUrl &url, qint64 limit, QByteArray *contents, QString *error, int timeoutMs)
{
    if (error)
        error->clear();
    if (!contents || !validRepositoryUrl(url, url.path(), true) || limit <= 0
            || limit > 32 * 1024 * 1024 || timeoutMs <= 0)
        return fail(error, QStringLiteral("The TeX Live download URL or size limit is invalid."));
    contents->clear();
    const bool resolvingMirror = m_mirrorBase.isEmpty();
    QUrl requestUrl = resolvingMirror ? url : mirrorUrl(url, m_mirrorBase);
    if (!requestUrl.isValid())
        return fail(error, QStringLiteral("The TeX Live download URL or size limit is invalid."));
    QEventLoop loop;
    QTimer timer;
    QTimer interruptionTimer;
    timer.setSingleShot(true);
    bool tooLarge = false;
    bool timedOut = false;
    bool interrupted = false;
    bool invalidRedirect = false;
    bool repeatedMirror = false;
    QNetworkReply *reply = nullptr;
    connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        if (reply)
            reply->abort();
    });
    connect(&interruptionTimer, &QTimer::timeout, &loop, [&]() {
        if (QThread::currentThread()->isInterruptionRequested()) {
            interrupted = true;
            if (reply)
                reply->abort();
        }
    });

    const auto startRequest = [&]() {
        QNetworkRequest request(requestUrl);
        request.setRawHeader("Accept-Encoding", "identity");
        reply = m_manager->get(request);
        connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status >= 300 && status < 400
                    && reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()) {
                reply->readAll();
                return;
            }
            const qint64 room = limit - contents->size();
            const QByteArray chunk = reply->read(room + 1);
            if (chunk.size() > room) {
                tooLarge = true;
                reply->abort();
                return;
            }
            contents->append(chunk);
        });
        connect(reply, &QNetworkReply::downloadProgress, &loop,
                [this, &reply](qint64 received, qint64 total) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status >= 300 && status < 400
                    && reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid())
                return;
            emit progress(received >= 0 ? static_cast<quint64>(received) : 0,
                          total > 0 ? static_cast<quint64>(total) : 0);
        });
        connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    };

    timer.start(timeoutMs);
    interruptionTimer.start(1000);
    int redirects = 0;
    while (true) {
        startRequest();
        loop.exec();
        if (tooLarge || timedOut || interrupted)
            break;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariant redirect = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
        if (status < 300 || status >= 400 || !redirect.isValid())
            break;
        const QUrl target = reply->url().resolved(redirect.toUrl());
        if (redirects >= MaxRedirects || !validRepositoryUrl(target, url.path(), false)) {
            invalidRedirect = true;
            break;
        }
        if (resolvingMirror && m_failedMirrorHosts.contains(target.host())) {
            repeatedMirror = true;
            break;
        }
        if (!resolvingMirror && target.host() != m_mirrorBase.host()) {
            invalidRedirect = true;
            break;
        }
        if (resolvingMirror && target.host() != MirrorSelectorHost)
            m_candidateMirrorHost = target.host();
        delete reply;
        reply = nullptr;
        contents->clear();
        requestUrl = target;
        ++redirects;
    }
    timer.stop();
    const QByteArray remaining = reply->isOpen() ? reply->readAll() : QByteArray();
    if (remaining.size() > limit - contents->size())
        tooLarge = true;
    else
        contents->append(remaining);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl finalUrl = reply->url();
    const QString networkError = reply->errorString();
    const QNetworkReply::NetworkError code = reply->error();
    delete reply;
    if (tooLarge)
        return fail(error, QStringLiteral("The TeX Live download exceeds its size limit."));
    if (timedOut)
        return fail(error, QStringLiteral("The TeX Live download timed out."));
    if (interrupted)
        return fail(error, QStringLiteral("The TeX Live download was cancelled."));
    if (invalidRedirect)
        return fail(error, QStringLiteral("The TeX Live download redirect is invalid."));
    if (repeatedMirror)
        return fail(error, QStringLiteral("The CTAN selector returned a previously failed mirror."));
    if (code != QNetworkReply::NoError || status != 200)
        return fail(error, QStringLiteral("Could not download TeX Live data: %1").arg(networkError));
    if (resolvingMirror) {
        if (finalUrl.host() == MirrorSelectorHost)
            return fail(error, QStringLiteral("The CTAN selector did not resolve to a mirror."));
        m_mirrorBase = repositoryBase(finalUrl);
        if (m_mirrorBase.isEmpty())
            return fail(error, QStringLiteral("The CTAN selector did not resolve to a mirror."));
        m_candidateMirrorHost.clear();
    }
    return true;
}

void TexDownload::beginRetryGroup()
{
    m_failedMirrorHosts.clear();
    m_attemptCount = 1;
}

bool TexDownload::retryOnAnotherMirror()
{
    if (m_attemptCount >= MaxMirrorAttempts)
        return false;
    resetMirror();
    ++m_attemptCount;
    return true;
}

void TexDownload::resetMirror()
{
    if (!m_mirrorBase.isEmpty())
        m_failedMirrorHosts.insert(m_mirrorBase.host());
    else if (!m_candidateMirrorHost.isEmpty())
        m_failedMirrorHosts.insert(m_candidateMirrorHost);
    m_mirrorBase = QUrl();
    m_candidateMirrorHost.clear();
}
