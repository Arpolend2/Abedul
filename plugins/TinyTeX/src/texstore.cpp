#include "texstore.h"
#include "texarchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
const int MaxInstalledPackages = 512;
const int MaxManifestBytes = 256 * 1024;
const qint64 MaxTransactionArchives = 128 * 1024 * 1024;
const qint64 MaxStoredBytes = 512 * 1024 * 1024;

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

bool validRelativePath(const QString &path)
{
    static const QRegularExpression pattern(QStringLiteral("^tx-[A-Za-z0-9]{6}/[0-9a-f]{64}$"));
    return pattern.match(path).hasMatch();
}

bool accountTree(const QString &path, qint64 *total)
{
    QDirIterator iterator(path, QDir::AllEntries | QDir::Hidden | QDir::System
                          | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const QFileInfo info = iterator.fileInfo();
        if (info.isSymLink() || (!info.isFile() && !info.isDir()))
            return false;
        if (info.isFile()) {
            if (info.size() > MaxStoredBytes - *total)
                return false;
            *total += info.size();
        }
    }
    return true;
}
}

TexStore::TexStore(const QString &directory)
    : m_directory(directory)
{
}

bool TexStore::load(QString *error)
{
    m_loaded = false;
    m_installed.clear();
    m_pending.clear();
    m_transaction.reset();
    m_archiveBytes = 0;
    m_expandedBytes = 0;
    if (error)
        error->clear();
    const QFileInfo root(m_directory);
    if (!root.isAbsolute() || root.isSymLink() || !root.isDir()
            || m_directory.contains(QLatin1Char(',')) || m_directory.contains(QLatin1Char('{'))
            || m_directory.contains(QLatin1Char('}')))
        return fail(error, QStringLiteral("The TeX package storage directory is unavailable."));
    const QString manifestPath = QDir(m_directory).filePath(QStringLiteral("installed.json"));
    if (!QFileInfo::exists(manifestPath)) {
        m_loaded = true;
        return true;
    }
    const QFileInfo info(manifestPath);
    QFile file(manifestPath);
    if (info.isSymLink() || !info.isFile() || info.size() > MaxManifestBytes
            || !file.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("The TeX package manifest is unreadable."));
    QJsonParseError jsonError;
    const QJsonDocument document = QJsonDocument::fromJson(file.read(MaxManifestBytes + 1), &jsonError);
    if (file.error() != QFileDevice::NoError || jsonError.error != QJsonParseError::NoError
            || !document.isObject() || document.object().value(QStringLiteral("version")).toInt() != 1
            || !document.object().value(QStringLiteral("packages")).isArray())
        return fail(error, QStringLiteral("The TeX package manifest is invalid."));
    const QJsonArray packages = document.object().value(QStringLiteral("packages")).toArray();
    if (packages.size() > MaxInstalledPackages)
        return fail(error, QStringLiteral("The TeX package manifest is too large."));
    QSet<QString> names;
    QSet<QString> paths;
    for (const QJsonValue &value : packages) {
        const QJsonObject object = value.toObject();
        const QString name = object.value(QStringLiteral("name")).toString();
        const QString path = object.value(QStringLiteral("path")).toString();
        const QFileInfo transaction(QDir(m_directory).filePath(path.section(QLatin1Char('/'), 0, 0)));
        const QFileInfo tree(QDir(m_directory).filePath(path));
        if (!value.isObject() || !validPackageName(name) || !validRelativePath(path)
                || names.contains(name) || paths.contains(path)
                || !transaction.isDir() || transaction.isSymLink()
                || !tree.isDir() || tree.isSymLink()
                || !accountTree(tree.absoluteFilePath(), &m_expandedBytes))
            return fail(error, QStringLiteral("The TeX package manifest contains an invalid entry."));
        names.insert(name);
        paths.insert(path);
        m_installed.append({name, path});
    }
    m_loaded = true;
    return true;
}

QSet<QString> TexStore::installed() const
{
    QSet<QString> names;
    for (const Installed &entry : m_installed)
        names.insert(entry.name);
    return names;
}

QString TexStore::texmfHome(const QString &fontTree) const
{
    QStringList paths;
    if (!fontTree.isEmpty())
        paths.append(fontTree);
    for (const Installed &entry : m_installed)
        paths.append(QDir(m_directory).filePath(entry.relativePath));
    if (paths.isEmpty())
        return QString();
    return QLatin1Char('{') + paths.join(QLatin1Char(',')) + QLatin1Char('}');
}

bool TexStore::begin(QString *error)
{
    if (!m_loaded || !m_pending.isEmpty() || m_transaction)
        return fail(error, QStringLiteral("Could not start a TeX package transaction."));
    m_transaction.reset(new QTemporaryDir(QDir(m_directory).filePath(QStringLiteral(".incoming-XXXXXX"))));
    if (!m_transaction->isValid()) {
        m_transaction.reset();
        return fail(error, QStringLiteral("Could not start a TeX package transaction."));
    }
    return true;
}

bool TexStore::add(const TexCatalog::Package &package, const QByteArray &archive, QString *error)
{
    if (!m_loaded || !m_transaction || !m_transaction->isValid() || !validPackageName(package.name)
            || installed().contains(package.name)
            || archive.size() > MaxTransactionArchives - m_archiveBytes
            || m_installed.size() + m_pending.size() >= MaxInstalledPackages)
        return fail(error, QStringLiteral("The TeX package cannot be added."));
    for (const Installed &entry : m_pending) {
        if (entry.name == package.name)
            return fail(error, QStringLiteral("The TeX package was requested twice."));
    }
    const QString leaf = QString::fromLatin1(
        QCryptographicHash::hash(package.name.toUtf8(), QCryptographicHash::Sha256).toHex());
    const QString destination = QDir(m_transaction->path()).filePath(leaf);
    if (!QDir().mkdir(destination))
        return fail(error, QStringLiteral("Could not create a TeX package staging directory."));
    if (!TexArchive::extract(archive, package, destination, error))
        return false;
    if (!accountTree(destination, &m_expandedBytes))
        return fail(error, QStringLiteral("The TeX package storage limit was exceeded."));
    m_archiveBytes += archive.size();
    m_pending.append({package.name, leaf});
    return true;
}

bool TexStore::commit(QString *error)
{
    if (!m_loaded || m_pending.isEmpty() || !m_transaction || !m_transaction->isValid())
        return fail(error, QStringLiteral("The TeX package transaction is empty."));
    const QString transactionName = QStringLiteral("tx-") + QFileInfo(m_transaction->path()).fileName().right(6);
    const QString destination = QDir(m_directory).filePath(transactionName);
    if (QFileInfo::exists(destination) || !QDir().rename(m_transaction->path(), destination))
        return fail(error, QStringLiteral("Could not save the TeX package transaction."));
    m_transaction->setAutoRemove(false);
    QJsonArray packages;
    for (const Installed &entry : m_installed)
        packages.append(QJsonObject{{QStringLiteral("name"), entry.name}, {QStringLiteral("path"), entry.relativePath}});
    for (const Installed &entry : m_pending)
        packages.append(QJsonObject{{QStringLiteral("name"), entry.name},
                                    {QStringLiteral("path"), transactionName + QLatin1Char('/') + entry.relativePath}});
    const QByteArray json = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                     {QStringLiteral("packages"), packages}})
                                .toJson(QJsonDocument::Compact);
    QSaveFile file(QDir(m_directory).filePath(QStringLiteral("installed.json")));
    file.setDirectWriteFallback(false);
    if (json.size() > MaxManifestBytes || !file.open(QIODevice::WriteOnly)
            || file.write(json) != json.size() || !file.commit()) {
        file.cancelWriting();
        if (!QDir(destination).removeRecursively())
            return fail(error, QStringLiteral("Could not update the TeX package manifest or remove the staged packages."));
        return fail(error, QStringLiteral("Could not update the TeX package manifest."));
    }
    for (const Installed &entry : m_pending)
        m_installed.append({entry.name, transactionName + QLatin1Char('/') + entry.relativePath});
    m_pending.clear();
    m_transaction.reset();
    m_archiveBytes = 0;
    return true;
}
