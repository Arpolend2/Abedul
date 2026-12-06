#pragma once

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QTimer>
#include <functional>
#include <utility>

class PackageProgressPoller : public QObject
{
public:
    using Update = std::function<void(const QVariantList &)>;

    PackageProgressPoller(QDBusPendingCallWatcher *compilation, const QString &service,
                          const QString &path, Update update)
        : QObject(compilation), m_compilation(compilation),
          m_request(QDBusMessage::createMethodCall(service, path, service,
                                                  QStringLiteral("GetPackageProgress"))),
          m_update(std::move(update))
    {
        schedule();
    }

private:
    void schedule()
    {
        QTimer::singleShot(250, this, [this] {
            if (m_compilation->isFinished())
                return;
            auto *call = new QDBusPendingCallWatcher(
                QDBusConnection::sessionBus().asyncCall(m_request, 2000), this);
            connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
                const QDBusMessage reply = call->reply();
                call->deleteLater();
                if (m_compilation->isFinished())
                    return;
                if (reply.type() == QDBusMessage::ErrorMessage) {
                    if (reply.errorName() != QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"))
                        qWarning("Could not query package progress: %s", qPrintable(reply.errorMessage()));
                    return;
                }
                if (reply.signature() != QStringLiteral("ssstt")) {
                    qWarning("Invalid package progress reply from %s", qPrintable(m_request.service()));
                    return;
                }
                const QVariantList status = reply.arguments();
                if (status != m_status) {
                    m_status = status;
                    if (!status.at(0).toString().isEmpty())
                        m_update(status);
                }
                schedule();
            });
        });
    }

    QDBusPendingCallWatcher *m_compilation;
    QDBusMessage m_request;
    Update m_update;
    QVariantList m_status;
};
