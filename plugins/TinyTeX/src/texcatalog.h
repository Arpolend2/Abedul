#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QStringList>

class TexCatalog
{
public:
    struct Package {
        QString name;
        QStringList dependencies;
        qint64 archiveSize = 0;
        QByteArray archiveSha512;
    };

    bool load(const QByteArray &verifiedCatalog, QString *error);
    bool resolveFile(const QString &file, const QSet<QString> &installed,
                     QList<Package> *packages, QString *error) const;

private:
    struct Entry {
        Package package;
        QStringList files;
        QString category;
    };
    bool resolvePackage(const QString &name, const QSet<QString> &installed,
                        QSet<QString> *visiting, QSet<QString> *resolved,
                        QList<Package> *packages, QString *error) const;

    QHash<QString, Entry> m_entries;
    QHash<QString, QStringList> m_fileOwners;
    bool m_loaded = false;
};
