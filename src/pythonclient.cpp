#include "pythonclient.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
const QString service = QStringLiteral("ru.abedul.python");
const QString object = QStringLiteral("/ru/abedul/python");
const int maxSourceBytes = 256 * 1024;
const int maxOutputBytes = 64 * 1024;
const int maxPlotCount = 8;
const int maxPlotImageBytes = 2 * 1024 * 1024;
const int maxPlotTotalBytes = 8 * 1024 * 1024;

bool validPng(const QByteArray &png)
{
    if (png.isEmpty() || png.size() > maxPlotImageBytes)
        return false;
    QBuffer buffer;
    buffer.setData(png);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "png");
    const QSize size = reader.size();
    return reader.canRead() && size.isValid() && size.width() <= 2000 && size.height() <= 1500
            && qint64(size.width()) * size.height() <= 3000000;
}
}

PythonClient::PythonClient(const QString &manifestPath, QObject *parent)
    : QObject(parent), m_manifestPath(manifestPath)
{
}

void PythonClient::invalidate()
{
    ++m_generation;
}

void PythonClient::finish(quint64 generation, const QString &out, const QString &err,
                          const QString &error, const QStringList &plots, bool executed)
{
    m_busy = false;
    emit busyChanged();
    if (generation == m_generation)
        emit finished(out, err, error, plots, executed);
}

void PythonClient::run(const QString &source)
{
    if (m_busy)
        return;
    const quint64 generation = ++m_generation;
    m_busy = true;
    emit busyChanged();
    if (source.contains(QChar::Null)) {
        finish(generation, {}, {}, tr("The Python block contains a null character."));
        return;
    }
    if (source.toUtf8().size() > maxSourceBytes) {
        finish(generation, {}, {}, tr("The Python block exceeds 256 KiB."));
        return;
    }
    QFile file(m_manifestPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4096) {
        finish(generation, {}, {}, tr("The Python plugin is not installed."));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument manifest = QJsonDocument::fromJson(file.readAll(), &parseError);
    const QJsonObject data = manifest.object();
    if (parseError.error != QJsonParseError::NoError || !manifest.isObject()
            || data.value(QStringLiteral("id")).toString() != service
            || !data.value(QStringLiteral("protocol")).isDouble()
            || data.value(QStringLiteral("protocol")).toDouble() != 1) {
        finish(generation, {}, {}, tr("The Python plugin manifest is invalid."));
        return;
    }
    QDBusMessage request = QDBusMessage::createMethodCall(service, object, service, QStringLiteral("Probe"));
    auto *probe = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 5000), this);
    connect(probe, &QDBusPendingCallWatcher::finished, this, [this, probe, generation, source]() {
        const QDBusMessage reply = probe->reply();
        probe->deleteLater();
        if (generation != m_generation) {
            finish(generation, {}, {}, {});
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("s")
                || reply.arguments().size() != 1) {
            finish(generation, {}, {}, tr("Could not contact the Python plugin: %1").arg(reply.errorMessage()));
            return;
        }
        const QByteArray json = reply.arguments().at(0).toString().toUtf8();
        QJsonParseError parseError;
        const QJsonDocument status = QJsonDocument::fromJson(json, &parseError);
        const QJsonObject data = status.object();
        if (json.size() > 4096 || parseError.error != QJsonParseError::NoError || !status.isObject()
                || !data.value(QStringLiteral("protocol")).isDouble()
                || data.value(QStringLiteral("protocol")).toDouble() != 1
                || !data.value(QStringLiteral("ready")).isBool()
                || !data.value(QStringLiteral("reason")).isString()) {
            finish(generation, {}, {}, tr("The Python plugin returned an invalid status."));
            return;
        }
        if (!data.value(QStringLiteral("ready")).toBool()) {
            finish(generation, {}, {}, tr("The Python plugin is not ready: %1")
                   .arg(data.value(QStringLiteral("reason")).toString().left(1024)));
            return;
        }
        callRun(source, generation, true);
    });
}

void PythonClient::callRun(const QString &source, quint64 generation, bool withPlots)
{
    const QString method = withPlots ? QStringLiteral("RunWithPlots") : QStringLiteral("Run");
    QDBusMessage request = QDBusMessage::createMethodCall(service, object, service, method);
    request << source;
    auto *run = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 25000), this);
    connect(run, &QDBusPendingCallWatcher::finished, this, [this, run, generation, source, withPlots]() {
        const QDBusMessage reply = run->reply();
        run->deleteLater();
        if (reply.type() == QDBusMessage::ErrorMessage && withPlots
                && reply.errorName() == QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod")) {
            callRun(source, generation, false);
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            finish(generation, {}, {}, tr("Could not run Python: %1").arg(reply.errorMessage()));
            return;
        }
        const QString expectedSignature = withPlots ? QStringLiteral("bsssasb")
                                                    : QStringLiteral("bsss");
        const int expectedArguments = withPlots ? 6 : 4;
        if (reply.signature() != expectedSignature || reply.arguments().size() != expectedArguments) {
            finish(generation, {}, {}, tr("The Python plugin returned an invalid response."));
            return;
        }
        const bool ok = reply.arguments().at(0).toBool();
        const QString out = reply.arguments().at(1).toString();
        const QString err = reply.arguments().at(2).toString();
        const QString error = reply.arguments().at(3).toString();
        if (out.toUtf8().size() > maxOutputBytes || err.toUtf8().size() > maxOutputBytes
                || error.size() > 1024 || (ok && !error.isEmpty())
                || (!ok && error.isEmpty())) {
            finish(generation, {}, {}, tr("The Python plugin returned an invalid response."));
            return;
        }
        QStringList plots;
        bool executed = ok;
        if (withPlots) {
            const QStringList encodedPlots = reply.arguments().at(4).toStringList();
            if (reply.arguments().at(5).type() != QVariant::Bool || encodedPlots.size() > maxPlotCount) {
                finish(generation, {}, {}, tr("The Python plugin returned an invalid response."));
                return;
            }
            int totalBytes = 0;
            for (const QString &encoded : encodedPlots) {
                const QByteArray base64 = encoded.toLatin1();
                if (base64.size() != encoded.size()) {
                    finish(generation, {}, {}, tr("The Python plugin returned an invalid response."));
                    return;
                }
                const QByteArray png = QByteArray::fromBase64(base64);
                if (png.toBase64() != base64 || !validPng(png)
                        || totalBytes + png.size() > maxPlotTotalBytes) {
                    finish(generation, {}, {}, tr("The Python plugin returned an invalid response."));
                    return;
                }
                totalBytes += png.size();
                plots.append(QStringLiteral("data:image/png;base64,") + encoded);
            }
            executed = reply.arguments().at(5).toBool();
        }
        finish(generation, out, err, error, plots, executed);
    });
}
