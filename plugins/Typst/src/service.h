#pragma once

#include "projectsnapshot.h"
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <functional>

class QNetworkAccessManager;

class TypstService : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.typst")
public:
    TypstService(QObject *parent, const QDBusConnection &bus,
                 const QString &launcher, const QString &runtime,
                 const QString &cacheDirectory = QString(),
                 QNetworkAccessManager *network = nullptr);
    void setWindowOpener(const std::function<bool()> &opener) { m_opener = opener; }
public slots:
    QString Probe() const;
    QString GetPackageProgress(const QDBusMessage &message, QString &package, QString &detail,
                               quint64 &downloaded, quint64 &total) const;
    bool Compile(const QString &root, const QMap<QString, QByteArray> &files,
                 const QDBusMessage &message, QByteArray &pdf, QString &log, QString &error);
    bool ClearCache(const QDBusMessage &message, quint64 &bytesFreed, QString &error);
    bool ShowWindow(const QDBusMessage &message, QString &error);
signals:
    void BusyChanged(bool busy);
    void PackageStatus(const QString &state, const QString &package, const QString &detail,
                       quint64 downloaded, quint64 total);
private:
    void setBusy(bool busy);
    void identify(const QString &name, const QString &application,
                  const std::function<void(bool)> &done, const QString &key = QString());
    QDBusConnection m_bus;
    QString m_launcher;
    QString m_runtime;
    QString m_cacheDirectory;
    QNetworkAccessManager *m_network;
    QString m_version;
    QString m_probeReason;
    QString m_progressOwner;
    QVariantList m_packageProgress;
    std::function<bool()> m_opener;
    bool m_busy = false;
};
