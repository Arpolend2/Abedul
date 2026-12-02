#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
#include <memory>

class PythonService : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.python")
public:
    PythonService(QObject *parent, const QDBusConnection &bus, const QString &home,
                  const QString &python, const QString &launcher);
    ~PythonService() override;
    void setWindowOpener(const std::function<bool()> &opener);
public slots:
    QString Probe() const;
    bool Run(const QString &source, const QDBusMessage &message, QString &out,
             QString &err, QString &error);
    bool RunWithPlots(const QString &source, const QDBusMessage &message, QString &out,
                      QString &err, QString &error, QStringList &plots, bool &executed);
    bool ShowWindow(const QDBusMessage &message, QString &error);
private:
    void identify(const QString &name, const QString &callerApp, const QString &key,
                  const std::function<void(bool)> &done);
    bool run(const QString &source, const QDBusMessage &message, QString &out,
             QString &err, QString &error, bool capturePlots);
    void start(const QDBusMessage &message, const QByteArray &source, bool capturePlots);
    QStringList collectPlots();
    void collect(QProcess::ProcessChannel channel, QByteArray &target);
    void finish(const QString &error);
    bool ready() const;
    QDBusConnection m_bus;
    QString m_home, m_python, m_launcher;
    QProcess m_process;
    QTimer m_timer;
    std::unique_ptr<QTemporaryDir> m_work;
    QDBusMessage m_request;
    QByteArray m_source, m_out, m_err;
    QString m_failure;
    bool m_capturePlots = false;
    bool m_executionStarted = false;
    std::function<bool()> m_windowOpener;
    bool m_busy = false;
};
