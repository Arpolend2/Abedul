#include "service.h"
#include "compilejob.h"
#include "projectsnapshot.h"
#include "texinstaller.h"
#include "texstore.h"

#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
const int IdentityTimeoutMs = 3000;
const int CompileTimeoutMs = 110000;
const int RequestTimeoutMs = 900000;
const int MaxInstallAttempts = 16;

bool isApplicationBinary(const QString &path, const QString &application)
{
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned != path)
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

bool isCmSuperFont(const QString &texRoot, const QString &font)
{
    if (font.isEmpty())
        return false;
    const QString path = QDir(texRoot).filePath(QStringLiteral("texmf-abedul-fonts/cm-super-fonts.list"));
    const QFileInfo info(path);
    QFile file(path);
    if (!info.isFile() || info.isSymLink() || info.size() > 32768 || !file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray contents = file.read(32769);
    return file.error() == QFileDevice::NoError && contents.size() <= 32768
            && contents.split('\n').contains(font.toLatin1());
}
}

TinyTeXService::TinyTeXService(QObject *parent, const QDBusConnection &bus,
                               const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                               const QString &engine, const QString &storage,
                               const QString &verifier)
    : QDBusAbstractAdaptor(parent), m_bus(bus), m_launcher(launcher), m_runtimeRoot(runtimeRoot),
      m_texRoot(texRoot), m_engine(engine), m_storage(storage), m_verifier(verifier)
{
}

void TinyTeXService::setWindowOpener(const std::function<bool()> &opener)
{
    m_windowOpener = opener;
}

bool TinyTeXService::engineAvailable() const
{
    const QFileInfo launcher(m_launcher);
    const QFileInfo runtimeRoot(m_runtimeRoot);
    const QFileInfo engine(m_engine);
    return launcher.isAbsolute() && launcher.isFile() && launcher.isExecutable()
            && runtimeRoot.isAbsolute() && runtimeRoot.isDir()
            && QFileInfo(m_texRoot).isAbsolute() && QFileInfo(m_texRoot).isDir()
            && engine.isAbsolute() && engine.isFile() && engine.isExecutable()
            && QFileInfo(QDir(m_texRoot).filePath(QStringLiteral("texmf.cnf"))).isFile()
            && QFileInfo(QDir(m_texRoot).filePath(QStringLiteral("texmf-var/web2c/pdftex/pdflatex.fmt"))).isFile();
}

QString TinyTeXService::Probe() const
{
    const bool ready = engineAvailable();
    const QJsonObject status{
        {QStringLiteral("protocol"), 1},
        {QStringLiteral("ready"), ready},
        {QStringLiteral("reason"), ready ? QString() : QStringLiteral("The offline TeX engine is unavailable.")},
        {QStringLiteral("engines"), ready ? QJsonArray{QStringLiteral("pdflatex")} : QJsonArray()}
    };
    return QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
}

bool TinyTeXService::Compile(const QString &root, const QMap<QString, QByteArray> &files,
                             const QDBusMessage &message, QByteArray &pdf, QString &log, QString &error)
{
    pdf.clear();
    log.clear();
    return startCompile(root, files, message, error);
}

bool TinyTeXService::CompileWithSync(const QString &root, const QMap<QString, QByteArray> &files,
                                     const QDBusMessage &message, QByteArray &pdf, QByteArray &sync,
                                     QString &snapshotSource, QString &log, QString &error)
{
    pdf.clear();
    sync.clear();
    snapshotSource.clear();
    log.clear();
    const bool result = startCompile(root, files, message, error);
    error = error.left(1024);
    return result;
}

bool TinyTeXService::startCompile(const QString &root, const QMap<QString, QByteArray> &files,
                                  const QDBusMessage &message, QString &error)
{
    error.clear();
    if (!ProjectSnapshot::validate(root, files, &error))
        return false;
    if (!engineAvailable()) {
        error = QStringLiteral("The offline TeX engine is unavailable.");
        return false;
    }
    if (m_busy) {
        error = QStringLiteral("A compilation is already in progress.");
        return false;
    }
    if (!m_bus.isConnected() || message.service().isEmpty()) {
        error = QStringLiteral("Cannot identify the calling application.");
        return false;
    }
    m_busy = true;
    m_requestTime.start();
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.abedul"),
             [this, message, root, files](bool authorized) {
        if (!authorized) {
            reply(message, false, QByteArray(), QString(),
                  QStringLiteral("The calling application could not be authenticated."));
            return;
        }
        m_progressOwner = message.service();
        compile(message, root, files, 0);
    });
    return false;
}

bool TinyTeXService::ClearCache(const QDBusMessage &message, QString &error)
{
    error.clear();
    if (m_busy) {
        error = QStringLiteral("busy");
        return false;
    }
    if (!m_bus.isConnected() || message.service().isEmpty()) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    m_busy = true;
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.tinytex"),
             [this, message](bool authorized) {
        QString error;
        bool ok = false;
        if (!authorized) {
            error = QStringLiteral("unauthorized");
        } else {
            const QFileInfo storage(m_storage);
            if (!storage.isAbsolute() || storage.isSymLink()
                    || (storage.exists() && !storage.isDir())) {
                error = QStringLiteral("storage");
            } else if (storage.exists() && !QDir(m_storage).removeRecursively()) {
                error = QStringLiteral("storage");
            } else {
                ok = true;
            }
        }
        if (!m_bus.send(message.createReply(QVariantList{ok, error})))
            qWarning("Could not send TinyTeX cache cleanup reply");
        m_busy = false;
    });
    return false;
}

bool TinyTeXService::ShowWindow(const QDBusMessage &message, QString &error)
{
    error.clear();
    if (!m_bus.isConnected() || message.service().isEmpty()) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.tinytex"),
             [this, message](bool authorized) {
        const bool ok = authorized && m_windowOpener && m_windowOpener();
        const QString error = ok ? QString()
                                 : (authorized ? QStringLiteral("window") : QStringLiteral("unauthorized"));
        if (!m_bus.send(message.createReply(QVariantList{ok, error})))
            qWarning("Could not send TinyTeX window request reply");
    });
    return false;
}

void TinyTeXService::identify(const QString &name, const QString &callerApp,
                             const std::function<void(bool)> &finished, const QString &callerKey)
{
    QDBusMessage query = QDBusMessage::createMethodCall(
        QStringLiteral("ru.omp.am"), QStringLiteral("/ru/omp/am"),
        QStringLiteral("ru.omp.am.Identify"), QStringLiteral("IdentifyByBusName"));
    query << name;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(query, IdentityTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, callerApp, finished, callerKey](QDBusPendingCallWatcher *watcher) {
        const QDBusMessage result = watcher->reply();
        watcher->deleteLater();
        const bool identifyingCaller = callerKey.isEmpty();
        const QString app = identifyingCaller ? callerApp
                                              : QStringLiteral("ru.abedul.tinytex");
        if (result.type() != QDBusMessage::ReplyMessage || result.signature() != QStringLiteral("ss")
                || result.arguments().size() != 2
                || !isApplicationBinary(result.arguments().at(0).toString(), app)
                || result.arguments().at(1).toString().isEmpty()
                || (!identifyingCaller && result.arguments().at(1).toString() != callerKey)) {
            finished(false);
            return;
        }
        if (identifyingCaller) {
            identify(m_bus.baseService(), callerApp, finished, result.arguments().at(1).toString());
            return;
        }
        finished(true);
    });
}

QString TinyTeXService::GetPackageProgress(const QDBusMessage &message, QString &package, QString &detail,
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

void TinyTeXService::packageStatus(const QDBusMessage &request, const QString &state,
                                    const QString &package, const QString &detail,
                                    quint64 downloaded, quint64 total)
{
    QDBusMessage signal = QDBusMessage::createTargetedSignal(
        request.service(), QStringLiteral("/ru/abedul/tinytex"),
        QStringLiteral("ru.abedul.tinytex"), QStringLiteral("PackageStatus"));
    m_packageProgress = {state, package, detail, downloaded, total};
    signal.setArguments(m_packageProgress);
    if (!m_bus.send(signal))
        qWarning("Could not send TinyTeX package status");
}

void TinyTeXService::compile(const QDBusMessage &request, const QString &root,
                             const QMap<QString, QByteArray> &files, int attempt,
                             const QByteArray &verifiedCatalog)
{
    const qint64 remaining = RequestTimeoutMs - m_requestTime.elapsed();
    if (remaining <= 0) {
        reply(request, false, QByteArray(), QString(), QStringLiteral("The compilation request timed out."));
        return;
    }
    if (!QDir().mkpath(m_storage)) {
        reply(request, false, QByteArray(), QString(), QStringLiteral("The TeX package storage is unavailable."));
        return;
    }
    TexStore store(m_storage);
    QString storeError;
    if (!store.load(&storeError)) {
        reply(request, false, QByteArray(), QString(), storeError);
        return;
    }
    const bool cmSuperInstalled = store.installed().contains(TexInstaller::cmSuperRequest());
    auto *job = new CompileJob(this);
    connect(job, &CompileJob::finished, this,
            [this, job, request, root, files, attempt, verifiedCatalog, cmSuperInstalled](
                    bool ok, const QByteArray &pdf, const QString &log, const QString &error) {
        QString missing = job->missingPackageFile();
        if (!ok && missing.isEmpty() && !cmSuperInstalled
                && isCmSuperFont(m_texRoot, job->missingType1Font()))
            missing = TexInstaller::cmSuperRequest();
        const QByteArray sync = job->syncData();
        const QString snapshotSource = job->syncSourceDirectory();
        const QString syncError = job->syncError();
        job->deleteLater();
        if (ok || missing.isEmpty()) {
            reply(request, ok, pdf, log, ok && !syncError.isEmpty() ? syncError : error,
                  sync, snapshotSource);
            return;
        }
        const qint64 remaining = RequestTimeoutMs - m_requestTime.elapsed();
        if (attempt >= MaxInstallAttempts || remaining <= 0) {
            const QString reason = QStringLiteral("The TeX package installation limit was reached.");
            packageStatus(request, QStringLiteral("error"), missing, reason, 0, 0);
            reply(request, false, QByteArray(), log, reason);
            return;
        }
        auto *installer = new TexInstaller(missing, m_runtimeRoot, m_texRoot, m_storage,
                                           m_verifier, m_launcher,
                                           static_cast<int>(remaining), this);
        installer->setVerifiedCatalog(verifiedCatalog);
        connect(installer, &TexInstaller::status, this,
                [this, request](const QString &state, const QString &package, const QString &detail,
                                quint64 downloaded, quint64 total) {
            packageStatus(request, state, package, detail, downloaded, total);
        });
        connect(installer, &QThread::finished, this,
                [this, installer, request, root, files, attempt, log, missing]() {
            const bool success = installer->succeeded();
            const QString error = installer->error();
            const QByteArray catalog = installer->verifiedCatalog();
            installer->deleteLater();
            if (!success) {
                reply(request, false, QByteArray(), log, error);
                return;
            }
            packageStatus(request, QStringLiteral("retrying"), missing, QString(), 0, 0);
            compile(request, root, files, attempt + 1, catalog);
        });
        installer->start();
    });
    const QString fontTree = QDir(m_texRoot).filePath(QStringLiteral("texmf-abedul-fonts"));
    job->startIsolated(m_launcher, m_runtimeRoot, m_texRoot, m_engine, root, files,
                       static_cast<int>(qMin<qint64>(CompileTimeoutMs, remaining)),
                       store.texmfHome(QFileInfo(fontTree).isDir() ? fontTree : QString()),
                       m_storage,
                       request.member() == QStringLiteral("CompileWithSync"));
}

void TinyTeXService::reply(const QDBusMessage &request, bool ok, const QByteArray &pdf,
                           const QString &log, const QString &error,
                           const QByteArray &sync, const QString &snapshotSource)
{
    const QVariantList result = request.member() == QStringLiteral("CompileWithSync")
            ? QVariantList{ok, pdf, sync, snapshotSource, log, error.left(1024)}
            : QVariantList{ok, pdf, log, error};
    QDBusMessage response = request.createReply(result);
    if (!m_bus.send(response))
        qWarning("Could not send TinyTeX compilation reply");
    m_packageProgress.clear();
    m_progressOwner.clear();
    m_busy = false;
}
