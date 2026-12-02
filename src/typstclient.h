#pragma once

#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QScopedPointer>
#include <QTemporaryFile>
#include <QVariantList>

class LocalProjects;

class TypstClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(bool compiling READ compiling NOTIFY statusChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QString log READ log NOTIFY statusChanged)
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY statusChanged)
    Q_PROPERTY(QString pdfPath READ pdfPath NOTIFY statusChanged)
public:
    explicit TypstClient(LocalProjects *projects, QObject *parent = nullptr);
    bool ready() const { return m_ready; }
    bool busy() const { return m_busy; }
    bool compiling() const { return m_compiling; }
    QString projectName() const { return m_projectName; }
    QString error() const { return m_error; }
    QString log() const { return m_log; }
    QVariantList diagnostics() const { return m_diagnostics; }
    QString pdfPath() const { return m_pdf ? m_pdf->fileName() : QString(); }
    Q_INVOKABLE void probe();
    Q_INVOKABLE void compileProject(const QString &project, const QString &root);
signals:
    void statusChanged();
    void packageProgress(const QString &state, const QString &packageName, const QString &detail,
                         qulonglong downloaded, qulonglong total);
private slots:
    void handlePackageStatus(const QString &state, const QString &packageName, const QString &detail,
                             qulonglong downloaded, qulonglong total);
private:
    void fail(const QString &error);
    LocalProjects *m_projects;
    bool m_ready = false;
    bool m_busy = false;
    bool m_compiling = false;
    bool m_discardedCompilation = false;
    bool m_packageStatusConnected = false;
    QString m_projectName;
    QString m_error;
    QString m_log;
    QVariantList m_diagnostics;
    QScopedPointer<QTemporaryFile> m_pdf;
};
