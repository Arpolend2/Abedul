#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QTemporaryDir>

class ProjectSnapshot
{
public:
    using Files = QMap<QString, QByteArray>;

    static bool validate(const QString &root, const Files &files, QString *error);
    bool prepare(const QString &root, const Files &files, QString *error);
    QString sourceDirectory() const;
    QString outputDirectory() const;

private:
    QTemporaryDir m_directory;
    QString m_sourceDirectory;
    QString m_outputDirectory;
    bool m_used = false;
};
