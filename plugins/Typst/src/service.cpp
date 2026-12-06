#include "service.h"
#include "compilejob.h"

#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <limits>

namespace {
const int CompileTimeoutMs = 110000;

bool applicationBinary(const QString &path, const QString &application)
{
    if (QDir::cleanPath(path) != path)
        return false;
    if (path == QStringLiteral("/usr/bin/") + application)
        return true;
    const QString prefix = QStringLiteral("/opt/app/") + application + QLatin1Char('/');
    const QString suffix = QStringLiteral("/bin/") + application;
    if (!path.startsWith(prefix) || !path.endsWith(suffix))
        return false;
    const QString version = path.mid(prefix.size(), path.size() - prefix.size() - suffix.size());
    return !version.isEmpty() && !version.contains(QLatin1Char('/'));
}

bool clearPackageCache(const QString &path, quint64 *bytesFreed, QString *error)
{
    *bytesFreed = 0;
    error->clear();
    const QFileInfo storage(path);
    if (!storage.isAbsolute() || storage.isSymLink() || (storage.exists() && !storage.isDir())) {
        *error = QStringLiteral("storage");
        return false;
    }
    if (!storage.exists())
        return true;

    const QString lockPath = QDir(path).filePath(QStringLiteral("packages.lock"));
    const QFileInfo lockInfo(lockPath);
    if (lockInfo.isSymLink() || (lockInfo.exists() && !lockInfo.isFile())) {
        *error = QStringLiteral("storage");
        return false;
    }
    QLockFile lock(lockPath);
    if (!lock.tryLock(0)) {
        *error = QStringLiteral("busy");
        return false;
    }

    struct CacheEntry
    {
        QFileInfo file;
        quint64 size;
    };
    QList<CacheEntry> files;
    quint64 total = 0;
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        if (entry.fileName() == QStringLiteral("packages.lock"))
            continue;
        if (entry.isSymLink() || !entry.isFile() || entry.size() < 0
                || static_cast<quint64>(entry.size()) > std::numeric_limits<quint64>::max() - total) {
            *error = QStringLiteral("storage");
            return false;
        }
        const quint64 size = static_cast<quint64>(entry.size());
        total += size;
        files.append({entry, size});
    }

    for (const CacheEntry &entry : files) {
        QFile file(entry.file.absoluteFilePath());
        if (!file.remove()) {
            *error = QStringLiteral("storage");
            return false;
        }
        *bytesFreed += entry.size;
    }
    return true;
}
}

TypstService::TypstService(QObject *parent, const QDBusConnection &bus,
                           const QString &launcher, const QString &runtime, const QString &cacheDirectory,
                           QNetworkAccessManager *network)
    : QDBusAbstractAdaptor(parent), m_bus(bus), m_launcher(launcher), m_runtime(runtime),
      m_cacheDirectory(cacheDirectory.isEmpty()
          ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                .filePath(QStringLiteral("packages"))
          : cacheDirectory),
      m_network(network)
{
    const QFileInfo engine(QDir(runtime).filePath(QStringLiteral("typst")));
    if (!engine.isAbsolute() || !engine.isFile() || !engine.isExecutable()) {
        m_probeReason = QStringLiteral("The packaged Typst runtime is unavailable.");
        return;
    }
    QProcess process;
    process.setProcessEnvironment(QProcessEnvironment());
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(engine.absoluteFilePath(), QStringList{QStringLiteral("--version")});
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished(1000);
        m_probeReason = QStringLiteral("Could not query the packaged Typst version.");
        return;
    }
    const QString output = QString::fromUtf8(process.readAllStandardOutput().left(1024)).trimmed();
    const QRegularExpressionMatch version =
        QRegularExpression(QStringLiteral("^typst ([0-9]+\\.[0-9]+\\.[0-9]+)(?: \\([^\\r\\n]+\\))?$")).match(output);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || !version.hasMatch()) {
        m_probeReason = QStringLiteral("The packaged Typst runtime could not be executed.");
    } else {
        m_version = version.captured(1);
        if (m_version != QStringLiteral("0.15.1"))
            m_probeReason = QStringLiteral("The packaged Typst version does not match the pinned release.");
    }
}

QString TypstService::Probe() const
{
    const QFileInfo launcher(m_launcher);
    const QFileInfo engine(QDir(m_runtime).filePath(QStringLiteral("typst")));
    const bool ready = m_probeReason.isEmpty() && launcher.isAbsolute() && launcher.isFile()
            && launcher.isExecutable() && engine.isAbsolute() && engine.isFile() && engine.isExecutable();
    const QJsonObject status{
        {QStringLiteral("protocol"), 1},
        {QStringLiteral("ready"), ready},
        {QStringLiteral("reason"), ready ? QString() : (m_probeReason.isEmpty()
             ? QStringLiteral("The Typst isolation launcher is unavailable.") : m_probeReason)},
        {QStringLiteral("engines"), ready ? QJsonArray{QStringLiteral("typst")} : QJsonArray()},
        {QStringLiteral("version"), m_version},
        {QStringLiteral("offline"), true},
        {QStringLiteral("busy"), m_busy}
    };
    return QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
}

QString TypstService::GetPackageProgress(const QDBusMessage &message, QString &package, QString &detail,
                                        quint64 &downloaded, quint64 &total) const
{
    package.clear();
    detail.clear();
    downloaded = total = 0;
    if (m_packageProgress.isEmpty() || message.service() != m_progressOwner)
        return QString();
    package = m_packageProgress.at(1).toString();
    detail = m_packageProgress.at(2).toString();
    downloaded = m_packageProgress.at(3).toULongLong();
    total = m_packageProgress.at(4).toULongLong();
    return m_packageProgress.at(0).toString();
}

bool TypstService::Compile(const QString &root, const QMap<QString, QByteArray> &files,
                           const QDBusMessage &message, QByteArray &pdf, QString &log, QString &error)
{
    pdf.clear();
    log.clear();
    error.clear();
    if (!ProjectSnapshot::validate(root, files, &log)) {
        log = log.left(1024);
        error = QStringLiteral("invalid-input");
        return false;
    }
    const QJsonObject probe = QJsonDocument::fromJson(Probe().toUtf8()).object();
    if (!probe.value(QStringLiteral("ready")).toBool()) {
        error = QStringLiteral("unavailable");
        log = probe.value(QStringLiteral("reason")).toString();
        return false;
    }
    if (m_busy) {
        error = QStringLiteral("busy");
        return false;
    }
    if (!m_bus.isConnected() || !message.service().startsWith(QLatin1Char(':'))) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    setBusy(true);
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.abedul"),
             [this, message, root, files](bool authorized) {
        if (!authorized) {
            if (!m_bus.send(message.createReply(QVariantList{false, QByteArray(), QString(),
                                                             QStringLiteral("unauthorized")})))
                qWarning("Could not send Typst authorization failure");
            setBusy(false);
            return;
        }
        m_progressOwner = message.service();
        auto *job = new CompileJob(this, m_network);
        connect(job, &CompileJob::packageStatus, this,
                [this, message](const QString &state, const QString &package, const QString &detail,
                                quint64 downloaded, quint64 total) {
            QDBusMessage signal = QDBusMessage::createTargetedSignal(
                message.service(), QStringLiteral("/ru/abedul/typst"),
                QStringLiteral("ru.abedul.typst"), QStringLiteral("PackageStatus"));
            m_packageProgress = {state, package, detail, downloaded, total};
            signal.setArguments(m_packageProgress);
            if (!m_bus.send(signal))
                qWarning("Could not send Typst package status");
        });
        connect(job, &CompileJob::finished, this,
                [this, message, job](bool ok, const QByteArray &pdf, const QString &log, const QString &error) {
            if (!m_bus.send(message.createReply(QVariantList{ok, pdf, log, error})))
                qWarning("Could not send Typst compilation reply");
            m_packageProgress.clear();
            m_progressOwner.clear();
            setBusy(false);
            job->deleteLater();
        });
        job->start(m_launcher, m_runtime, root, files, CompileTimeoutMs, m_cacheDirectory);
    });
    return false;
}

bool TypstService::ClearCache(const QDBusMessage &message, quint64 &bytesFreed, QString &error)
{
    bytesFreed = 0;
    error.clear();
    if (m_busy) {
        error = QStringLiteral("busy");
        return false;
    }
    if (!m_bus.isConnected() || !message.service().startsWith(QLatin1Char(':'))) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    setBusy(true);
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.typst"),
             [this, message](bool authorized) {
        quint64 bytesFreed = 0;
        QString error;
        bool ok = false;
        if (!authorized) {
            error = QStringLiteral("unauthorized");
        } else {
            ok = clearPackageCache(m_cacheDirectory, &bytesFreed, &error);
        }
        if (!m_bus.send(message.createReply(QVariantList{ok, bytesFreed, error})))
            qWarning("Could not send Typst cache cleanup reply");
        setBusy(false);
    });
    return false;
}

bool TypstService::ShowWindow(const QDBusMessage &message, QString &error)
{
    error.clear();
    if (!m_bus.isConnected() || !message.service().startsWith(QLatin1Char(':'))) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.typst"), [this, message](bool authorized) {
        const bool ok = authorized && m_opener && m_opener();
        const QString error = ok ? QString()
            : (authorized ? QStringLiteral("window") : QStringLiteral("unauthorized"));
        if (!m_bus.send(message.createReply(QVariantList{ok, error})))
            qWarning("Could not send Typst window reply");
    });
    return false;
}

void TypstService::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit BusyChanged(m_busy);
}

void TypstService::identify(const QString &name, const QString &application,
                            const std::function<void(bool)> &done, const QString &key)
{
    QDBusMessage request = QDBusMessage::createMethodCall(QStringLiteral("ru.omp.am"),
        QStringLiteral("/ru/omp/am"), QStringLiteral("ru.omp.am.Identify"),
        QStringLiteral("IdentifyByBusName"));
    request << name;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(request, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, application, done, key](QDBusPendingCallWatcher *watcher) {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        const bool caller = key.isEmpty();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("ss")
                || reply.arguments().size() != 2
                || !applicationBinary(reply.arguments().at(0).toString(),
                                      caller ? application : QStringLiteral("ru.abedul.typst"))
                || reply.arguments().at(1).toString().isEmpty()
                || (!caller && reply.arguments().at(1).toString() != key)) {
            done(false);
        } else if (caller) {
            identify(m_bus.baseService(), application, done, reply.arguments().at(1).toString());
        } else {
            done(true);
        }
    });
}
