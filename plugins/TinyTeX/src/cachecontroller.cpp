#include "cachecontroller.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QStandardPaths>
#include <QUuid>

CacheController::CacheController(QObject *parent)
    : QObject(parent), m_connectionName(QStringLiteral("tinytex-cache-") + QUuid::createUuid().toString()),
      m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_connectionName))
{
}

CacheController::~CacheController()
{
    QDBusConnection::disconnectFromBus(m_connectionName);
}

bool CacheController::busy() const
{
    return m_busy;
}

void CacheController::refreshSize()
{
    m_sizeLoading = true;
    emit cacheSizeChanged();
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath(QStringLiteral("tex-packages"));
    m_sizeReader.start(path, QString(), [this](qint64 size) {
        m_cacheSize = size;
        m_sizeLoading = false;
        emit cacheSizeChanged();
    });
}

void CacheController::clear()
{
    if (m_busy)
        return;
    m_busy = true;
    emit busyChanged();
    QDBusMessage request = QDBusMessage::createMethodCall(
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("ClearCache"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(request, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *finishedCall) {
        const QDBusMessage reply = finishedCall->reply();
        finishedCall->deleteLater();
        m_busy = false;
        emit busyChanged();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("bs")
                || reply.arguments().size() != 2) {
            emit finished(false, QStringLiteral("service"));
            return;
        }
        emit finished(reply.arguments().at(0).toBool(), reply.arguments().at(1).toString());
    });
}
