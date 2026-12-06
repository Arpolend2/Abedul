#pragma once

#include <QByteArray>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QMap>
#include <QString>
#include <functional>

class TinyTeXService : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.tinytex")

public:
    explicit TinyTeXService(QObject *parent, const QDBusConnection &bus,
                            const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                            const QString &engine, const QString &storage,
                            const QString &verifier);
    void setWindowOpener(const std::function<bool()> &opener);

signals:
    void PackageStatus(const QString &state, const QString &package, const QString &detail,
                       quint64 downloaded, quint64 total);

public slots:
    QString Probe() const;
    QString GetPackageProgress(const QDBusMessage &message, QString &package, QString &detail,
                               quint64 &downloaded, quint64 &total) const;
    bool Compile(const QString &root, const QMap<QString, QByteArray> &files,
                 const QDBusMessage &message, QByteArray &pdf, QString &log, QString &error);
    bool CompileWithSync(const QString &root, const QMap<QString, QByteArray> &files,
                         const QDBusMessage &message, QByteArray &pdf, QByteArray &sync,
                         QString &snapshotSource, QString &log, QString &error);
    bool ClearCache(const QDBusMessage &message, QString &error);
    bool ShowWindow(const QDBusMessage &message, QString &error);

private:
    bool startCompile(const QString &root, const QMap<QString, QByteArray> &files,
                      const QDBusMessage &message, QString &error);
    void identify(const QString &name, const QString &callerApp,
                  const std::function<void(bool)> &finished, const QString &callerKey = QString());
    void reply(const QDBusMessage &request, bool ok, const QByteArray &pdf,
               const QString &log, const QString &error,
               const QByteArray &sync = QByteArray(), const QString &snapshotSource = QString());
    void compile(const QDBusMessage &request, const QString &root,
                 const QMap<QString, QByteArray> &files, int attempt,
                 const QByteArray &verifiedCatalog = QByteArray());
    void packageStatus(const QDBusMessage &request, const QString &state,
                       const QString &package, const QString &detail, quint64 downloaded, quint64 total);
    bool engineAvailable() const;

    QDBusConnection m_bus;
    QString m_launcher;
    QString m_runtimeRoot;
    QString m_texRoot;
    QString m_engine;
    QString m_storage;
    QString m_verifier;
    QElapsedTimer m_requestTime;
    QString m_progressOwner;
    QVariantList m_packageProgress;
    std::function<bool()> m_windowOpener;
    bool m_busy = false;
};
