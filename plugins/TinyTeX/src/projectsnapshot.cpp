#include "projectsnapshot.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

namespace {
const int MaxFiles = 512;
const qint64 MaxInput = 8 * 1024 * 1024;

bool validPath(const QString &path)
{
    if (path.isEmpty() || path.size() > 1024 || path.startsWith(QLatin1Char('-'))
            || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':')))
        return false;
    const QStringList parts = path.split(QLatin1Char('/'));
    for (const QString &part : parts) {
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral(".."))
            return false;
        for (const QChar ch : part) {
            if (ch.category() == QChar::Other_Control)
                return false;
        }
    }
    return true;
}

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}
}

bool ProjectSnapshot::validate(const QString &root, const Files &files, QString *error)
{
    if (error)
        error->clear();
    if (!validPath(root) || !root.endsWith(QStringLiteral(".tex"), Qt::CaseInsensitive))
        return fail(error, QStringLiteral("Invalid root document path."));
    if (files.isEmpty() || files.size() > MaxFiles)
        return fail(error, QStringLiteral("Invalid number of project files."));
    if (!files.contains(root))
        return fail(error, QStringLiteral("The root document is missing from the snapshot."));

    qint64 total = 0;
    QSet<QString> names;
    QSet<QString> directories;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QString path = it.key();
        if (!validPath(path))
            return fail(error, QStringLiteral("Invalid project path: %1").arg(path));
        if (it.value().size() > MaxInput - total)
            return fail(error, QStringLiteral("The project snapshot exceeds the input limit."));
        total += it.value().size();
        const QString folded = path.toCaseFolded();
        if (names.contains(folded))
            return fail(error, QStringLiteral("Project paths collide."));
        names.insert(folded);
        int slash = path.indexOf(QLatin1Char('/'));
        while (slash >= 0) {
            directories.insert(path.left(slash).toCaseFolded());
            slash = path.indexOf(QLatin1Char('/'), slash + 1);
        }
    }
    for (const QString &name : names) {
        if (directories.contains(name))
            return fail(error, QStringLiteral("A project file conflicts with a directory."));
    }
    return true;
}

bool ProjectSnapshot::prepare(const QString &root, const Files &files, QString *error)
{
    if (m_used)
        return fail(error, QStringLiteral("The project snapshot has already been prepared."));
    m_used = true;
    if (!validate(root, files, error))
        return false;
    if (!m_directory.isValid())
        return fail(error, QStringLiteral("Could not create a temporary project directory."));
    const QString source = QDir(m_directory.path()).filePath(QStringLiteral("source"));
    const QString output = QDir(m_directory.path()).filePath(QStringLiteral("output"));
    if (!QDir().mkpath(source) || !QDir().mkpath(output))
        return fail(error, QStringLiteral("Could not create the snapshot directory."));

    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QString path = QDir(source).filePath(it.key());
        if (!QDir().mkpath(QFileInfo(path).path()))
            return fail(error, QStringLiteral("Could not create a project directory."));
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)
                || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                || file.write(it.value()) != it.value().size() || !file.commit())
            return fail(error, QStringLiteral("Could not write project file: %1").arg(it.key()));
    }
    m_sourceDirectory = source;
    m_outputDirectory = output;
    return true;
}

QString ProjectSnapshot::outputDirectory() const
{
    return m_outputDirectory;
}

QString ProjectSnapshot::sourceDirectory() const
{
    return m_sourceDirectory;
}
