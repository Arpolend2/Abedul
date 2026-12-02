#pragma once

#include <QByteArray>
#include <QObject>
#include <QSet>
#include <QUrl>

class QNetworkAccessManager;

class TexDownload : public QObject
{
    Q_OBJECT

public:
    enum { MaxMirrorAttempts = 3 };

    explicit TexDownload(QObject *parent = nullptr);
    explicit TexDownload(QNetworkAccessManager *manager, QObject *parent = nullptr);
    bool get(const QUrl &url, qint64 limit, QByteArray *contents, QString *error,
             int timeoutMs = 180000);
    void beginRetryGroup();
    bool retryOnAnotherMirror();

signals:
    void progress(quint64 downloaded, quint64 total);

private:
    void resetMirror();

    QNetworkAccessManager *m_manager;
    QUrl m_mirrorBase;
    QSet<QString> m_failedMirrorHosts;
    QString m_candidateMirrorHost;
    int m_attemptCount = 0;
};
