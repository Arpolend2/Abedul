#include "cachecontroller.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

namespace {
const QString Service = QStringLiteral("ru.abedul.typst");
const QString ObjectPath = QStringLiteral("/ru/abedul/typst");
const QString Interface = QStringLiteral("ru.abedul.typst");
}

CacheController::CacheController(QObject *parent)
    : QObject(parent), m_connectionName(QStringLiteral("typst-cache-") + QUuid::createUuid().toString()),
      m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_connectionName))
{
    if (!m_bus.isConnected()) {
        qWarning() << "Cannot connect Typst cache controller to the session bus:" << m_bus.lastError().message();
        return;
    }
    if (!m_bus.connect(Service, ObjectPath, Interface, QStringLiteral("BusyChanged"),
                       this, SLOT(updateServiceBusy(bool)))) {
        qWarning() << "Cannot subscribe to Typst service busy status:" << m_bus.lastError().message();
    }

    QDBusMessage request = QDBusMessage::createMethodCall(Service, ObjectPath, Interface, QStringLiteral("Probe"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(request, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *finishedCall) {
        const QDBusMessage reply = finishedCall->reply();
        finishedCall->deleteLater();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("s")
                || reply.arguments().size() != 1) {
            qWarning() << "Cannot read Typst service busy status:" << reply.errorMessage();
            return;
        }
        const QJsonObject status = QJsonDocument::fromJson(reply.arguments().at(0).toString().toUtf8()).object();
        if (!status.contains(QStringLiteral("busy")) || !status.value(QStringLiteral("busy")).isBool()) {
            qWarning("Typst service returned invalid busy status");
            return;
        }
        if (!m_receivedBusySignal)
            updateServiceBusy(status.value(QStringLiteral("busy")).toBool());
    });
}

CacheController::~CacheController()
{
    QDBusConnection::disconnectFromBus(m_connectionName);
}

bool CacheController::busy() const
{
    return m_busy || m_serviceBusy;
}

void CacheController::refreshSize()
{
    m_sizeLoading = true;
    emit cacheSizeChanged();
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath(QStringLiteral("packages"));
    m_sizeReader.start(path, QStringLiteral("packages.lock"), [this](qint64 size) {
        m_cacheSize = size;
        m_sizeLoading = false;
        emit cacheSizeChanged();
    });
}

void CacheController::clear()
{
    if (busy()) {
        emit finished(false, QStringLiteral("busy"), 0);
        return;
    }
    const bool wasBusy = busy();
    m_busy = true;
    if (wasBusy != busy())
        emit busyChanged();

    QDBusMessage request = QDBusMessage::createMethodCall(
        Service, ObjectPath, Interface, QStringLiteral("ClearCache"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(request, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *finishedCall) {
        const QDBusMessage reply = finishedCall->reply();
        finishedCall->deleteLater();
        const bool wasBusy = busy();
        m_busy = false;
        if (wasBusy != busy())
            emit busyChanged();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("bts")
                || reply.arguments().size() != 3) {
            emit finished(false, QStringLiteral("service"), 0);
            return;
        }
        emit finished(reply.arguments().at(0).toBool(), reply.arguments().at(2).toString(),
                      reply.arguments().at(1).toULongLong());
    });
}

void CacheController::updateServiceBusy(bool serviceBusy)
{
    m_receivedBusySignal = true;
    const bool wasBusy = busy();
    m_serviceBusy = serviceBusy;
    if (wasBusy != busy())
        emit busyChanged();
}
