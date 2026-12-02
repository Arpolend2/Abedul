#include "texdownload.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>

#include <cstring>
#include <functional>

namespace {
struct FakeResponse
{
    int status;
    QUrl redirect;
    QByteArray body;
    bool pending;
    qint64 reportedTotal;
};

class FakeReply : public QNetworkReply
{
public:
    FakeReply(const QNetworkRequest &request, QNetworkAccessManager::Operation operation,
              const FakeResponse &response, QObject *parent)
        : QNetworkReply(parent), m_body(response.body), m_pending(response.pending),
          m_reportedTotal(response.reportedTotal)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(operation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        if (!response.redirect.isEmpty())
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
        open(QIODevice::ReadOnly);
        if (!m_pending) {
            QTimer::singleShot(0, this, [this]() {
                if (!m_body.isEmpty()) {
                    emit readyRead();
                    emit downloadProgress(m_body.size(), m_reportedTotal);
                }
                m_finished = true;
                setFinished(true);
                emit finished();
            });
        }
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
    bool m_pending = false;
    qint64 m_reportedTotal = 0;
    bool m_finished = false;
};

class FakeNetworkAccessManager : public QNetworkAccessManager
{
public:
    using ResponseFactory = std::function<FakeResponse(const QUrl &, int)>;

    explicit FakeNetworkAccessManager(const ResponseFactory &factory)
        : m_factory(factory)
    {
    }

    int requestCount() const
    {
        return m_urls.size();
    }

    QUrl requestUrl(int index) const
    {
        return m_urls.at(index);
    }

protected:
    QNetworkReply *createRequest(QNetworkAccessManager::Operation operation,
                                 const QNetworkRequest &request, QIODevice *) override
    {
        const int index = m_urls.size();
        m_urls.append(request.url());
        return new FakeReply(request, operation, m_factory(request.url(), index), this);
    }

private:
    ResponseFactory m_factory;
    QList<QUrl> m_urls;
};

const QUrl selectorUrl(QStringLiteral(
    "https://mirror.ctan.org/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
}

class TexDownloadTests : public QObject
{
    Q_OBJECT

private slots:
    void validatesUrl();
    void followsHttpsRedirect();
    void downloadsRelatedFilesFromSelectedMirror();
    void rejectsCrossMirrorRedirect();
    void capsMirrorAttempts();
    void resetsSelectedMirror();
    void rejectsPreviouslyFailedMirror();
    void tracksAllMirrorsWithinRetryGroup();
    void rejectsUnresolvedSelector();
    void rejectsUnsafeRedirects();
    void enforcesRedirectLimit();
    void timesOut();
    void preservesUnknownTotal();
    void downloadsRealFile();
};

void TexDownloadTests::validatesUrl()
{
    FakeNetworkAccessManager manager([](const QUrl &, int) {
        return FakeResponse{200, QUrl(), QByteArray(), false, 0};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    const QString path = QStringLiteral("/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512");
    const QList<QUrl> invalidUrls{
        QUrl(QStringLiteral("http://mirror.ctan.org") + path),
        QUrl(QStringLiteral("https://user@mirror.ctan.org") + path),
        QUrl(QStringLiteral("https://mirror.ctan.org:8443") + path),
        QUrl(QStringLiteral("https://mirror.ctan.org") + path + QStringLiteral("?q=1")),
        QUrl(QStringLiteral("https://mirror.ctan.org") + path + QStringLiteral("#fragment")),
        QUrl(QStringLiteral("https://mirror.ctan.org/systems/texlive/other/file")),
        QUrl(QStringLiteral("https://ctan.math.illinois.edu") + path)
    };
    for (const QUrl &url : invalidUrls)
        QVERIFY(!downloader.get(url, 1024, &data, &error, 100));
    QVERIFY(!downloader.get(selectorUrl, 0, &data, &error, 100));
    QCOMPARE(manager.requestCount(), 0);
}

void TexDownloadTests::followsHttpsRedirect()
{
    const QUrl mirrorUrl(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    FakeNetworkAccessManager manager([mirrorUrl](const QUrl &, int request) {
        if (request == 0)
            return FakeResponse{307, mirrorUrl, QByteArray(), false, 0};
        const QByteArray body = QByteArrayLiteral("signed catalog checksum");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QSignalSpy progress(&downloader, &TexDownload::progress);
    QByteArray data;
    QString error;

    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QCOMPARE(manager.requestCount(), 2);
    QCOMPARE(manager.requestUrl(0), selectorUrl);
    QCOMPARE(manager.requestUrl(1), mirrorUrl);
    QCOMPARE(data, QByteArrayLiteral("signed catalog checksum"));
    QVERIFY(!progress.isEmpty());
}

void TexDownloadTests::downloadsRelatedFilesFromSelectedMirror()
{
    const QString repository = QStringLiteral(
        "/tex-archive/systems/texlive/tlnet/tlpkg/");
    const QUrl mirrorBase(QStringLiteral("https://mirror-a.example") + repository);
    FakeNetworkAccessManager manager([mirrorBase](const QUrl &, int request) {
        if (request == 0) {
            QUrl target = mirrorBase;
            target.setPath(mirrorBase.path() + QStringLiteral("texlive.tlpdb.sha512"));
            return FakeResponse{307, target, QByteArray(), false, 0};
        }
        const QByteArray body = QByteArrayLiteral("response");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    const QStringList paths{
        QStringLiteral("texlive.tlpdb.sha512"),
        QStringLiteral("texlive.tlpdb.sha512.asc"),
        QStringLiteral("texlive.tlpdb")
    };

    for (const QString &path : paths) {
        const QUrl url(QStringLiteral("https://mirror.ctan.org/systems/texlive/tlnet/tlpkg/") + path);
        QVERIFY2(downloader.get(url, 1024, &data, &error, 1000), qPrintable(error));
    }

    QCOMPARE(manager.requestCount(), 4);
    QCOMPARE(manager.requestUrl(0).host(), QStringLiteral("mirror.ctan.org"));
    QCOMPARE(manager.requestUrl(1).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(2).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(3).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(2).path(), mirrorBase.path() + QStringLiteral("texlive.tlpdb.sha512.asc"));
    QCOMPARE(manager.requestUrl(3).path(), mirrorBase.path() + QStringLiteral("texlive.tlpdb"));
}

void TexDownloadTests::rejectsCrossMirrorRedirect()
{
    const QUrl mirrorAChecksum(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    const QUrl mirrorBSignature(QStringLiteral(
        "https://mirror-b.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512.asc"));
    FakeNetworkAccessManager manager([mirrorAChecksum, mirrorBSignature](const QUrl &, int request) {
        if (request == 0)
            return FakeResponse{307, mirrorAChecksum, QByteArray(), false, 0};
        if (request == 1) {
            const QByteArray body = QByteArrayLiteral("checksum");
            return FakeResponse{200, QUrl(), body, false, body.size()};
        }
        return FakeResponse{307, mirrorBSignature, QByteArray(), false, 0};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    const QUrl signatureUrl(QStringLiteral(
        "https://mirror.ctan.org/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512.asc"));

    QVERIFY(!downloader.get(signatureUrl, 1024, &data, &error, 1000));
    QCOMPARE(error, QStringLiteral("The TeX Live download redirect is invalid."));
    QCOMPARE(manager.requestUrl(2).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestCount(), 3);
}

void TexDownloadTests::resetsSelectedMirror()
{
    const QUrl mirrorA(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    const QUrl mirrorB(QStringLiteral(
        "https://mirror-b.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    FakeNetworkAccessManager manager([mirrorA, mirrorB](const QUrl &, int request) {
        if (request == 0)
            return FakeResponse{307, mirrorA, QByteArray(), false, 0};
        if (request == 2)
            return FakeResponse{307, mirrorB, QByteArray(), false, 0};
        const QByteArray body = QByteArrayLiteral("checksum");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    downloader.beginRetryGroup();

    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));

    QCOMPARE(manager.requestCount(), 4);
    QCOMPARE(manager.requestUrl(0).host(), QStringLiteral("mirror.ctan.org"));
    QCOMPARE(manager.requestUrl(1).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(2).host(), QStringLiteral("mirror.ctan.org"));
    QCOMPARE(manager.requestUrl(3).host(), QStringLiteral("mirror-b.example"));
}

void TexDownloadTests::rejectsPreviouslyFailedMirror()
{
    const QUrl mirrorA(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    const QUrl mirrorB(QStringLiteral(
        "https://mirror-b.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    FakeNetworkAccessManager manager([mirrorA, mirrorB](const QUrl &, int request) {
        if (request == 0 || request == 2)
            return FakeResponse{307, mirrorA, QByteArray(), false, 0};
        if (request == 3)
            return FakeResponse{307, mirrorB, QByteArray(), false, 0};
        const QByteArray body = QByteArrayLiteral("checksum");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    downloader.beginRetryGroup();

    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 1000));
    QCOMPARE(error, QStringLiteral("The CTAN selector returned a previously failed mirror."));
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));

    QCOMPARE(manager.requestCount(), 5);
    QCOMPARE(manager.requestUrl(1).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(4).host(), QStringLiteral("mirror-b.example"));
}

void TexDownloadTests::tracksAllMirrorsWithinRetryGroup()
{
    const QUrl mirrorA(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    const QUrl mirrorB(QStringLiteral(
        "https://mirror-b.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    FakeNetworkAccessManager manager([mirrorA, mirrorB](const QUrl &, int request) {
        if (request == 0 || request == 4 || request == 5)
            return FakeResponse{307, mirrorA, QByteArray(), false, 0};
        if (request == 2)
            return FakeResponse{307, mirrorB, QByteArray(), false, 0};
        const QByteArray body = QByteArrayLiteral("checksum");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;
    downloader.beginRetryGroup();

    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 1000));
    QCOMPARE(error, QStringLiteral("The CTAN selector returned a previously failed mirror."));
    QVERIFY(!downloader.retryOnAnotherMirror());
    downloader.beginRetryGroup();
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));

    QCOMPARE(manager.requestCount(), 7);
    QCOMPARE(manager.requestUrl(1).host(), QStringLiteral("mirror-a.example"));
    QCOMPARE(manager.requestUrl(3).host(), QStringLiteral("mirror-b.example"));
    QCOMPARE(manager.requestUrl(6).host(), QStringLiteral("mirror-a.example"));
}

void TexDownloadTests::capsMirrorAttempts()
{
    FakeNetworkAccessManager manager([](const QUrl &, int) {
        return FakeResponse{200, QUrl(), QByteArray(), false, 0};
    });
    TexDownload downloader(&manager);
    downloader.beginRetryGroup();

    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY(downloader.retryOnAnotherMirror());
    QVERIFY(!downloader.retryOnAnotherMirror());
    QCOMPARE(manager.requestCount(), 0);
}

void TexDownloadTests::rejectsUnresolvedSelector()
{
    FakeNetworkAccessManager manager([](const QUrl &, int) {
        const QByteArray body = QByteArrayLiteral("not a selected mirror");
        return FakeResponse{200, QUrl(), body, false, body.size()};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;

    QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 1000));
    QCOMPARE(error, QStringLiteral("The CTAN selector did not resolve to a mirror."));
}

void TexDownloadTests::rejectsUnsafeRedirects()
{
    const QString path = QStringLiteral("/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512");
    const QStringList invalidTargets{
        QStringLiteral("http://mirror-a.example") + path,
        QStringLiteral("https://user@mirror-a.example") + path,
        QStringLiteral("https://mirror-a.example:8443") + path,
        QStringLiteral("https://mirror-a.example") + path + QStringLiteral("?q=1"),
        QStringLiteral("https://mirror-a.example") + path + QStringLiteral("#fragment"),
        QStringLiteral("https://mirror-a.example/systems/texlive/other/file")
    };
    for (const QString &target : invalidTargets) {
        FakeNetworkAccessManager manager([target](const QUrl &, int) {
            return FakeResponse{307, QUrl(target), QByteArray(), false, 0};
        });
        TexDownload downloader(&manager);
        QByteArray data;
        QString error;

        QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 1000));
        QCOMPARE(error, QStringLiteral("The TeX Live download redirect is invalid."));
        QCOMPARE(manager.requestCount(), 1);
    }
}

void TexDownloadTests::enforcesRedirectLimit()
{
    const QString path = QStringLiteral("/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512");
    FakeNetworkAccessManager manager([path](const QUrl &, int request) {
        const QUrl target(QStringLiteral("https://mirror%1.example").arg(request + 1) + path);
        return FakeResponse{307, target, QByteArray(), false, 0};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;

    QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 1000));
    QCOMPARE(error, QStringLiteral("The TeX Live download redirect is invalid."));
    QCOMPARE(manager.requestCount(), 6);
}

void TexDownloadTests::timesOut()
{
    FakeNetworkAccessManager manager([](const QUrl &, int) {
        return FakeResponse{200, QUrl(), QByteArray(), true, 0};
    });
    TexDownload downloader(&manager);
    QByteArray data;
    QString error;

    QVERIFY(!downloader.get(selectorUrl, 1024, &data, &error, 20));
    QCOMPARE(error, QStringLiteral("The TeX Live download timed out."));
    QCOMPARE(manager.requestCount(), 1);
}

void TexDownloadTests::preservesUnknownTotal()
{
    const QByteArray body = QByteArrayLiteral("unknown total");
    const QUrl mirrorUrl(QStringLiteral(
        "https://mirror-a.example/tex-archive/systems/texlive/tlnet/tlpkg/texlive.tlpdb.sha512"));
    FakeNetworkAccessManager manager([body, mirrorUrl](const QUrl &, int request) {
        if (request == 0)
            return FakeResponse{307, mirrorUrl, QByteArray(), false, 0};
        return FakeResponse{200, QUrl(), body, false, 0};
    });
    TexDownload downloader(&manager);
    QSignalSpy progress(&downloader, &TexDownload::progress);
    QByteArray data;
    QString error;

    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error, 1000), qPrintable(error));
    QCOMPARE(data, body);
    QVERIFY(!progress.isEmpty());
    QCOMPARE(progress.last().at(0).toULongLong(), static_cast<quint64>(body.size()));
    QCOMPARE(progress.last().at(1).toULongLong(), quint64(0));
}

void TexDownloadTests::downloadsRealFile()
{
    if (qgetenv("ABEDUL_TEST_NETWORK").isEmpty())
        QSKIP("Network test not enabled");
    TexDownload downloader;
    QSignalSpy progress(&downloader, &TexDownload::progress);
    QByteArray data;
    QString error;
    QVERIFY2(downloader.get(selectorUrl, 1024, &data, &error), qPrintable(error));
    QVERIFY(data.contains("texlive.tlpdb"));
    QVERIFY(!progress.isEmpty());
    QVERIFY(!downloader.get(selectorUrl, 10, &data, &error));
    QVERIFY(error.contains(QStringLiteral("size limit")));
}

QTEST_GUILESS_MAIN(TexDownloadTests)
#include "texdownload_tests.moc"
