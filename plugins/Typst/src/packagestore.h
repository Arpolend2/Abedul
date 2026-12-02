#pragma once

#include <QObject>
#include <QByteArray>
#include <QPointer>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

class PackageStore : public QObject
{
    Q_OBJECT
public:
    explicit PackageStore(QObject *parent = nullptr, QNetworkAccessManager *network = nullptr);
    void obtain(const QString &spec, const QString &storage, const QString &destination, int timeoutMs);
    void cancel();
signals:
    void finished(bool ok, const QString &error, const QString &detail);
    void status(const QString &state, const QString &package, const QString &detail,
                quint64 downloaded, quint64 total);
private:
    void read();
    void downloaded();
    bool install(const QByteArray &bytes, QString *error);
    bool save(const QByteArray &bytes, QString *error);
    void complete(bool ok, const QString &error, const QString &detail);
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    QByteArray m_bytes;
    QString m_spec;
    QString m_storage;
    QString m_destination;
    qint64 m_compressed = 0;
    qint64 m_expanded = 0;
    bool m_active = false;
    bool m_large = false;
    bool m_timeout = false;
};
