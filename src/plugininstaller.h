#pragma once

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

class PluginInstaller : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString plugin READ plugin NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(qint64 received READ received NOTIFY changed)
    Q_PROPERTY(qint64 total READ total NOTIFY changed)
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY changed)
    Q_PROPERTY(QString filePath READ filePath NOTIFY changed)
public:
    explicit PluginInstaller(const QString &architecture, QObject *parent = nullptr,
                             QNetworkAccessManager *network = nullptr,
                             const QString &downloadsPath = QString());
    ~PluginInstaller() override;
    bool busy() const { return m_busy; }
    QString plugin() const { return m_plugin; }
    QString status() const { return m_status; }
    QString error() const { return m_error; }
    qint64 received() const { return m_received; }
    qint64 total() const { return m_total; }
    QUrl fileUrl() const { return m_fileUrl; }
    QString filePath() const { return m_fileUrl.toLocalFile(); }
    Q_INVOKABLE void download(const QString &plugin);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void request(const QUrl &url);
    void consume();
    void finishReply();
    void requestReleasePage();
    void selectPackage();
    void fail(const QString &message);
    void resetReply();
    QString m_architecture, m_plugin, m_status, m_error;
    QString m_assetName;
    QString m_downloadsPath;
    QByteArray m_metadata, m_digest;
    QJsonObject m_latestRelease;
    QDateTime m_latestPublished;
    QUrl m_fileUrl;
    QNetworkAccessManager m_ownedNetwork;
    QNetworkAccessManager *m_network;
    QNetworkReply *m_reply = nullptr;
    QSaveFile *m_file = nullptr;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QTimer m_timeout, m_deadline;
    qint64 m_received = 0, m_total = 0;
    int m_redirects = 0, m_page = 1;
    bool m_busy = false, m_downloading = false, m_latestAmbiguous = false;
};
