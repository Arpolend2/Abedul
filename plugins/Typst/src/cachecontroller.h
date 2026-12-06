#pragma once

#include <QDBusConnection>
#include <QObject>
#include "cachesizereader.h"

class CacheController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(qint64 cacheSize READ cacheSize NOTIFY cacheSizeChanged)
    Q_PROPERTY(bool sizeLoading READ sizeLoading NOTIFY cacheSizeChanged)
public:
    explicit CacheController(QObject *parent = nullptr);
    ~CacheController() override;
    bool busy() const;
    qint64 cacheSize() const { return m_cacheSize; }
    bool sizeLoading() const { return m_sizeLoading; }
    Q_INVOKABLE void clear();
    Q_INVOKABLE void refreshSize();

signals:
    void busyChanged();
    void cacheSizeChanged();
    void finished(bool ok, const QString &error, quint64 bytesFreed);

private slots:
    void updateServiceBusy(bool busy);

private:
    QString m_connectionName;
    QDBusConnection m_bus;
    bool m_busy = false;
    bool m_serviceBusy = false;
    bool m_receivedBusySignal = false;
    qint64 m_cacheSize = -1;
    bool m_sizeLoading = false;
    CacheSizeReader m_sizeReader{this};
};
