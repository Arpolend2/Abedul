#include "texcatalog.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace {
const int MaxCatalogBytes = 32 * 1024 * 1024;
const int MaxPackages = 16384;
const int MaxResolvedPackages = 256;
const qint64 MaxArchiveBytes = 32 * 1024 * 1024;

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool validPackageName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.+-]{0,127}$"));
    return pattern.match(name).hasMatch();
}

bool validFileName(const QString &name)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.+-]{0,127}\\.(?:sty|cls)$"));
    return pattern.match(name).hasMatch();
}
}

bool TexCatalog::load(const QByteArray &verifiedCatalog, QString *error)
{
    m_entries.clear();
    m_fileOwners.clear();
    m_loaded = false;
    if (error)
        error->clear();
    if (verifiedCatalog.isEmpty() || verifiedCatalog.size() > MaxCatalogBytes
            || verifiedCatalog.contains('\0'))
        return fail(error, QStringLiteral("The TeX Live catalog has an invalid size or content."));

    bool releaseFound = false;
    const QList<QByteArray> records = verifiedCatalog.split('\n');
    Entry entry;
    bool inRunFiles = false;
    bool hasName = false;
    const auto finishEntry = [&]() -> bool {
        if (!hasName)
            return true;
        if (!validPackageName(entry.package.name) || m_entries.contains(entry.package.name)
                || m_entries.size() >= MaxPackages)
            return false;
        if (entry.package.name == QStringLiteral("00texlive.config")
                && entry.package.dependencies.contains(QStringLiteral("release/2026")))
            releaseFound = true;
        m_entries.insert(entry.package.name, entry);
        return true;
    };
    for (QByteArray line : records) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty()) {
            if (!finishEntry())
                return fail(error, QStringLiteral("The TeX Live catalog contains invalid or duplicate packages."));
            entry = Entry();
            inRunFiles = false;
            hasName = false;
            continue;
        }
        if (line.startsWith(' ')) {
            if (inRunFiles && hasName) {
                const int end = line.indexOf(' ', 1);
                const QByteArray path = line.mid(1, end < 0 ? -1 : end - 1);
                const QString name = QFileInfo(QString::fromUtf8(path)).fileName();
                if (validFileName(name) && !entry.files.contains(name))
                    entry.files.append(name);
            }
            continue;
        }
        inRunFiles = false;
        const int space = line.indexOf(' ');
        if (space <= 0)
            continue;
        const QByteArray key = line.left(space);
        const QByteArray value = line.mid(space + 1);
        if (key == "name") {
            if (hasName)
                return fail(error, QStringLiteral("A TeX Live catalog entry has multiple names."));
            entry.package.name = QString::fromLatin1(value);
            hasName = true;
        } else if (key == "category") {
            entry.category = QString::fromLatin1(value);
        } else if (key == "depend") {
            entry.package.dependencies.append(QString::fromLatin1(value));
        } else if (key == "containersize") {
            bool ok = false;
            entry.package.archiveSize = value.toLongLong(&ok);
            if (!ok)
                entry.package.archiveSize = 0;
        } else if (key == "containerchecksum") {
            entry.package.archiveSha512 = value;
        } else if (key == "runfiles") {
            inRunFiles = true;
        }
    }
    if (!finishEntry())
        return fail(error, QStringLiteral("The TeX Live catalog contains invalid or duplicate packages."));
    if (!releaseFound)
        return fail(error, QStringLiteral("The TeX Live catalog is not for release 2026."));

    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        if (it->category != QStringLiteral("Package"))
            continue;
        for (const QString &file : it->files)
            m_fileOwners[file].append(it.key());
    }
    m_loaded = true;
    return true;
}

bool TexCatalog::resolveFile(const QString &file, const QSet<QString> &installed,
                             QList<Package> *packages, QString *error) const
{
    if (error)
        error->clear();
    if (!packages)
        return fail(error, QStringLiteral("No package destination was provided."));
    packages->clear();
    if (!m_loaded || !validFileName(file))
        return fail(error, QStringLiteral("The missing package file is invalid."));
    const QStringList owners = m_fileOwners.value(file);
    if (owners.size() != 1)
        return fail(error, owners.isEmpty() ? QStringLiteral("No TeX Live package provides %1.").arg(file)
                                            : QStringLiteral("Multiple TeX Live packages provide %1.").arg(file));
    QSet<QString> visiting;
    QSet<QString> resolved;
    QList<Package> result;
    if (!resolvePackage(owners.first(), installed, &visiting, &resolved, &result, error))
        return false;
    *packages = result;
    return true;
}

bool TexCatalog::resolvePackage(const QString &name, const QSet<QString> &installed,
                                QSet<QString> *visiting, QSet<QString> *resolved,
                                QList<Package> *packages, QString *error) const
{
    if (installed.contains(name) || resolved->contains(name))
        return true;
    if (visiting->contains(name))
        return fail(error, QStringLiteral("The TeX Live package dependencies contain a cycle."));
    if (!validPackageName(name) || visiting->size() + resolved->size() >= MaxResolvedPackages)
        return fail(error, QStringLiteral("The TeX Live package dependency is invalid or too large."));
    const auto it = m_entries.constFind(name);
    if (it == m_entries.cend() || it->category != QStringLiteral("Package"))
        return fail(error, QStringLiteral("The TeX Live dependency %1 is unavailable.").arg(name));
    static const QRegularExpression sha512(QStringLiteral("^[0-9a-f]{128}$"));
    if (it->package.archiveSize <= 0 || it->package.archiveSize > MaxArchiveBytes
            || !sha512.match(QString::fromLatin1(it->package.archiveSha512)).hasMatch())
        return fail(error, QStringLiteral("The archive metadata for %1 is invalid.").arg(name));
    visiting->insert(name);
    for (const QString &dependency : it->package.dependencies) {
        if (!resolvePackage(dependency, installed, visiting, resolved, packages, error))
            return false;
    }
    visiting->remove(name);
    resolved->insert(name);
    packages->append(it->package);
    return true;
}
