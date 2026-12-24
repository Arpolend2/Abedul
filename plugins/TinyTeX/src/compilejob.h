#pragma once

#include "projectsnapshot.h"

#include <QObject>
#include <QProcess>
#include <QTimer>

class CompileJob : public QObject
{
    Q_OBJECT

public:
    explicit CompileJob(QObject *parent = nullptr);
    ~CompileJob() override;

    void start(const QString &engine, const QString &root, const ProjectSnapshot::Files &files,
               int timeoutMs = 120000, bool sync = false);
    void startIsolated(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                       const QString &engine,
                       const QString &root, const ProjectSnapshot::Files &files, int timeoutMs = 120000,
                       const QString &texmfHome = QString(), const QString &texmfHomeRoot = QString(),
                       bool sync = false);
    QString missingPackageFile() const;
    QString missingType1Font() const;
    QByteArray syncData() const;
    QString syncSourceDirectory() const;
    QString syncError() const;

signals:
    void finished(bool ok, const QByteArray &pdf, const QString &log, const QString &error);

private:
    void startImpl(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                   const QString &engine,
                   const QString &root, const ProjectSnapshot::Files &files, int timeoutMs,
                   const QString &texmfHome, const QString &texmfHomeRoot, bool sync);
    void collectOutput();
    void finish(bool ok, const QByteArray &pdf, const QString &error);
    void processFinished(int exitCode, QProcess::ExitStatus status);
    QString logText() const;

    ProjectSnapshot m_snapshot;
    QProcess m_process;
    QTimer m_timer;
    QByteArray m_output;
    QByteArray m_diagnosticTail;
    QByteArray m_syncData;
    QString m_syncError;
    bool m_syncRequested = false;
    bool m_truncated = false;
    bool m_started = false;
    bool m_finished = false;
    bool m_timedOut = false;
};
