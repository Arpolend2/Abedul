#include "compilejob.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>

#include <zlib.h>

namespace {
const int MaxLog = 64 * 1024;
const int MaxDiagnosticTail = 8 * 1024;
const qint64 MaxPdf = 16 * 1024 * 1024;
const qint64 MaxSyncCompressed = 8 * 1024 * 1024;
const qint64 MaxSyncUncompressed = 64 * 1024 * 1024;

bool validSyncGzip(const QByteArray &data)
{
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    stream.avail_in = static_cast<uInt>(data.size());
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return false;
    char buffer[16 * 1024];
    int status;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        status = inflate(&stream, Z_NO_FLUSH);
    } while (status == Z_OK && stream.total_out <= MaxSyncUncompressed);
    const bool valid = status == Z_STREAM_END && stream.avail_in == 0
            && stream.total_out > 0 && stream.total_out <= MaxSyncUncompressed;
    inflateEnd(&stream);
    return valid;
}
}

CompileJob::CompileJob(QObject *parent) : QObject(parent)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &CompileJob::collectOutput);
    connect(&m_process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, &CompileJob::processFinished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, QByteArray(), QStringLiteral("Could not start the TeX engine: %1")
                   .arg(m_process.errorString()));
    });
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_timedOut = true;
        m_process.kill();
    });
}

CompileJob::~CompileJob()
{
    m_timer.stop();
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(5000);
    }
}

void CompileJob::start(const QString &engine, const QString &root,
                       const ProjectSnapshot::Files &files, int timeoutMs, bool sync)
{
    startImpl(QString(), QString(), QString(), engine, root, files, timeoutMs, QString(), QString(), sync);
}

void CompileJob::startIsolated(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                               const QString &engine,
                               const QString &root, const ProjectSnapshot::Files &files, int timeoutMs,
                               const QString &texmfHome, const QString &texmfHomeRoot, bool sync)
{
    if (launcher.isEmpty() || runtimeRoot.isEmpty() || texRoot.isEmpty()) {
        if (!m_started) {
            m_started = true;
            finish(false, QByteArray(), QStringLiteral("The filesystem sandbox is unavailable."));
        }
        return;
    }
    startImpl(launcher, runtimeRoot, texRoot, engine, root, files, timeoutMs,
              texmfHome, texmfHomeRoot, sync);
}

void CompileJob::startImpl(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                           const QString &engine,
                           const QString &root, const ProjectSnapshot::Files &files, int timeoutMs,
                           const QString &texmfHome, const QString &texmfHomeRoot, bool sync)
{
    if (m_started)
        return;
    m_started = true;
    m_syncRequested = sync;
    QString error;
    const QFileInfo program(engine);
    if (!program.isAbsolute() || !program.isFile() || !program.isExecutable()) {
        finish(false, QByteArray(), QStringLiteral("The configured TeX engine is unavailable."));
        return;
    }
    if (!launcher.isEmpty()) {
        const QFileInfo sandbox(launcher);
        if (!sandbox.isAbsolute() || !sandbox.isFile() || !sandbox.isExecutable()
                || !QFileInfo(runtimeRoot).isAbsolute() || !QFileInfo(runtimeRoot).isDir()
                || !QFileInfo(texRoot).isAbsolute() || !QFileInfo(texRoot).isDir()) {
            finish(false, QByteArray(), QStringLiteral("The filesystem sandbox is unavailable."));
            return;
        }
        if (!texmfHomeRoot.isEmpty()) {
            const QFileInfo homeRoot(texmfHomeRoot);
            if (!homeRoot.isAbsolute() || !homeRoot.isDir() || homeRoot.isSymLink()) {
                finish(false, QByteArray(), QStringLiteral("The TeX package storage is unavailable."));
                return;
            }
        }
    }
    if (timeoutMs <= 0) {
        finish(false, QByteArray(), QStringLiteral("Invalid compilation timeout."));
        return;
    }
    if (!m_snapshot.prepare(root, files, &error)) {
        finish(false, QByteArray(), error);
        return;
    }
    const QString temporary = QFileInfo(m_snapshot.sourceDirectory()).absolutePath();
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("HOME"), temporary);
    environment.insert(QStringLiteral("PATH"), launcher.isEmpty() ? program.absolutePath() : runtimeRoot);
    if (!launcher.isEmpty()) {
        environment.insert(QStringLiteral("TEXMFCNF"),
                            texRoot + QLatin1Char(':')
                            + QDir(texRoot).filePath(QStringLiteral("texmf-dist/web2c")));
        environment.insert(QStringLiteral("TEXMFROOT"), texRoot);
        environment.insert(QStringLiteral("TEXMFDIST"), QDir(texRoot).filePath(QStringLiteral("texmf-dist")));
        environment.insert(QStringLiteral("TEXMFSYSVAR"), QDir(texRoot).filePath(QStringLiteral("texmf-var")));
        environment.insert(QStringLiteral("TEXMFSYSCONFIG"),
                           QDir(texRoot).filePath(QStringLiteral("texmf-config")));
        environment.insert(QStringLiteral("TEXMFLOCAL"), QDir(texRoot).filePath(QStringLiteral("texmf-local")));
    }
    environment.insert(QStringLiteral("TEXMFHOME"), texmfHome.isEmpty()
                       ? QDir(temporary).filePath(QStringLiteral("texmf-home")) : texmfHome);
    environment.insert(QStringLiteral("TEXMFVAR"), QDir(temporary).filePath(QStringLiteral("texmf-var")));
    environment.insert(QStringLiteral("TEXMFCONFIG"), QDir(temporary).filePath(QStringLiteral("texmf-config")));
    if (!texmfHomeRoot.isEmpty())
        environment.insert(QStringLiteral("ABEDUL_TEXMFHOME_ROOT"), texmfHomeRoot);
    environment.insert(QStringLiteral("openin_any"), QStringLiteral("p"));
    environment.insert(QStringLiteral("openout_any"), QStringLiteral("p"));
    if (!launcher.isEmpty())
        environment.insert(QStringLiteral("ABEDUL_LAUNCHER_PARENT_PID"),
                           QString::number(QCoreApplication::applicationPid()));
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(m_snapshot.sourceDirectory());
    m_process.setStandardInputFile(QProcess::nullDevice());
    QStringList arguments{
        QStringLiteral("-no-shell-escape"),
        QStringLiteral("-interaction=nonstopmode"),
        QStringLiteral("-halt-on-error"),
        QStringLiteral("-file-line-error"),
        QStringLiteral("-jobname=abedul"),
        QStringLiteral("-output-directory=") + m_snapshot.outputDirectory(),
        root
    };
    if (sync)
        arguments.prepend(QStringLiteral("-synctex=1"));
    if (!launcher.isEmpty()) {
        arguments.prepend(engine);
        arguments.prepend(temporary);
        arguments.prepend(texRoot);
        arguments.prepend(runtimeRoot);
    }
    m_process.setProgram(launcher.isEmpty() ? engine : launcher);
    m_process.setArguments(arguments);
    m_timer.start(timeoutMs);
    m_process.start();
}

QByteArray CompileJob::syncData() const
{
    return m_syncData;
}

QString CompileJob::syncSourceDirectory() const
{
    return m_syncData.isEmpty() ? QString() : m_snapshot.sourceDirectory();
}

QString CompileJob::syncError() const
{
    return m_syncError;
}

void CompileJob::collectOutput()
{
    const QByteArray data = m_process.readAllStandardOutput();
    m_diagnosticTail.append(data.right(MaxDiagnosticTail));
    if (m_diagnosticTail.size() > MaxDiagnosticTail)
        m_diagnosticTail.remove(0, m_diagnosticTail.size() - MaxDiagnosticTail);
    const int room = qMax(0, MaxLog - m_output.size());
    m_output.append(data.constData(), qMin(room, data.size()));
    if (data.size() > room)
        m_truncated = true;
}

QString CompileJob::missingPackageFile() const
{
    static const QRegularExpression errorPattern(QStringLiteral(
        "(?:^|\\n)(?:! |[^\\r\\n]{1,512}:[0-9]+: )"
        "LaTeX Error: File [`']([A-Za-z0-9][A-Za-z0-9_.+-]{0,127}\\.(?:sty|cls))' not found\\."));
    const QString tail = QString::fromUtf8(m_diagnosticTail);
    QRegularExpressionMatchIterator matches = errorPattern.globalMatch(tail);
    QString missing;
    while (matches.hasNext())
        missing = matches.next().captured(1);
    return missing;
}

QString CompileJob::missingType1Font() const
{
    static const QRegularExpression errorPattern(QStringLiteral(
        "(?:^|\\n)!pdfTeX error: [^\\r\\n]{1,256} \\(file "
        "([A-Za-z0-9][A-Za-z0-9_.+-]{0,127}\\.pfb)\\): cannot open Type 1 font"));
    const QRegularExpressionMatch match = errorPattern.match(QString::fromUtf8(m_diagnosticTail));
    return match.hasMatch() ? match.captured(1) : QString();
}

QString CompileJob::logText() const
{
    const QByteArray suffix = QByteArrayLiteral("\n[log truncated]");
    QByteArray utf8 = QString::fromUtf8(m_output).toUtf8();
    const bool truncated = m_truncated || utf8.size() > MaxLog;
    if (truncated)
        utf8.truncate(MaxLog - suffix.size() - 3);
    QString result = QString::fromUtf8(utf8);
    if (truncated)
        result += QString::fromLatin1(suffix);
    return result;
}

void CompileJob::processFinished(int exitCode, QProcess::ExitStatus status)
{
    collectOutput();
    if (m_timedOut) {
        finish(false, QByteArray(), QStringLiteral("Compilation timed out."));
    } else if (status != QProcess::NormalExit || exitCode != 0) {
        finish(false, QByteArray(), QStringLiteral("TeX compilation failed (exit code %1).").arg(exitCode));
    } else {
        const QString path = QDir(m_snapshot.outputDirectory()).filePath(QStringLiteral("abedul.pdf"));
        const QFileInfo info(path);
        QFile file(path);
        if (info.isSymLink() || !info.isFile() || !file.open(QIODevice::ReadOnly)) {
            finish(false, QByteArray(), QStringLiteral("The compiler did not produce a readable PDF."));
            return;
        }
        const QByteArray pdf = file.read(MaxPdf + 1);
        if (file.error() != QFileDevice::NoError)
            finish(false, QByteArray(), QStringLiteral("Could not read the generated PDF."));
        else if (pdf.size() > MaxPdf)
            finish(false, QByteArray(), QStringLiteral("The PDF exceeds the output limit."));
        else if (!pdf.startsWith("%PDF-"))
            finish(false, QByteArray(), QStringLiteral("The compiler output is not a PDF."));
        else {
            if (m_syncRequested) {
                const QDir output(m_snapshot.outputDirectory());
                QString syncPath = output.filePath(QStringLiteral("abedul.synctex.gz"));
                if (!QFileInfo::exists(syncPath))
                    syncPath = output.filePath(QStringLiteral("abedul.synctex(busy)"));
                const QFileInfo syncInfo(syncPath);
                QFile syncFile(syncPath);
                const QString source = m_snapshot.sourceDirectory();
                if (!QDir::isAbsolutePath(source) || source.toUtf8().size() > 4096) {
                    m_syncError = QStringLiteral("The SyncTeX snapshot path is unavailable or too long.");
                } else if (syncInfo.isSymLink() || !syncInfo.isFile() || !syncFile.open(QIODevice::ReadOnly)) {
                    m_syncError = QStringLiteral("The compiler did not produce readable SyncTeX data.");
                } else {
                    const QByteArray data = syncFile.read(MaxSyncCompressed + 1);
                    if (syncFile.error() != QFileDevice::NoError)
                        m_syncError = QStringLiteral("Could not read the generated SyncTeX data.");
                    else if (data.size() > MaxSyncCompressed)
                        m_syncError = QStringLiteral("The SyncTeX data exceeds the compressed output limit.");
                    else if (!validSyncGzip(data))
                        m_syncError = QStringLiteral("The SyncTeX data is invalid or exceeds the decompressed output limit.");
                    else
                        m_syncData = data;
                }
            }
            finish(true, pdf, QString());
        }
    }
}

void CompileJob::finish(bool ok, const QByteArray &pdf, const QString &error)
{
    if (m_finished)
        return;
    m_finished = true;
    m_timer.stop();
    emit finished(ok, pdf, logText(), error);
}
