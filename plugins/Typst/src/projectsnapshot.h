#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QTemporaryDir>

class ProjectSnapshot
{
public:
    using Files = QMap<QString, QByteArray>;
    static bool validate(const QString &root, const Files &files, QString *detail);
    bool prepare(const QString &root, const Files &files, QString *detail);
    QString sourceDirectory() const { return m_source; }
    QString outputDirectory() const { return m_output; }
    QString directory() const { return m_directory.path(); }

private:
    QTemporaryDir m_directory;
    QString m_source;
    QString m_output;
    bool m_used = false;
};
