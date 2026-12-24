#pragma once

#include <QThread>

class QNetworkAccessManager;

class TexInstaller : public QThread
{
    Q_OBJECT

public:
    TexInstaller(const QString &file, const QString &runtimeRoot, const QString &texRoot,
                 const QString &storage,
                 const QString &verifier, const QString &launcher, int timeoutMs, QObject *parent = nullptr);
    ~TexInstaller() override;
    bool succeeded() const;
    QString error() const;
    // A catalog already verified earlier in the same compile request; skips its download.
    void setVerifiedCatalog(const QByteArray &catalog);
    QByteArray verifiedCatalog() const;
    static QString cmSuperRequest();

signals:
    void status(const QString &state, const QString &package, const QString &detail,
                quint64 downloaded, quint64 total);

protected:
    void run() override;

private:
    friend class TexInstallerTests;
    TexInstaller(const QString &file, const QString &runtimeRoot, const QString &texRoot,
                 const QString &storage, const QString &verifier, const QString &launcher,
                 int timeoutMs, QNetworkAccessManager *networkManager, QObject *parent);
    bool install(QString *error);
    QString m_file;
    QString m_runtimeRoot;
    QString m_texRoot;
    QString m_storage;
    QString m_verifier;
    QString m_launcher;
    QNetworkAccessManager *m_networkManager;
    QByteArray m_verifiedCatalog;
    QString m_error;
    int m_timeoutMs;
    bool m_succeeded = false;
};
