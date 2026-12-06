#include "tinytexclient.h"
#include "localprojects.h"
#include "packageprogresspoller.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <zlib.h>

namespace {
const QString service = QStringLiteral("ru.abedul.tinytex");
const QString object = QStringLiteral("/ru/abedul/tinytex");
const int maxPdfSize = 16 * 1024 * 1024;
const int maxSyncSize = 8 * 1024 * 1024;
const int maxUncompressedSyncSize = 64 * 1024 * 1024;
const int maxLogSize = 64 * 1024;

bool validSyncGzip(const QByteArray &data)
{
    if (data.size() < 18 || data.size() > maxSyncSize
            || uchar(data.at(0)) != 0x1f || uchar(data.at(1)) != 0x8b)
        return false;
    z_stream stream = {};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    stream.avail_in = uInt(data.size());
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return false;
    char buffer[16384];
    int status;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        status = inflate(&stream, Z_NO_FLUSH);
    } while (status == Z_OK && stream.total_out <= maxUncompressedSyncSize);
    const bool valid = status == Z_STREAM_END && stream.avail_in == 0
            && stream.total_out > 0 && stream.total_out <= maxUncompressedSyncSize;
    inflateEnd(&stream);
    return valid;
}

bool validSnapshotSource(const QString &source)
{
    return source.startsWith(QLatin1Char('/')) && !source.endsWith(QLatin1Char('/'))
            && !source.contains(QChar::Null) && !source.contains(QLatin1Char('\\'))
            && source.toUtf8().size() <= 4096 && QDir::cleanPath(source) == source;
}
}

TinyTeXClient::TinyTeXClient(LocalProjects *projects, QObject *parent)
    : QObject(parent), m_projects(projects)
{
    qDBusRegisterMetaType<Files>();
    if (m_projects) {
        connect(m_projects, &LocalProjects::projectDeleted, this, [this](const QString &name) {
            if (m_projectName != name)
                return;
            m_discardedCompilation = m_compiling;
            m_projectName.clear();
            m_pdf.reset();
            m_log.clear();
            m_error.clear();
            m_syncError.clear();
            m_syncData.clear();
            m_snapshotSource.clear();
            m_snapshotFiles.clear();
            emit statusChanged();
        });
    }
    if (!QDBusConnection::sessionBus().connect(
                service, object, service, QStringLiteral("PackageStatus"), this,
                SLOT(handlePackageStatus(QString,QString,QString,qulonglong,qulonglong))))
        qWarning("Could not subscribe to legacy TinyTeX package progress");
}

bool TinyTeXClient::ready() const { return m_ready; }
bool TinyTeXClient::busy() const { return m_busy; }
bool TinyTeXClient::compiling() const { return m_compiling; }
QString TinyTeXClient::projectName() const { return m_projectName; }
QString TinyTeXClient::error() const { return m_error; }
QString TinyTeXClient::log() const { return m_log; }
QString TinyTeXClient::pdfPath() const { return m_pdf ? m_pdf->fileName() : QString(); }
QString TinyTeXClient::syncError() const { return m_syncError; }
QByteArray TinyTeXClient::syncData() const { return m_syncData; }
QString TinyTeXClient::snapshotSource() const { return m_snapshotSource; }
TinyTeXClient::Files TinyTeXClient::snapshotFiles() const { return m_snapshotFiles; }

void TinyTeXClient::handlePackageStatus(const QString &state, const QString &package,
                                       const QString &detail, qulonglong downloaded, qulonglong total)
{
    if (m_compiling && !m_discardedCompilation)
        emit packageProgress(state, package, detail, downloaded, total);
}

void TinyTeXClient::finishWithError(const QString &error)
{
    m_busy = false;
    m_compiling = false;
    m_error = error;
    emit statusChanged();
}

void TinyTeXClient::probe()
{
    if (m_busy)
        return;
    m_ready = false;
    m_busy = true;
    m_error.clear();
    emit statusChanged();
    const QDBusMessage request = QDBusMessage::createMethodCall(service, object, service,
                                                                 QStringLiteral("Probe"));
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
                QDBusConnection::sessionBus().asyncCall(request, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            finishWithError(tr("Could not contact the TinyTeX plugin: %1").arg(reply.errorMessage()));
            return;
        }
        if (reply.signature() != QStringLiteral("s") || reply.arguments().size() != 1) {
            finishWithError(tr("The TinyTeX plugin returned an invalid response."));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(
                    reply.arguments().first().toString().toUtf8(), &parseError);
        const QJsonObject data = document.object();
        if (parseError.error != QJsonParseError::NoError || !document.isObject()
                || !data.value(QStringLiteral("protocol")).isDouble()
                || data.value(QStringLiteral("protocol")).toDouble() != 1
                || !data.value(QStringLiteral("ready")).isBool()
                || !data.value(QStringLiteral("reason")).isString()
                || !data.value(QStringLiteral("engines")).isArray()) {
            finishWithError(tr("The TinyTeX plugin returned an invalid response."));
            return;
        }
        for (const QJsonValue &engine : data.value(QStringLiteral("engines")).toArray()) {
            if (!engine.isString()) {
                finishWithError(tr("The TinyTeX plugin returned an invalid response."));
                return;
            }
        }
        m_ready = data.value(QStringLiteral("ready")).toBool();
        m_busy = false;
        if (!m_ready) {
            const QString reason = data.value(QStringLiteral("reason")).toString();
            m_error = reason.isEmpty() ? tr("The TinyTeX plugin is not ready.") : reason;
        }
        emit statusChanged();
    });
}

void TinyTeXClient::compileProject(const QString &projectName, const QString &root)
{
    if (m_busy)
        return;
    m_pdf.reset();
    m_log.clear();
    m_syncError.clear();
    m_syncData.clear();
    m_snapshotSource.clear();
    m_snapshotFiles.clear();
    m_projectName = projectName;
    m_discardedCompilation = false;
    if (!m_ready) {
        finishWithError(tr("The TinyTeX plugin is not ready."));
        return;
    }
    if (!m_projects) {
        finishWithError(tr("The local project store is unavailable."));
        return;
    }
    Files files;
    if (!m_projects->readCompilationSnapshot(projectName, &files)) {
        finishWithError(m_projects->error());
        return;
    }
    compile(root, files);
}

void TinyTeXClient::compile(const QString &root, const Files &files)
{
    if (m_busy)
        return;
    m_pdf.reset();
    m_log.clear();
    m_syncError.clear();
    m_syncData.clear();
    m_snapshotSource.clear();
    m_snapshotFiles.clear();
    if (!m_ready) {
        finishWithError(tr("The TinyTeX plugin is not ready."));
        return;
    }
    if (!root.endsWith(QStringLiteral(".tex"), Qt::CaseInsensitive)
            || files.isEmpty() || !files.contains(root)) {
        finishWithError(tr("The project snapshot or main document is invalid."));
        return;
    }
    m_busy = true;
    m_compiling = true;
    m_error.clear();
    emit statusChanged();
    startCompile(root, files, true);
}

void TinyTeXClient::startCompile(const QString &root, const Files &files, bool withSync)
{
    QDBusMessage request = QDBusMessage::createMethodCall(service, object, service,
                withSync ? QStringLiteral("CompileWithSync") : QStringLiteral("Compile"));
    request << root << QVariant::fromValue(files);
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
                QDBusConnection::sessionBus().asyncCall(request, 930000), this);
    new PackageProgressPoller(watcher, service, object, [this](const QVariantList &status) {
        handlePackageStatus(status.at(0).toString(), status.at(1).toString(), status.at(2).toString(),
                            status.at(3).toULongLong(), status.at(4).toULongLong());
    });
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, root, files, withSync]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        if (m_discardedCompilation) {
            m_discardedCompilation = false;
            m_busy = false;
            m_compiling = false;
            emit statusChanged();
            return;
        }
        if (reply.type() == QDBusMessage::ErrorMessage) {
            if (withSync && reply.errorName() == QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod")) {
                startCompile(root, files, false);
                return;
            }
            m_ready = false;
            finishWithError(tr("Could not compile with TinyTeX: %1").arg(reply.errorMessage()));
            return;
        }
        if (reply.signature() != (withSync ? QStringLiteral("bayaysss") : QStringLiteral("bayss"))
                || reply.arguments().size() != (withSync ? 6 : 4)) {
            finishWithError(tr("The TinyTeX plugin returned an invalid response."));
            return;
        }
        const QVariantList result = reply.arguments();
        const bool ok = result.at(0).toBool();
        const QByteArray pdf = result.at(1).toByteArray();
        const QByteArray sync = withSync ? result.at(2).toByteArray() : QByteArray();
        const QString snapshotSource = withSync ? result.at(3).toString() : QString();
        const QString log = result.at(withSync ? 4 : 2).toString();
        const QString error = result.at(withSync ? 5 : 3).toString();
        if (pdf.size() > maxPdfSize || log.toUtf8().size() > maxLogSize
                || (withSync && (error.size() > 1024 || error.toUtf8().size() > 4096))) {
            finishWithError(tr("The TinyTeX plugin returned an oversized response."));
            return;
        }
        m_log = log;
        if (!ok) {
            if (withSync && (!pdf.isEmpty() || !sync.isEmpty() || !snapshotSource.isEmpty())) {
                finishWithError(tr("The TinyTeX plugin returned an invalid response."));
                return;
            }
            finishWithError(error.isEmpty() ? tr("TinyTeX could not compile the project.") : error);
            return;
        }
        if (!pdf.startsWith("%PDF-") || (!withSync && !error.isEmpty())) {
            finishWithError(tr("The TinyTeX plugin returned an invalid PDF."));
            return;
        }
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (cache.isEmpty() || !QDir().mkpath(cache)) {
            finishWithError(tr("Could not access the temporary folder."));
            return;
        }
        QScopedPointer<QTemporaryFile> output(
                    new QTemporaryFile(QDir(cache).filePath(QStringLiteral("tinytex-XXXXXX.pdf"))));
        if (!output->open() || output->write(pdf) != pdf.size() || !output->flush()) {
            finishWithError(tr("Could not save the compiled PDF: %1").arg(output->errorString()));
            return;
        }
        output->close();
        m_pdf.swap(output);
        m_snapshotFiles = files;
        if (!withSync) {
            m_syncError = tr("This TinyTeX plugin does not support SyncTeX.");
        } else if (sync.isEmpty() && snapshotSource.isEmpty()) {
            m_syncError = error.isEmpty() ? tr("SyncTeX data is unavailable.") : error;
        } else if (!error.isEmpty() || !validSnapshotSource(snapshotSource) || !validSyncGzip(sync)) {
            m_syncError = tr("The TinyTeX plugin returned invalid SyncTeX data.");
        } else {
            m_syncData = sync;
            m_snapshotSource = snapshotSource;
        }
        m_busy = false;
        m_compiling = false;
        emit statusChanged();
    });
}
