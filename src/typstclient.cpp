#include "typstclient.h"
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
#include <QRegularExpression>

namespace {
const QString service = QStringLiteral("ru.abedul.typst");
const QString object = QStringLiteral("/ru/abedul/typst");
using Files = QMap<QString, QByteArray>;
}

TypstClient::TypstClient(LocalProjects *projects, QObject *parent)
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
            m_diagnostics.clear();
            emit statusChanged();
        });
    }
    if (!QDBusConnection::sessionBus().connect(
                service, object, service, QStringLiteral("PackageStatus"), this,
                SLOT(handlePackageStatus(QString,QString,QString,qulonglong,qulonglong))))
        qWarning("Could not subscribe to legacy Typst package progress");
}

void TypstClient::handlePackageStatus(const QString &state, const QString &package,
                                      const QString &detail, qulonglong downloaded, qulonglong total)
{
    if (m_compiling && !m_discardedCompilation)
        emit packageProgress(state, package, detail, downloaded, total);
}

void TypstClient::fail(const QString &error)
{
    m_busy = false;
    m_compiling = false;
    m_error = error;
    emit statusChanged();
}

void TypstClient::probe()
{
    if (m_busy)
        return;
    m_ready = false;
    m_busy = true;
    m_error.clear();
    emit statusChanged();
    const QDBusMessage request = QDBusMessage::createMethodCall(service, object, service, QStringLiteral("Probe"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            fail(tr("Could not contact the Typst plugin: %1").arg(reply.errorMessage()));
            return;
        }
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(
                    reply.arguments().value(0).toString().toUtf8(), &error);
        const QJsonObject data = document.object();
        if (reply.signature() != QStringLiteral("s") || reply.arguments().size() != 1
                || error.error != QJsonParseError::NoError || !document.isObject()
                || !data.value(QStringLiteral("protocol")).isDouble()
                || data.value(QStringLiteral("protocol")).toDouble() != 1
                || !data.value(QStringLiteral("ready")).isBool()
                || !data.value(QStringLiteral("reason")).isString()
                || !data.value(QStringLiteral("engines")).isArray()
                || (data.value(QStringLiteral("ready")).toBool()
                    && !data.value(QStringLiteral("engines")).toArray().contains(QStringLiteral("typst")))) {
            fail(tr("The Typst plugin returned an invalid response."));
            return;
        }
        for (const QJsonValue &engine : data.value(QStringLiteral("engines")).toArray()) {
            if (!engine.isString()) {
                fail(tr("The Typst plugin returned an invalid response."));
                return;
            }
        }
        m_ready = data.value(QStringLiteral("ready")).toBool();
        m_busy = false;
        if (!m_ready)
            m_error = data.value(QStringLiteral("reason")).toString().isEmpty()
                    ? tr("The Typst plugin is not ready.") : data.value(QStringLiteral("reason")).toString();
        emit statusChanged();
    });
}

void TypstClient::compileProject(const QString &project, const QString &root)
{
    if (m_busy)
        return;
    m_pdf.reset();
    m_log.clear();
    m_diagnostics.clear();
    m_error.clear();
    m_projectName = project;
    m_discardedCompilation = false;
    if (!m_ready) {
        fail(tr("The Typst plugin is not ready."));
        return;
    }
    Files files;
    if (!m_projects || !m_projects->readCompilationSnapshot(project, &files)) {
        fail(m_projects ? m_projects->error() : tr("The local project store is unavailable."));
        return;
    }
    if (!root.endsWith(QStringLiteral(".typ"), Qt::CaseInsensitive) || !files.contains(root)) {
        fail(tr("The project snapshot or main document is invalid."));
        return;
    }
    m_busy = true;
    m_compiling = true;
    emit statusChanged();
    QDBusMessage request = QDBusMessage::createMethodCall(service, object, service, QStringLiteral("Compile"));
    request << root << QVariant::fromValue(files);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 120000), this);
    new PackageProgressPoller(watcher, service, object, [this](const QVariantList &status) {
        handlePackageStatus(status.at(0).toString(), status.at(1).toString(), status.at(2).toString(),
                            status.at(3).toULongLong(), status.at(4).toULongLong());
    });
    const QStringList sourcePaths = files.keys();
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, sourcePaths]() {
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
            m_ready = false;
            fail(tr("Could not compile with Typst: %1").arg(reply.errorMessage()));
            return;
        }
        if (reply.signature() != QStringLiteral("bayss") || reply.arguments().size() != 4) {
            fail(tr("The Typst plugin returned an invalid response."));
            return;
        }
        const auto result = reply.arguments();
        const bool ok = result.at(0).toBool();
        const QByteArray pdf = result.at(1).toByteArray();
        const QString log = result.at(2).toString();
        const QString error = result.at(3).toString();
        if (pdf.size() > 16 * 1024 * 1024 || log.toUtf8().size() > 64 * 1024
                || error.toUtf8().size() > 1024) {
            fail(tr("The Typst plugin returned an oversized response."));
            return;
        }
        m_log = log;
        const QRegularExpression diagnostic(QStringLiteral("^(.+):([1-9][0-9]*):([1-9][0-9]*): error: (.+)$"));
        QStringList messages;
        for (const QString &line : log.split(QLatin1Char('\n'))) {
            const auto match = diagnostic.match(line);
            if (!match.hasMatch())
                continue;
            messages.append(line);
            bool rowOk = false, columnOk = false;
            const int row = match.captured(2).toInt(&rowOk);
            const int column = match.captured(3).toInt(&columnOk);
            QString path = match.captured(1);
            if (path.startsWith(QStringLiteral("./")))
                path.remove(0, 2);
            if (rowOk && columnOk && sourcePaths.contains(path))
                m_diagnostics.append(QVariantMap{{QStringLiteral("path"), path},
                    {QStringLiteral("line"), row}, {QStringLiteral("column"), column},
                    {QStringLiteral("message"), line}});
        }
        if (!ok) {
            if (!pdf.isEmpty()) {
                fail(tr("The Typst plugin returned an invalid response."));
                return;
            }
            const QString summary = error.isEmpty() || error == QStringLiteral("compile")
                    ? tr("Typst could not compile the project.") : tr("Typst compilation failed: %1").arg(error);
            fail(messages.isEmpty() ? summary : summary + QLatin1Char('\n') + messages.first());
            return;
        }
        if (!error.isEmpty() || !pdf.startsWith("%PDF-")) {
            fail(tr("The Typst plugin returned an invalid PDF."));
            return;
        }
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (cache.isEmpty() || !QDir().mkpath(cache)) {
            fail(tr("Could not access the temporary folder."));
            return;
        }
        QScopedPointer<QTemporaryFile> output(new QTemporaryFile(QDir(cache).filePath(QStringLiteral("typst-XXXXXX.pdf"))));
        if (!output->open() || output->write(pdf) != pdf.size() || !output->flush()) {
            fail(tr("Could not save the compiled PDF: %1").arg(output->errorString()));
            return;
        }
        output->close();
        m_pdf.swap(output);
        m_busy = false;
        m_compiling = false;
        emit statusChanged();
    });
}
