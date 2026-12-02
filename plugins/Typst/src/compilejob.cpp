#include "compilejob.h"
#include "packagearchive.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

namespace {
const int MaxLog = 65536;
const qint64 MaxPdf = 16 * 1024 * 1024;
}

CompileJob::CompileJob(QObject *parent, QNetworkAccessManager *network)
    : QObject(parent), m_packages(this, network)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &CompileJob::collect);
    connect(&m_process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, &CompileJob::processFinished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, QByteArray(), QStringLiteral("launch"), m_process.errorString());
    });
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_timedOut = true;
        m_packages.cancel();
        if (m_process.state() != QProcess::NotRunning)
            m_process.kill();
        else
            finish(false, QByteArray(), QStringLiteral("timeout"), QStringLiteral("Compilation/package loading exceeded its deadline."));
    });
    connect(&m_packages, &PackageStore::status, this, &CompileJob::packageStatus);
    connect(&m_packages, &PackageStore::finished, this,
            [this](bool ok, const QString &error, const QString &detail) {
        if (m_finished)
            return;
        if (m_timedOut || m_elapsed.elapsed() >= m_timeoutMs) {
            finish(false, QByteArray(), QStringLiteral("timeout"), QStringLiteral("Compilation/package loading exceeded its deadline."));
        } else if (!ok) {
            finish(false, QByteArray(), error, detail);
        } else {
            append(QStringLiteral("\n[package ready: @preview/%1]\n").arg(m_currentPackage).toUtf8());
            emit packageStatus(QStringLiteral("retrying"), m_currentPackage, QString(), 0, 0);
            run();
        }
    });
}

CompileJob::~CompileJob()
{
    m_timer.stop();
    disconnect(&m_packages, nullptr, this, nullptr);
    m_packages.cancel();
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(5000);
    }
}

void CompileJob::start(const QString &launcher, const QString &runtime, const QString &root,
                       const ProjectSnapshot::Files &files, int timeoutMs, const QString &cacheDirectory)
{
    if (m_started)
        return;
    m_started = true;
    QString detail;
    if (!ProjectSnapshot::validate(root, files, &detail)) {
        finish(false, QByteArray(), QStringLiteral("invalid-input"), detail);
        return;
    }
    const QFileInfo sandbox(launcher);
    const QFileInfo engine(QDir(runtime).filePath(QStringLiteral("typst")));
    if (!sandbox.isAbsolute() || !sandbox.isFile() || !sandbox.isExecutable()
            || !engine.isAbsolute() || !engine.isFile() || !engine.isExecutable()) {
        finish(false, QByteArray(), QStringLiteral("unavailable"),
               QStringLiteral("The packaged Typst runtime or isolation launcher is unavailable."));
        return;
    }
    if (timeoutMs <= 0 || timeoutMs > 110000) {
        finish(false, QByteArray(), QStringLiteral("invalid-input"), QStringLiteral("Invalid timeout."));
        return;
    }
    m_timeoutMs = timeoutMs;
    m_elapsed.start();
    if (!m_snapshot.prepare(root, files, &detail)) {
        finish(false, QByteArray(), QStringLiteral("storage"), detail);
        return;
    }
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("ABEDUL_TYPST_PARENT_PID"),
                       QString::number(QCoreApplication::applicationPid()));
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(m_snapshot.sourceDirectory());
    m_process.setStandardInputFile(QProcess::nullDevice());
    m_process.setProgram(launcher);
    m_process.setArguments(QStringList{runtime, m_snapshot.directory(), root});
    m_cacheDirectory = cacheDirectory.isEmpty()
        ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("packages"))
        : cacheDirectory;
    m_timer.start(qMax(1, timeoutMs - static_cast<int>(m_elapsed.elapsed())));
    run();
}

void CompileJob::run()
{
    if (m_elapsed.elapsed() >= m_timeoutMs) {
        finish(false, QByteArray(), QStringLiteral("timeout"), QStringLiteral("Compilation/package loading exceeded its deadline."));
        return;
    }
    const QString pdf = QDir(m_snapshot.outputDirectory()).filePath(QStringLiteral("abedul.pdf"));
    if ((QFileInfo(pdf).exists() || QFileInfo(pdf).isSymLink()) && !QFile::remove(pdf)) {
        finish(false, QByteArray(), QStringLiteral("storage"), QStringLiteral("Could not clear output before compiling."));
        return;
    }
    m_tail.clear();
    m_process.start();
}

void CompileJob::append(const QByteArray &data)
{
    const int room = qMax(0, MaxLog - m_output.size());
    m_output.append(data.constData(), qMin(room, data.size()));
    if (data.size() > room)
        m_truncated = true;
}

void CompileJob::collect()
{
    const QByteArray data = m_process.readAllStandardOutput();
    m_tail.append(data.right(16384));
    if (m_tail.size() > 16384)
        m_tail.remove(0, m_tail.size() - 16384);
    append(data);
}

void CompileJob::processFinished(int code, QProcess::ExitStatus status)
{
    collect();
    if (m_timedOut) {
        finish(false, QByteArray(), QStringLiteral("timeout"), QStringLiteral("Compilation/package loading exceeded its deadline."));
        return;
    }
    if (status != QProcess::NormalExit || code != 0) {
        const QString missing = PackageArchive::missingSpec(m_tail);
        if (status == QProcess::NormalExit && code != 125 && !missing.isEmpty()) {
            if (m_requested.contains(missing) || m_requested.size() >= 32) {
                finish(false, QByteArray(), QStringLiteral("compile"),
                       QStringLiteral("Typst package resolution repeated an installed package or exceeded 32 packages."));
                return;
            }
            m_requested.insert(missing);
            m_currentPackage = missing;
            append(QStringLiteral("\n[loading @preview/%1]\n").arg(missing).toUtf8());
            m_packages.obtain(missing, m_cacheDirectory,
                              QDir(m_snapshot.directory()).filePath(QStringLiteral("packages")),
                              qMax(1, m_timeoutMs - static_cast<int>(m_elapsed.elapsed())));
            return;
        }
        QString detail = QStringLiteral("Typst compilation failed (exit code %1).").arg(code);
        const QRegularExpression packageError(QStringLiteral(
            "(?:^|\\n)[^\\r\\n]*: error: (?:failed to download package|"
            "package not found|invalid package specification|unknown package namespace)\\b"));
        if (packageError.match(QString::fromUtf8(m_tail)).hasMatch())
            detail += QStringLiteral(" Only fixed-version @preview packages can be downloaded; "
                                     "other dependencies must be included in the project.");
        finish(false, QByteArray(), code == 125 ? QStringLiteral("launch") : QStringLiteral("compile"), detail);
        return;
    }
    const QString path = QDir(m_snapshot.outputDirectory()).filePath(QStringLiteral("abedul.pdf"));
    const QFileInfo info(path);
    QFile file(path);
    if (info.isSymLink() || !info.isFile() || info.size() > MaxPdf
            || !file.open(QIODevice::ReadOnly)) {
        finish(false, QByteArray(), QStringLiteral("output"), QStringLiteral("Missing, unreadable or oversized PDF."));
        return;
    }
    const QByteArray pdf = file.read(MaxPdf + 1);
    if (file.error() != QFileDevice::NoError || pdf.size() > MaxPdf || !pdf.startsWith("%PDF-")) {
        finish(false, QByteArray(), QStringLiteral("output"), QStringLiteral("Invalid PDF output."));
        return;
    }
    finish(true, pdf, QString());
}

void CompileJob::finish(bool ok, const QByteArray &pdf, const QString &error, const QString &detail)
{
    if (m_finished)
        return;
    m_finished = true;
    m_timer.stop();
    QString diagnostics = QString::fromUtf8(m_output);
    diagnostics.replace(QLatin1Char('\0'), QChar(0xfffd));
    QByteArray text = diagnostics.toUtf8();
    QString boundedDetail = detail.left(1024);
    boundedDetail.replace(QLatin1Char('\0'), QChar(0xfffd));
    const QByteArray reason = boundedDetail.isEmpty() ? QByteArray()
        : QByteArrayLiteral("\n") + boundedDetail.toUtf8();
    const QByteArray suffix = QByteArrayLiteral("\n[log truncated]");
    const bool truncated = m_truncated || detail.size() > 1024 || text.size() + reason.size() > MaxLog;
    const int limit = MaxLog - reason.size() - (truncated ? suffix.size() : 0);
    if (text.size() > limit) {
        text.truncate(limit);
        while (!text.isEmpty() && (static_cast<unsigned char>(text.at(text.size() - 1)) & 0xc0) == 0x80)
            text.chop(1);
        if (!text.isEmpty() && static_cast<unsigned char>(text.at(text.size() - 1)) >= 0xc0)
            text.chop(1);
    }
    text += reason;
    if (truncated)
        text += suffix;
    emit finished(ok, pdf, QString::fromUtf8(text), error);
}
