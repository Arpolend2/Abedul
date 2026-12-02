#pragma once

#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QScopedPointer>
#include <QTemporaryFile>

class LocalProjects;

class TinyTeXClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(bool compiling READ compiling NOTIFY statusChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QString log READ log NOTIFY statusChanged)
    Q_PROPERTY(QString pdfPath READ pdfPath NOTIFY statusChanged)

public:
    using Files = QMap<QString, QByteArray>;

    explicit TinyTeXClient(LocalProjects *projects, QObject *parent = nullptr);
    bool ready() const;
    bool busy() const;
    bool compiling() const;
    QString projectName() const;
    QString error() const;
    QString log() const;
    QString pdfPath() const;
    QString syncError() const;
    QByteArray syncData() const;
    QString snapshotSource() const;
    Files snapshotFiles() const;
    Q_INVOKABLE void probe();
    Q_INVOKABLE void compileProject(const QString &projectName, const QString &root);
    void compile(const QString &root, const Files &files);

signals:
    void statusChanged();
    void packageProgress(const QString &state, const QString &packageName, const QString &detail,
                         qulonglong downloaded, qulonglong total);

private slots:
    void handlePackageStatus(const QString &state, const QString &package, const QString &detail,
                             qulonglong downloaded, qulonglong total);

private:
    void finishWithError(const QString &error);
    void startCompile(const QString &root, const Files &files, bool withSync);

    bool m_ready = false;
    bool m_busy = false;
    bool m_compiling = false;
    bool m_discardedCompilation = false;
    bool m_packageStatusConnected = false;
    QString m_projectName;
    QString m_error;
    QString m_log;
    QString m_syncError;
    QByteArray m_syncData;
    QString m_snapshotSource;
    Files m_snapshotFiles;
    LocalProjects *m_projects;
    QScopedPointer<QTemporaryFile> m_pdf;
};
