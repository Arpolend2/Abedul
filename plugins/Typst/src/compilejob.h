#pragma once

#include "projectsnapshot.h"
#include "packagestore.h"
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QSet>

class CompileJob : public QObject
{
    Q_OBJECT
public:
    explicit CompileJob(QObject *parent = nullptr, QNetworkAccessManager *network = nullptr);
    ~CompileJob() override;
    void start(const QString &launcher, const QString &runtime, const QString &root,
               const ProjectSnapshot::Files &files, int timeoutMs = 110000,
               const QString &cacheDirectory = QString());
signals:
    void finished(bool ok, const QByteArray &pdf, const QString &log, const QString &error);
    void packageStatus(const QString &state, const QString &package, const QString &detail,
                       quint64 downloaded, quint64 total);
private:
    void run();
    void append(const QByteArray &data);
    void collect();
    void processFinished(int code, QProcess::ExitStatus status);
    void finish(bool ok, const QByteArray &pdf, const QString &error, const QString &detail = QString());
    QProcess m_process;
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    PackageStore m_packages;
    ProjectSnapshot m_snapshot;
    QByteArray m_output;
    QByteArray m_tail;
    QString m_cacheDirectory;
    QString m_currentPackage;
    QSet<QString> m_requested;
    int m_timeoutMs = 0;
    bool m_truncated = false;
    bool m_started = false;
    bool m_finished = false;
    bool m_timedOut = false;
};
