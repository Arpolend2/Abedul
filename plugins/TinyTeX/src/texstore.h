#pragma once

#include "texcatalog.h"

#include <QList>
#include <QScopedPointer>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>

class TexStore
{
public:
    explicit TexStore(const QString &directory);
    bool load(QString *error);
    QSet<QString> installed() const;
    QString texmfHome(const QString &fontTree = QString()) const;
    bool begin(QString *error);
    bool add(const TexCatalog::Package &package, const QByteArray &archive, QString *error);
    bool commit(QString *error);

private:
    struct Installed {
        QString name;
        QString relativePath;
    };
    QString m_directory;
    QList<Installed> m_installed;
    QList<Installed> m_pending;
    QScopedPointer<QTemporaryDir> m_transaction;
    qint64 m_archiveBytes = 0;
    qint64 m_expandedBytes = 0;
    bool m_loaded = false;
};
