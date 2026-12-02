#pragma once

#include <QObject>
#include <QStringList>

class OpenRequestQueue : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool pending READ pending NOTIFY pendingChanged)
    Q_PROPERTY(QString serviceError READ serviceError NOTIFY serviceErrorChanged)
public:
    explicit OpenRequestQueue(QObject *parent = nullptr) : QObject(parent) {}
    bool pending() const { return !m_requests.isEmpty(); }
    QString serviceError() const { return m_serviceError; }
    void enqueue(const QString &uri);
    void setServiceError(const QString &error);
    Q_INVOKABLE QString take();

signals:
    void pendingChanged();
    void serviceErrorChanged();

private:
    QStringList m_requests;
    QString m_serviceError;
};
