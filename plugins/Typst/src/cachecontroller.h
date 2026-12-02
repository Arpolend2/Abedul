#pragma once

#include <QDBusConnection>
#include <QObject>

class CacheController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit CacheController(QObject *parent = nullptr);
    ~CacheController() override;
    bool busy() const;
    Q_INVOKABLE void clear();

signals:
    void busyChanged();
    void finished(bool ok, const QString &error, quint64 bytesFreed);

private slots:
    void updateServiceBusy(bool busy);

private:
    QString m_connectionName;
    QDBusConnection m_bus;
    bool m_busy = false;
    bool m_serviceBusy = false;
    bool m_receivedBusySignal = false;
};
