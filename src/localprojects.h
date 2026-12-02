#pragma once

#include <QObject>
#include <QByteArray>
#include <QMap>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QVariantList>

class LocalProjects : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool pluginInstalled READ pluginInstalled NOTIFY changed)
    Q_PROPERTY(bool tinyTeXInstalled READ tinyTeXInstalled NOTIFY changed)
    Q_PROPERTY(bool typstInstalled READ typstInstalled NOTIFY changed)
    Q_PROPERTY(bool pythonInstalled READ pythonInstalled NOTIFY changed)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit LocalProjects(const QString &manifestPath, const QString &documentsPath = QString(),
                           QObject *parent = nullptr);
    bool pluginInstalled() const;
    bool tinyTeXInstalled() const;
    bool typstInstalled() const;
    bool pythonInstalled() const;
    QVariantList projects() const;
    QString error() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool createProject(const QString &name);
    Q_INVOKABLE bool createTypedProject(const QString &name, const QString &type);
    Q_INVOKABLE bool deleteProject(const QString &name);
    Q_INVOKABLE QString linkedServerProjectId(const QString &name, const QString &server,
                                              const QString &userId) const;
    Q_INVOKABLE QVariantMap externalDocumentInfo(const QString &source);
    Q_INVOKABLE QVariantMap importExternalDocument(const QString &source);
    Q_INVOKABLE QString projectType(const QString &name) const;
    Q_INVOKABLE QString projectDraftId(const QString &name) const;
    Q_INVOKABLE bool hasServerCopy(const QString &server, const QString &userId, const QString &projectId);
    Q_INVOKABLE QString serverCopyFingerprint(const QString &server, const QString &userId,
                                             const QString &projectId);
    Q_INVOKABLE QVariantList snapshotServerCopy(const QString &server, const QString &userId,
                                                const QString &projectId,
                                                const QString &expectedFingerprint);
    Q_INVOKABLE void releaseUploadSnapshot();
    bool readCompilationSnapshot(const QString &projectName, QMap<QString, QByteArray> *files);
    Q_INVOKABLE QVariantList localFiles(const QString &projectName);
    Q_INVOKABLE QVariantList localFileEntries(const QString &projectName, const QString &directory);
    Q_INVOKABLE QString localFileUrl(const QString &projectName, const QString &path);
    Q_INVOKABLE bool createLocalEntity(const QString &projectName, const QString &directory,
                                       const QString &name, const QString &type);
    Q_INVOKABLE bool importLocalFile(const QString &projectName, const QString &directory,
                                     const QString &sourceUrl, const QString &name, bool overwrite);
    Q_INVOKABLE bool renameLocalEntity(const QString &projectName, const QString &path,
                                       const QString &newName);
    Q_INVOKABLE bool deleteLocalEntity(const QString &projectName, const QString &path);
    bool readLocalText(const QString &projectName, const QString &path, QString *text);
    bool saveLocalText(const QString &projectName, const QString &path,
                       const QString &expected, const QString &text);
    Q_INVOKABLE bool importServerArchive(const QString &server, const QString &userId,
                                         const QString &projectId, const QString &projectName,
                                         const QString &archivePath, bool overwrite);

signals:
    void changed();
    void serverCopySaved(const QString &projectId, const QString &path);
    void projectDeleted(const QString &name);

private:
    bool prepareDirectory();
    bool fail(const QString &error);
    bool localDirectoryPath(const QString &projectName, const QString &directory,
                            QString *absolutePath);
    bool localEntityPath(const QString &projectName, const QString &path, QString *absolutePath,
                         bool *isDirectory);
    bool findServerCopy(const QString &server, const QString &userId, const QString &projectId,
                        QString *path);
    bool localFilePath(const QString &projectName, const QString &path, QString *absolutePath);

    QString m_manifestPath;
    QString m_directory;
    QVariantList m_projects;
    QString m_error;
    QScopedPointer<QTemporaryDir> m_uploadSnapshot;
    bool m_pluginInstalled = false;
    bool m_typstInstalled = false;
    bool m_pythonInstalled = false;
};
