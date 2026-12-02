#include "service.h"

#include <QCoreApplication>
#include <QBuffer>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

namespace {
const int maxInput = 256 * 1024;
const int maxOutput = 64 * 1024;
const int maxPlotCount = 8;
const int maxPlotImageBytes = 2 * 1024 * 1024;
const int maxPlotTotalBytes = 8 * 1024 * 1024;
const int identityTimeout = 3000;
const int runTimeout = 15000;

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

QString boundedUtf8(const QByteArray &bytes, bool truncated)
{
    const QString marker = QStringLiteral("\n[output truncated]\n");
    QString text = QString::fromUtf8(bytes);
    const int limit = maxOutput - (truncated ? marker.toUtf8().size() : 0);
    while (text.toUtf8().size() > limit && !text.isEmpty()) {
        const int excess = text.toUtf8().size() - limit;
        text.chop(qMin(text.size(), qMax(1, excess)));
        truncated = true;
    }
    if (truncated) {
        while (text.toUtf8().size() + marker.toUtf8().size() > maxOutput && !text.isEmpty())
            text.chop(1);
        text += marker;
    }
    return text;
}
}

PythonService::PythonService(QObject *parent, const QDBusConnection &bus, const QString &home,
                             const QString &python, const QString &launcher)
    : QDBusAbstractAdaptor(parent), m_bus(bus), m_home(home), m_python(python), m_launcher(launcher)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_failure = tr("Python execution timed out.");
        m_process.kill();
    });
    connect(&m_process, &QProcess::started, this, [this]() {
        if (m_process.write(m_source) != m_source.size()) {
            m_failure = tr("Could not send the Python block to the interpreter.");
            m_process.kill();
        } else {
            m_executionStarted = true;
        }
        m_source.clear();
        m_process.closeWriteChannel();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this,
            [this]() { collect(QProcess::StandardOutput, m_out); });
    connect(&m_process, &QProcess::readyReadStandardError, this,
            [this]() { collect(QProcess::StandardError, m_err); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(tr("Could not start Python: %1").arg(m_process.errorString()));
    });
    connect(&m_process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        collect(QProcess::StandardOutput, m_out);
        collect(QProcess::StandardError, m_err);
        QString error = m_failure;
        if (error.isEmpty() && status != QProcess::NormalExit)
            error = tr("Python stopped or crashed.");
        else if (error.isEmpty() && exitCode != 0)
            error = tr("Python exited with code %1.").arg(exitCode);
        finish(error);
    });
}

PythonService::~PythonService()
{
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished();
    }
}

void PythonService::setWindowOpener(const std::function<bool()> &opener)
{
    m_windowOpener = opener;
}

bool PythonService::ready() const
{
    return QFileInfo(m_python).isExecutable() && QFileInfo(m_launcher).isExecutable()
            && QFileInfo(QDir(m_home).filePath(QStringLiteral("lib/python311.zip"))).isFile();
}

QString PythonService::Probe() const
{
    const bool available = ready();
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("protocol"), 1}, {QStringLiteral("ready"), available},
        {QStringLiteral("reason"), available ? QString() : tr("The bundled Python runtime is unavailable.")}
    }).toJson(QJsonDocument::Compact));
}

bool PythonService::Run(const QString &source, const QDBusMessage &message, QString &out,
                        QString &err, QString &error)
{
    return run(source, message, out, err, error, false);
}

bool PythonService::RunWithPlots(const QString &source, const QDBusMessage &message, QString &out,
                                 QString &err, QString &error, QStringList &plots, bool &executed)
{
    plots.clear();
    executed = false;
    return run(source, message, out, err, error, true);
}

bool PythonService::run(const QString &source, const QDBusMessage &message, QString &out,
                        QString &err, QString &error, bool capturePlots)
{
    out.clear();
    err.clear();
    error.clear();
    const QByteArray bytes = source.toUtf8();
    if (source.contains(QChar::Null) || bytes.size() > maxInput)
        error = tr("The Python block is invalid or exceeds 256 KiB.");
    else if (!ready())
        error = tr("The bundled Python runtime is unavailable.");
    else if (m_busy)
        error = tr("A Python block is already running.");
    else if (!m_bus.isConnected() || message.service().isEmpty())
        error = tr("Cannot identify the calling application.");
    if (!error.isEmpty())
        return false;
    m_out.clear();
    m_err.clear();
    m_failure.clear();
    m_capturePlots = capturePlots;
    m_executionStarted = false;
    m_busy = true;
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.abedul"), QString(),
             [this, message, bytes, capturePlots](bool authorized) {
        if (!authorized) {
            m_request = message;
            finish(tr("The calling application could not be authenticated."));
            return;
        }
        start(message, bytes, capturePlots);
    });
    return false;
}

bool PythonService::ShowWindow(const QDBusMessage &message, QString &error)
{
    error.clear();
    if (!m_bus.isConnected() || message.service().isEmpty()) {
        error = QStringLiteral("unauthorized");
        return false;
    }
    message.setDelayedReply(true);
    identify(message.service(), QStringLiteral("ru.abedul.python"), QString(),
             [this, message](bool authorized) {
        const bool ok = authorized && m_windowOpener && m_windowOpener();
        const QString error = ok ? QString()
                                 : (authorized ? QStringLiteral("window") : QStringLiteral("unauthorized"));
        if (!m_bus.send(message.createReply(QVariantList{ok, error})))
            qWarning("Could not send Python window request reply");
    });
    return false;
}

void PythonService::identify(const QString &name, const QString &callerApp, const QString &key,
                             const std::function<void(bool)> &done)
{
    QDBusMessage query = QDBusMessage::createMethodCall(
        QStringLiteral("ru.omp.am"), QStringLiteral("/ru/omp/am"),
        QStringLiteral("ru.omp.am.Identify"), QStringLiteral("IdentifyByBusName"));
    query << name;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(query, identityTimeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, callerApp, key, done]() {
        const QDBusMessage result = watcher->reply();
        watcher->deleteLater();
        const QString app = key.isEmpty() ? callerApp : QStringLiteral("ru.abedul.python");
        if (result.type() != QDBusMessage::ReplyMessage || result.signature() != QStringLiteral("ss")
                || result.arguments().size() != 2 || !applicationBinary(result.arguments().at(0).toString(), app)
                || result.arguments().at(1).toString().isEmpty()
                || (!key.isEmpty() && result.arguments().at(1).toString() != key)) {
            done(false);
            return;
        }
        if (key.isEmpty())
            identify(m_bus.baseService(), callerApp, result.arguments().at(1).toString(), done);
        else
            done(true);
    });
}

void PythonService::start(const QDBusMessage &message, const QByteArray &source, bool capturePlots)
{
    m_request = message;
    m_out.clear();
    m_err.clear();
    m_failure.clear();
    m_capturePlots = capturePlots;
    m_executionStarted = false;
    m_work.reset(new QTemporaryDir);
    if (!m_work->isValid()) {
        finish(tr("Could not create a temporary working directory."));
        return;
    }
    const QString plotDirectory = QDir(m_work->path()).filePath(QStringLiteral("plots"));
    if (capturePlots && !QDir().mkpath(plotDirectory)) {
        finish(tr("Could not create a temporary plot directory."));
        return;
    }
    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    env.insert(QStringLiteral("HOME"), m_work->path());
    env.insert(QStringLiteral("TMPDIR"), m_work->path());
    env.insert(QStringLiteral("MPLCONFIGDIR"), m_work->path());
    env.insert(QStringLiteral("MPLBACKEND"), QStringLiteral("Agg"));
    env.insert(QStringLiteral("OPENBLAS_NUM_THREADS"), QStringLiteral("1"));
    env.insert(QStringLiteral("OMP_NUM_THREADS"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONHOME"), m_home);
    env.insert(QStringLiteral("PYTHONPATH"), QDir(m_home).filePath(QStringLiteral("lib/site-packages")));
    env.insert(QStringLiteral("LD_LIBRARY_PATH"), QDir(m_home).filePath(QStringLiteral("lib")));
    env.insert(QStringLiteral("PYTHONNOUSERSITE"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
    if (capturePlots)
        env.insert(QStringLiteral("ABEDUL_PLOT_DIR"), plotDirectory);
    m_process.setProcessEnvironment(env);
    m_process.setWorkingDirectory(m_work->path());
    m_source = source;
    const QString command = capturePlots ? QStringLiteral(
        "import io, os, sys\n"
        "source = sys.stdin.buffer.read().decode('utf-8')\n"
        "sys.stdin = open(os.devnull)\n"
        "_abedul_plt = None\n"
        "try:\n"
        "    import matplotlib.pyplot as _abedul_plt\n"
        "except Exception as exc:\n"
        "    sys.stderr.write('Abedul plot capture is unavailable: %s\\n' % exc)\n"
        "_abedul_plot_dir = os.environ['ABEDUL_PLOT_DIR']\n"
        "_abedul_plot_count = 0\n"
        "_abedul_plot_bytes = 0\n"
        "def _abedul_save_plots(*args, **kwargs):\n"
        "    global _abedul_plot_count, _abedul_plot_bytes\n"
        "    if _abedul_plt is None:\n"
        "        return None\n"
        "    numbers = _abedul_plt.get_fignums()\n"
        "    for number in numbers[:8]:\n"
        "        if _abedul_plot_count >= 8:\n"
        "            break\n"
        "        figure = _abedul_plt.figure(number)\n"
        "        try:\n"
        "            width, height = map(float, figure.get_size_inches())\n"
        "            scale = min(1.0, 12.0 / max(width, 0.01), 9.0 / max(height, 0.01))\n"
        "            figure.set_size_inches(width * scale, height * scale, forward=False)\n"
        "            image = None\n"
        "            for dpi in (96, 72, 48):\n"
        "                buffer = io.BytesIO()\n"
        "                figure.savefig(buffer, format='png', dpi=dpi, bbox_inches='tight')\n"
        "                candidate = buffer.getvalue()\n"
        "                if len(candidate) <= 2 * 1024 * 1024 and _abedul_plot_bytes + len(candidate) <= 8 * 1024 * 1024:\n"
        "                    image = candidate\n"
        "                    break\n"
        "            if image is None:\n"
        "                sys.stderr.write('Abedul could not include a plot within the image size limit.\\n')\n"
        "                continue\n"
        "            path = os.path.join(_abedul_plot_dir, 'plot-%03d.png' % _abedul_plot_count)\n"
        "            with open(path, 'wb') as output:\n"
        "                output.write(image)\n"
        "            _abedul_plot_count += 1\n"
        "            _abedul_plot_bytes += len(image)\n"
        "        except Exception as exc:\n"
        "            sys.stderr.write('Abedul could not save a plot: %s\\n' % exc)\n"
        "        finally:\n"
        "            _abedul_plt.close(figure)\n"
        "    if len(numbers) > 8:\n"
        "        sys.stderr.write('Abedul displays at most 8 plots per run.\\n')\n"
        "    _abedul_plt.close('all')\n"
        "    return None\n"
        "if _abedul_plt is not None:\n"
        "    _abedul_plt.show = _abedul_save_plots\n"
        "try:\n"
        "    exec(compile(source, '<document>', 'exec'), {'__name__': '__main__', '__file__': '<document>'})\n"
        "finally:\n"
        "    _abedul_save_plots()\n")
        : QStringLiteral(
        "import os, sys\n"
        "source = sys.stdin.buffer.read().decode('utf-8')\n"
        "sys.stdin = open(os.devnull)\n"
        "exec(compile(source, '<document>', 'exec'), {'__name__': '__main__', '__file__': '<document>'})\n");
    m_timer.start(runTimeout);
    m_process.start(m_launcher, QStringList() << m_python << QStringLiteral("-u")
                    << QStringLiteral("-c") << command);
}

QStringList PythonService::collectPlots()
{
    QStringList plots;
    if (!m_work || !m_capturePlots)
        return plots;
    int totalBytes = 0;
    for (int index = 0; index < maxPlotCount; ++index) {
        const QString path = QDir(m_work->path()).filePath(
                    QStringLiteral("plots/plot-%1.png").arg(index, 3, 10, QLatin1Char('0')));
        QFile file(path);
        if (!file.exists())
            break;
        if (!file.open(QIODevice::ReadOnly)) {
            m_err += (QLatin1Char('\n') + tr("Abedul could not read a generated plot.")
                      + QLatin1Char('\n')).toUtf8();
            continue;
        }
        const QByteArray png = file.read(maxPlotImageBytes + 1);
        if (png.isEmpty() || png.size() > maxPlotImageBytes
                || totalBytes + png.size() > maxPlotTotalBytes) {
            m_err += (QLatin1Char('\n') + tr("Abedul omitted a plot that exceeded the image size limit.")
                      + QLatin1Char('\n')).toUtf8();
            break;
        }
        QBuffer buffer;
        buffer.setData(png);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "png");
        const QSize size = reader.size();
        if (!reader.canRead() || !size.isValid() || size.width() > 2000 || size.height() > 1500
                || qint64(size.width()) * size.height() > 3000000) {
            m_err += (QLatin1Char('\n') + tr("Abedul omitted an invalid or oversized plot.")
                      + QLatin1Char('\n')).toUtf8();
            continue;
        }
        plots.append(QString::fromLatin1(png.toBase64()));
        totalBytes += png.size();
    }
    return plots;
}

void PythonService::collect(QProcess::ProcessChannel channel, QByteArray &target)
{
    m_process.setReadChannel(channel);
    const qint64 limit = maxOutput + 1 - target.size();
    if (limit > 0)
        target += m_process.read(limit);
    if (target.size() > maxOutput) {
        m_failure = tr("Python output exceeded the limit.");
        if (m_process.state() != QProcess::NotRunning)
            m_process.kill();
    }
}

void PythonService::finish(const QString &error)
{
    if (!m_busy)
        return;
    m_timer.stop();
    const QStringList plots = m_capturePlots ? collectPlots() : QStringList();
    const bool outTruncated = m_out.size() > maxOutput;
    const bool errTruncated = m_err.size() > maxOutput;
    QVariantList result{error.isEmpty(), boundedUtf8(m_out, outTruncated),
                        boundedUtf8(m_err, errTruncated), error.left(1024)};
    if (m_capturePlots)
        result << plots << m_executionStarted;
    if (!m_bus.send(m_request.createReply(result)))
        qWarning("Could not send Python execution reply");
    m_work.reset();
    m_capturePlots = false;
    m_executionStarted = false;
    m_busy = false;
}
