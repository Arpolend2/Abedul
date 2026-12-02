#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

class QNetworkReply;

class DoiClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString bibtex READ bibtex NOTIFY changed)
public:
    explicit DoiClient(QObject *parent = nullptr, QNetworkAccessManager *network = nullptr);
    ~DoiClient() override;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString bibtex() const { return m_bibtex; }
    Q_INVOKABLE void request(const QString &input);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE QString normalizedDoi(const QString &input) const;
    Q_INVOKABLE QVariantMap doiAtCursor(const QString &text, int cursor) const;
    Q_INVOKABLE QString preview(const QString &entry) const;
    Q_INVOKABLE QVariantMap prepareInsertion(const QString &entry, const QString &document, int cursor) const;
signals:
    void changed();
private:
    void get(const QUrl &url);
    void finish(const QString &error, const QString &entry = QString());
    QNetworkAccessManager m_ownedNetwork;
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    QByteArray m_body;
    QString m_error;
    QString m_bibtex;
    QString m_doi;
    bool m_busy = false;
    int m_redirects = 0;
};
