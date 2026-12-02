#include "projectsnapshot.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

namespace {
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
            if (ch.category() == QChar::Other_Control || ch.isSurrogate())
                return false;
        }
    }
    return true;
}

bool fail(QString *detail, const QString &text)
{
    if (detail) {
        *detail = text;
        detail->replace(QLatin1Char('\0'), QChar(0xfffd));
    }
    return false;
}
}

bool ProjectSnapshot::validate(const QString &root, const Files &files, QString *detail)
{
    if (detail)
        detail->clear();
    if (!validPath(root) || !root.endsWith(QStringLiteral(".typ"), Qt::CaseInsensitive))
        return fail(detail, QStringLiteral("Invalid root document path; expected a relative .typ file."));
    if (files.isEmpty() || files.size() > 512)
        return fail(detail, QStringLiteral("Expected 1 to 512 project files."));
    if (!files.contains(root))
        return fail(detail, QStringLiteral("The root document is missing from the snapshot."));
    qint64 total = 0;
    QSet<QString> names;
    QSet<QString> directories;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        if (!validPath(it.key()))
            return fail(detail, QStringLiteral("Invalid project path: %1").arg(it.key()));
        if (it.value().size() > MaxInput - total)
            return fail(detail, QStringLiteral("The snapshot exceeds 8 MiB."));
        total += it.value().size();
        const QString folded = it.key().toCaseFolded();
        if (names.contains(folded))
            return fail(detail, QStringLiteral("Project paths collide."));
        names.insert(folded);
        int slash = it.key().indexOf(QLatin1Char('/'));
        while (slash >= 0) {
            directories.insert(it.key().left(slash).toCaseFolded());
            slash = it.key().indexOf(QLatin1Char('/'), slash + 1);
        }
    }
    for (const QString &name : names) {
        if (directories.contains(name))
            return fail(detail, QStringLiteral("A file conflicts with a project directory."));
    }
    return true;
}

bool ProjectSnapshot::prepare(const QString &root, const Files &files, QString *detail)
{
    if (m_used)
        return fail(detail, QStringLiteral("The snapshot was already prepared."));
    m_used = true;
    if (!validate(root, files, detail))
        return false;
    if (!m_directory.isValid())
        return fail(detail, QStringLiteral("Could not create a private temporary directory."));
    m_source = QDir(m_directory.path()).filePath(QStringLiteral("source"));
    m_output = QDir(m_directory.path()).filePath(QStringLiteral("output"));
    if (!QDir().mkpath(m_source) || !QDir().mkpath(m_output))
        return fail(detail, QStringLiteral("Could not create snapshot directories."));
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QString path = QDir(m_source).filePath(it.key());
        if (!QDir().mkpath(QFileInfo(path).path()))
            return fail(detail, QStringLiteral("Could not create a project directory."));
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)
                || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                || file.write(it.value()) != it.value().size() || !file.commit())
            return fail(detail, QStringLiteral("Could not write project file: %1").arg(it.key()));
    }
    return true;
}
