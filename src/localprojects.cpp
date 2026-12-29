#include "localprojects.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>
#include <QUuid>
#include <QSet>
#include <QVector>
#include <QtEndian>
#include <zlib.h>

namespace {
const QString sourceFile = QStringLiteral(".abedul-source.json");
const qint64 maxFileSize = 64 * 1024 * 1024;
const qint64 maxArchiveSize = 256 * 1024 * 1024;
const int maxEntries = 10000;

bool validLocalName(const QString &name)
{
    return !name.isEmpty() && name != QStringLiteral(".") && name != QStringLiteral("..")
            && name.size() <= 255 && !name.contains(QLatin1Char('/'))
            && !name.contains(QLatin1Char('\\')) && !name.contains(QLatin1Char(':'))
            && !name.contains(QChar::Null) && !name.contains(QLatin1Char('\n'))
            && !name.contains(QLatin1Char('\r'));
}

bool validLocalProjectName(const QString &name)
{
    return !name.isEmpty() && !name.startsWith(QLatin1Char('.'))
            && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
            && !name.contains(QChar::Null);
}

QString localTreeError(const QString &path)
{
    QDirIterator iterator(path, QDir::AllEntries | QDir::Hidden | QDir::System
                          | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    int entries = 0;
    while (iterator.hasNext()) {
        iterator.next();
        const QFileInfo entry = iterator.fileInfo();
        if (++entries > maxEntries)
            return QCoreApplication::translate("LocalProjects", "The local project contains too many files.");
        if (entry.isSymLink())
            return QCoreApplication::translate("LocalProjects", "The local project contains a symbolic link.");
        if (!entry.isDir() && !entry.isFile())
            return QCoreApplication::translate("LocalProjects", "The local project contains an unsupported file.");
    }
    return QString();
}

QString decodeUtf8PreservingBom(const QByteArray &bytes)
{
    QString text = QString::fromUtf8(bytes);
    if (bytes.startsWith("\xef\xbb\xbf"))
        text.prepend(QChar(0xfeff));
    return text;
}

bool readExternalText(const QString &path, QByteArray *bytes, QString *error)
{
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) {
        *error = QCoreApplication::translate("LocalProjects", "Could not read the selected file: %1")
                .arg(input.errorString());
        return false;
    }
    *bytes = input.read(8 * 1024 * 1024 + 1);
    const QString text = decodeUtf8PreservingBom(*bytes);
    if (input.error() != QFileDevice::NoError || bytes->size() > 8 * 1024 * 1024
            || bytes->contains('\0') || text.toUtf8() != *bytes
            || text.contains(QChar(0x2028)) || text.contains(QChar(0x2029))) {
        *error = QCoreApplication::translate("LocalProjects",
                    "The selected file is too large or contains unsupported text.");
        return false;
    }
    return true;
}

bool addLocalTree(const QString &rootPath, const QString &relativeDirectory, const QString &snapshotRoot,
                  QVariantList *entries, QCryptographicHash *hash, qint64 *totalSize,
                  int *entryCount, QString *error, QMap<QString, QByteArray> *compileFiles)
{
    const QString absoluteDirectory = relativeDirectory.isEmpty()
            ? rootPath : QDir(rootPath).filePath(relativeDirectory);
    const QFileInfo directoryInfo(absoluteDirectory);
    if (directoryInfo.isSymLink() || !directoryInfo.isDir() || !directoryInfo.isReadable()) {
        *error = QCoreApplication::translate("LocalProjects", "The local project changed or became inaccessible.");
        return false;
    }

    const QFileInfoList children = QDir(absoluteDirectory).entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                QDir::Name);
    for (const QFileInfo &child : children) {
        if (relativeDirectory.isEmpty() && child.fileName() == sourceFile)
            continue;
        const QString name = child.fileName();
        if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
                || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
                || name.contains(QLatin1Char(':')) || name.contains(QChar::Null)) {
            *error = QCoreApplication::translate("LocalProjects", "The local project contains an unsupported file name.");
            return false;
        }
        const QString path = relativeDirectory.isEmpty() ? name
                : relativeDirectory + QLatin1Char('/') + name;
        if (child.isSymLink()) {
            *error = QCoreApplication::translate("LocalProjects", "The local project contains a symbolic link.");
            return false;
        }
        if (++(*entryCount) > maxEntries) {
            *error = QCoreApplication::translate("LocalProjects", "The local project contains too many files.");
            return false;
        }

        const QByteArray pathBytes = path.toUtf8();
        hash->addData(QByteArray::number(pathBytes.size()) + ':' + pathBytes);
        if (child.isDir()) {
            hash->addData("D", 1);
            if (entries) {
                entries->append(QVariantMap{{QStringLiteral("path"), path},
                                            {QStringLiteral("type"), QStringLiteral("folder")}});
            }
            if (!addLocalTree(rootPath, path, snapshotRoot, entries, hash, totalSize, entryCount, error,
                              compileFiles))
                return false;
            continue;
        }
        if (!child.isFile() || child.size() < 0 || child.size() > maxFileSize) {
            *error = QCoreApplication::translate("LocalProjects", "The local project contains an unsupported or oversized file.");
            return false;
        }
        hash->addData("F", 1);
        hash->addData(QByteArray::number(child.size()) + ':');
        *totalSize += child.size();
        if (compileFiles && (compileFiles->size() >= 512 || *totalSize > 8 * 1024 * 1024)) {
            *error = QCoreApplication::translate("LocalProjects", "The project exceeds the compilation snapshot limit.");
            return false;
        }
        if (*totalSize > maxArchiveSize) {
            *error = QCoreApplication::translate("LocalProjects", "The local project is too large to upload.");
            return false;
        }

        QFile input(child.absoluteFilePath());
        if (!input.open(QIODevice::ReadOnly)) {
            *error = QCoreApplication::translate("LocalProjects", "Could not read a local project file: %1")
                    .arg(input.errorString());
            return false;
        }
        QScopedPointer<QSaveFile> output;
        if (!snapshotRoot.isEmpty()) {
            const QString outputPath = QDir(snapshotRoot).filePath(path);
            if (!QDir().mkpath(QFileInfo(outputPath).absolutePath())) {
                *error = QCoreApplication::translate("LocalProjects", "Could not prepare the upload snapshot.");
                return false;
            }
            output.reset(new QSaveFile(outputPath));
            if (!output->open(QIODevice::WriteOnly)) {
                *error = QCoreApplication::translate("LocalProjects", "Could not write the upload snapshot: %1")
                        .arg(output->errorString());
                return false;
            }
        }
        qint64 copied = 0;
        QByteArray contents;
        if (compileFiles)
            contents.reserve(int(child.size()));
        while (!input.atEnd()) {
            const QByteArray data = input.read(64 * 1024);
            if (input.error() != QFileDevice::NoError) {
                *error = QCoreApplication::translate("LocalProjects", "Could not read a local project file: %1")
                        .arg(input.errorString());
                return false;
            }
            if (data.isEmpty())
                break;
            copied += data.size();
            if (copied > maxFileSize || *totalSize - child.size() + copied > maxArchiveSize
                    || (compileFiles && *totalSize - child.size() + copied > 8 * 1024 * 1024)) {
                *error = QCoreApplication::translate("LocalProjects", "The local project changed or is too large to upload.");
                return false;
            }
            hash->addData(data);
            if (compileFiles)
                contents.append(data);
            if (output && output->write(data) != data.size()) {
                *error = QCoreApplication::translate("LocalProjects", "Could not write the upload snapshot: %1")
                        .arg(output->errorString());
                return false;
            }
        }
        if (copied != child.size() || input.error() != QFileDevice::NoError) {
            *error = QCoreApplication::translate("LocalProjects", "The local project changed while it was being read.");
            return false;
        }
        if (output && !output->commit()) {
            *error = QCoreApplication::translate("LocalProjects", "Could not write the upload snapshot: %1")
                    .arg(output->errorString());
            return false;
        }
        if (compileFiles)
            compileFiles->insert(path, contents);
        if (entries) {
            entries->append(QVariantMap{{QStringLiteral("path"), path},
                                        {QStringLiteral("type"), QStringLiteral("file")},
                                        {QStringLiteral("localPath"), snapshotRoot.isEmpty()
                                             ? QString() : QDir(snapshotRoot).filePath(path)}});
        }
    }
    return true;
}

QString localTreeFingerprint(const QString &path, QVariantList *entries, const QString &snapshotRoot,
                             QString *error, QMap<QString, QByteArray> *compileFiles = nullptr)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 totalSize = 0;
    int entryCount = 0;
    if (!addLocalTree(path, QString(), snapshotRoot, entries, &hash, &totalSize, &entryCount,
                      error, compileFiles))
        return QString();
    return QString::fromLatin1(hash.result().toHex());
}

struct ZipEntry
{
    QString path;
    bool isDir = false;
    bool isSymLink = false;
    bool isFile = false;
    quint16 method = 0;
    quint32 crc = 0;
    quint32 compressedSize = 0;
    quint32 size = 0;
    qint64 dataOffset = 0;
};

bool readZipDirectory(QFile &file, QVector<ZipEntry> *entries)
{
    entries->clear();
    if (file.size() < 22)
        return false;
    const qint64 tailSize = qMin(file.size(), qint64(65557));
    if (!file.seek(file.size() - tailSize))
        return false;
    const QByteArray tail = file.read(tailSize);
    if (tail.size() != tailSize)
        return false;
    for (int i = tail.size() - 22; i >= 0; --i) {
        if (tail.mid(i, 4) != QByteArray("PK\005\006", 4))
            continue;
        const uchar *record = reinterpret_cast<const uchar *>(tail.constData() + i);
        const quint16 comment = qFromLittleEndian<quint16>(record + 20);
        if (i + 22 + comment != tail.size())
            continue;
        const quint16 disk = qFromLittleEndian<quint16>(record + 4);
        const quint16 directoryDisk = qFromLittleEndian<quint16>(record + 6);
        const quint16 diskEntries = qFromLittleEndian<quint16>(record + 8);
        const quint16 totalEntries = qFromLittleEndian<quint16>(record + 10);
        const quint32 directorySize = qFromLittleEndian<quint32>(record + 12);
        const quint32 directoryOffset = qFromLittleEndian<quint32>(record + 16);
        const qint64 recordOffset = file.size() - tailSize + i;
        if (disk || directoryDisk || diskEntries != totalEntries || totalEntries == 0xffff
                || directorySize == 0xffffffff || directoryOffset == 0xffffffff
                || quint64(directoryOffset) + directorySize != quint64(recordOffset))
            return false;
        if (totalEntries > maxEntries || !file.seek(directoryOffset))
            return false;

        const qint64 directoryEnd = qint64(directoryOffset) + directorySize;
        entries->reserve(totalEntries);
        for (quint16 index = 0; index < totalEntries; ++index) {
            if (file.pos() > directoryEnd - 46)
                return false;
            const QByteArray header = file.read(46);
            if (header.size() != 46)
                return false;
            const uchar *central = reinterpret_cast<const uchar *>(header.constData());
            if (qFromLittleEndian<quint32>(central) != 0x02014b50)
                return false;

            const quint16 madeBy = qFromLittleEndian<quint16>(central + 4);
            const quint16 flags = qFromLittleEndian<quint16>(central + 8);
            const quint16 method = qFromLittleEndian<quint16>(central + 10);
            const quint32 crc = qFromLittleEndian<quint32>(central + 16);
            const quint32 compressedSize = qFromLittleEndian<quint32>(central + 20);
            const quint32 size = qFromLittleEndian<quint32>(central + 24);
            const quint16 nameLength = qFromLittleEndian<quint16>(central + 28);
            const quint16 extraLength = qFromLittleEndian<quint16>(central + 30);
            const quint16 commentLength = qFromLittleEndian<quint16>(central + 32);
            const quint16 startDisk = qFromLittleEndian<quint16>(central + 34);
            const quint32 externalAttributes = qFromLittleEndian<quint32>(central + 38);
            const quint32 localHeaderOffset = qFromLittleEndian<quint32>(central + 42);
            const qint64 recordEnd = file.pos() + nameLength + extraLength + commentLength;
            if (recordEnd > directoryEnd || !nameLength || startDisk
                    || compressedSize == 0xffffffff || size == 0xffffffff
                    || localHeaderOffset == 0xffffffff || (flags & ~quint16(0x080e))
                    || (method != 0 && method != 8) || (method == 0 && (flags & 0x0006)))
                return false;

            const QByteArray encodedPath = file.read(nameLength);
            if (encodedPath.size() != nameLength)
                return false;
            const QString path = QString::fromUtf8(encodedPath.constData(), encodedPath.size());
            if (path.toUtf8() != encodedPath)
                return false;

            const quint8 hostSystem = quint8(madeBy >> 8);
            const quint16 unixType = quint16(externalAttributes >> 16) & 0170000;
            const bool isSymLink = hostSystem == 3 && unixType == 0120000;
            const bool isDirectory = path.endsWith(QLatin1Char('/'))
                    || (hostSystem == 3 && unixType == 0040000);
            const bool isFile = !isSymLink && !isDirectory
                    && (hostSystem != 3 || !unixType || unixType == 0100000);
            if ((hostSystem == 3 && unixType && unixType != 0100000
                 && unixType != 0040000 && unixType != 0120000)
                    || (unixType == 0100000 && path.endsWith(QLatin1Char('/')))
                    || (!isSymLink && !isDirectory && !isFile)
                    || (isDirectory && (size || compressedSize || crc))
                    || (isFile && size > maxFileSize))
                return false;

            if (!file.seek(localHeaderOffset))
                return false;
            const QByteArray localHeader = file.read(30);
            if (localHeader.size() != 30)
                return false;
            const uchar *local = reinterpret_cast<const uchar *>(localHeader.constData());
            const quint16 localFlags = qFromLittleEndian<quint16>(local + 6);
            const quint16 localMethod = qFromLittleEndian<quint16>(local + 8);
            const quint32 localCrc = qFromLittleEndian<quint32>(local + 14);
            const quint32 localCompressedSize = qFromLittleEndian<quint32>(local + 18);
            const quint32 localSize = qFromLittleEndian<quint32>(local + 22);
            const quint16 localNameLength = qFromLittleEndian<quint16>(local + 26);
            const quint16 localExtraLength = qFromLittleEndian<quint16>(local + 28);
            if (qFromLittleEndian<quint32>(local) != 0x04034b50
                    || localFlags != flags || localMethod != method
                    || localNameLength != nameLength
                    || (file.pos() + localNameLength + localExtraLength > directoryOffset))
                return false;
            const QByteArray localPath = file.read(localNameLength);
            if (localPath != encodedPath)
                return false;
            const qint64 dataOffset = file.pos() + localExtraLength;
            if (dataOffset > directoryOffset
                    || compressedSize > quint64(directoryOffset - dataOffset))
                return false;
            if (flags & 0x0008) {
                if ((localCrc && localCrc != crc)
                        || (localCompressedSize && localCompressedSize != compressedSize)
                        || (localSize && localSize != size))
                    return false;
            } else if (localCrc != crc || localCompressedSize != compressedSize
                       || localSize != size) {
                return false;
            }

            ZipEntry entry;
            entry.path = path;
            entry.isDir = isDirectory;
            entry.isSymLink = isSymLink;
            entry.isFile = isFile;
            entry.method = method;
            entry.crc = crc;
            entry.compressedSize = compressedSize;
            entry.size = size;
            entry.dataOffset = dataOffset;
            entries->append(entry);
            if (!file.seek(recordEnd))
                return false;
        }
        return file.pos() == directoryEnd;
    }
    return false;
}

bool readZipEntryData(QFile &file, const ZipEntry &entry, QByteArray *data)
{
    if (entry.isDir || entry.size > maxFileSize || !file.seek(entry.dataOffset))
        return false;
    data->clear();
    data->reserve(int(entry.size));

    if (entry.method == 0) {
        if (entry.compressedSize != entry.size)
            return false;
        quint32 remaining = entry.compressedSize;
        char buffer[64 * 1024];
        while (remaining) {
            const qint64 amount = qMin<qint64>(remaining, sizeof(buffer));
            const qint64 count = file.read(buffer, amount);
            if (count != amount)
                return false;
            data->append(buffer, int(count));
            remaining -= quint32(count);
        }
    } else if (entry.method == 8) {
        z_stream stream = {};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            return false;
        char input[64 * 1024];
        char output[64 * 1024];
        quint32 remaining = entry.compressedSize;
        int status = Z_OK;
        bool valid = true;
        while (status != Z_STREAM_END) {
            if (!stream.avail_in && remaining) {
                const qint64 amount = qMin<qint64>(remaining, sizeof(input));
                const qint64 count = file.read(input, amount);
                if (count != amount) {
                    valid = false;
                    break;
                }
                stream.next_in = reinterpret_cast<Bytef *>(input);
                stream.avail_in = uInt(count);
                remaining -= quint32(count);
            }
            if (!stream.avail_in && !remaining) {
                valid = false;
                break;
            }
            stream.next_out = reinterpret_cast<Bytef *>(output);
            stream.avail_out = sizeof(output);
            status = inflate(&stream, Z_NO_FLUSH);
            if (status != Z_OK && status != Z_STREAM_END) {
                valid = false;
                break;
            }
            const int produced = int(sizeof(output) - stream.avail_out);
            if (produced > qint64(entry.size) - data->size()) {
                valid = false;
                break;
            }
            data->append(output, produced);
        }
        const bool complete = valid && status == Z_STREAM_END && !remaining
                && !stream.avail_in && data->size() == int(entry.size);
        if (inflateEnd(&stream) != Z_OK || !complete)
            return false;
    } else {
        return false;
    }

    const uLong crc = ::crc32(0L, data->isEmpty() ? Z_NULL
                              : reinterpret_cast<const Bytef *>(data->constData()),
                              uInt(data->size()));
    return data->size() == int(entry.size) && crc == entry.crc;
}
}

LocalProjects::LocalProjects(const QString &manifestPath, const QString &documentsPath, QObject *parent)
    : QObject(parent), m_manifestPath(manifestPath)
{
    const QString documents = documentsPath.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : documentsPath;
    if (!documents.isEmpty())
        m_directory = QDir(documents).filePath(QStringLiteral("Abedul"));
    refresh();
}

bool LocalProjects::pluginInstalled() const { return m_pluginInstalled || m_typstInstalled || m_pythonInstalled; }
bool LocalProjects::tinyTeXInstalled() const { return m_pluginInstalled; }
bool LocalProjects::typstInstalled() const { return m_typstInstalled; }
bool LocalProjects::pythonInstalled() const { return m_pythonInstalled; }
QVariantList LocalProjects::projects() const { return m_projects; }
QString LocalProjects::error() const { return m_error; }

QString LocalProjects::projectType(const QString &name) const
{
    if (!validLocalProjectName(name))
        return QString();
    const QFileInfo project(QDir(m_directory).filePath(name));
    if (project.isSymLink() || !project.isDir())
        return QString();
    QFile marker(QDir(project.absoluteFilePath()).filePath(sourceFile));
    if (!marker.exists())
        return QStringLiteral("tex");
    const QFileInfo info(marker);
    if (info.isSymLink() || !info.isFile() || !marker.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray data = marker.read(8193);
    if (data.size() > 8192 || marker.error() != QFileDevice::NoError)
        return QString();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return QString();
    const QJsonObject json = document.object();
    if (!json.contains(QStringLiteral("type")))
        return QStringLiteral("tex");
    const QString type = json.value(QStringLiteral("type")).toString();
    return type == QStringLiteral("tex") || type == QStringLiteral("typst") ? type : QString();
}

QString LocalProjects::projectDraftId(const QString &name) const
{
    if (projectType(name).isEmpty())
        return QString();
    QFile marker(QDir(QDir(m_directory).filePath(name)).filePath(sourceFile));
    if (!marker.exists())
        return name;
    if (!marker.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray data = marker.read(8193);
    if (marker.error() != QFileDevice::NoError || data.size() > 8192)
        return QString();
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return QString();
    const QJsonValue value = document.object().value(QStringLiteral("instanceId"));
    if (value.isUndefined())
        return name;
    const QString id = value.toString();
    const QUuid uuid(id);
    if (!value.isString() || uuid.isNull() || uuid.toString() != id)
        return QString();
    return name + QLatin1Char('/') + id;
}

bool LocalProjects::fail(const QString &error)
{
    if (m_error == error)
        return false;
    m_error = error;
    emit changed();
    return false;
}

void LocalProjects::refresh()
{
    QFile manifest(m_manifestPath);
    m_pluginInstalled = false;
    if (manifest.open(QIODevice::ReadOnly)) {
        const QJsonObject data = QJsonDocument::fromJson(manifest.readAll()).object();
        m_pluginInstalled = data.value(QStringLiteral("id")).toString() == QStringLiteral("ru.abedul.tinytex")
                && data.value(QStringLiteral("protocol")).toInt() == 1;
    }
    m_typstInstalled = false;
    m_pythonInstalled = false;
    if (!m_manifestPath.isEmpty()) {
        QFile typstManifest(QDir(QFileInfo(m_manifestPath).absolutePath())
                            .filePath(QStringLiteral("../typst/manifest.json")));
        if (typstManifest.open(QIODevice::ReadOnly)) {
            const QJsonObject data = QJsonDocument::fromJson(typstManifest.readAll()).object();
            m_typstInstalled = data.value(QStringLiteral("id")).toString() == QStringLiteral("ru.abedul.typst")
                    && data.value(QStringLiteral("protocol")).isDouble()
                    && data.value(QStringLiteral("protocol")).toDouble() == 1;
        }
        QFile pythonManifest(QDir(QFileInfo(m_manifestPath).absolutePath())
                             .filePath(QStringLiteral("../python/manifest.json")));
        if (pythonManifest.open(QIODevice::ReadOnly)) {
            const QJsonObject data = QJsonDocument::fromJson(pythonManifest.readAll()).object();
            m_pythonInstalled = data.value(QStringLiteral("id")).toString() == QStringLiteral("ru.abedul.python")
                    && data.value(QStringLiteral("protocol")).isDouble()
                    && data.value(QStringLiteral("protocol")).toDouble() == 1;
        }
    }

    m_projects.clear();
    m_error.clear();
    if (m_directory.isEmpty()) {
        m_error = tr("Could not locate the Documents folder.");
    } else {
        const QFileInfo root(m_directory);
        if (root.isSymLink() || (root.exists() && (!root.isDir() || !root.isReadable()))) {
            m_error = tr("Could not access the local projects folder.");
        } else if (root.exists()) {
            const QFileInfoList entries = QDir(m_directory).entryInfoList(
                        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
            for (const QFileInfo &entry : entries)
                m_projects.append(QVariantMap{{QStringLiteral("name"), entry.fileName()},
                                              {QStringLiteral("type"), projectType(entry.fileName())}});
        }
    }
    emit changed();
}

bool LocalProjects::prepareDirectory()
{
    if (m_directory.isEmpty())
        return fail(tr("Could not locate the Documents folder."));
    const QFileInfo root(m_directory);
    if (root.isSymLink() || (root.exists() && !root.isDir()) || !QDir().mkpath(m_directory))
        return fail(tr("Could not access the local projects folder."));
    return true;
}

bool LocalProjects::createProject(const QString &name)
{
    return createTypedProject(name, QStringLiteral("tex"));
}

bool LocalProjects::deleteProject(const QString &name)
{
    m_error.clear();
    QString path;
    if (!localDirectoryPath(name, QString(), &path))
        return false;
    const QString error = localTreeError(path);
    if (!error.isEmpty())
        return fail(error);
    if (!QDir(path).removeRecursively())
        return fail(tr("Could not delete the local project folder."));
    emit projectDeleted(name);
    refresh();
    return true;
}

QString LocalProjects::linkedServerProjectId(const QString &name, const QString &server,
                                             const QString &userId) const
{
    if (!validLocalProjectName(name) || server.isEmpty() || userId.isEmpty())
        return QString();
    const QFileInfo root(m_directory);
    const QFileInfo project(QDir(m_directory).filePath(name));
    if (root.isSymLink() || !root.isDir() || project.isSymLink() || !project.isDir())
        return QString();
    const QString marker = QDir(project.absoluteFilePath()).filePath(sourceFile);
    const QFileInfo info(marker);
    if (info.isSymLink() || !info.isFile())
        return QString();
    QFile file(marker);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray data = file.read(8193);
    if (file.error() != QFileDevice::NoError || data.size() > 8192)
        return QString();
    const QJsonObject identity = QJsonDocument::fromJson(data).object();
    if (identity.value(QStringLiteral("server")).toString() != server
            || identity.value(QStringLiteral("userId")).toString() != userId)
        return QString();
    return identity.value(QStringLiteral("projectId")).toString();
}

QVariantMap LocalProjects::externalDocumentInfo(const QString &source)
{
    refresh();
    QString path;
    if (QDir::isAbsolutePath(source)) {
        path = source;
    } else {
        const QUrl url(source, QUrl::StrictMode);
        if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty()
                || url.hasQuery() || url.hasFragment()) {
            fail(tr("The selected file URL is invalid."));
            return {};
        }
        path = url.toLocalFile();
    }
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (suffix != QStringLiteral("tex") && suffix != QStringLiteral("typ")
            && suffix != QStringLiteral("py")) {
        fail(tr("The selected file type is not supported."));
        return {};
    }
    if (!validLocalName(info.fileName()) || info.fileName() == sourceFile
            || info.isSymLink() || !info.isFile() || !info.isReadable()) {
        fail(tr("The selected file is unavailable or has an unsupported name."));
        return {};
    }
    QByteArray bytes;
    QString error;
    if (!readExternalText(path, &bytes, &error)) {
        fail(error);
        return {};
    }
    QVariantMap document = {
        {QStringLiteral("url"), QUrl::fromLocalFile(info.absoluteFilePath()).toString()},
        {QStringLiteral("name"), info.fileName()},
        {QStringLiteral("extension"), suffix},
        {QStringLiteral("baseName"), info.completeBaseName()}
    };
    if (suffix == QStringLiteral("py"))
        document.insert(QStringLiteral("text"), decodeUtf8PreservingBom(bytes));
    return document;
}

QVariantMap LocalProjects::importExternalDocument(const QString &source)
{
    const QVariantMap document = externalDocumentInfo(source);
    if (document.isEmpty())
        return {};
    const QString suffix = document.value(QStringLiteral("extension")).toString();
    const bool typst = suffix == QStringLiteral("typ");
    const bool python = suffix == QStringLiteral("py");
    if ((typst && !m_typstInstalled) || (python && !m_pythonInstalled)
            || (!typst && !python && !m_pluginInstalled)) {
        fail(tr("The required plugin is not installed."));
        return {};
    }
    const QFileInfo info(QUrl(document.value(QStringLiteral("url")).toString()).toLocalFile());
    QByteArray bytes;
    QString error;
    if (!readExternalText(info.absoluteFilePath(), &bytes, &error)) {
        fail(error);
        return {};
    }
    if (!prepareDirectory())
        return {};
    QString base = info.completeBaseName().trimmed().left(130);
    if (!validLocalProjectName(base) || base == QStringLiteral(".") || base == QStringLiteral("..")
            || base.contains(QLatin1Char('\n')) || base.contains(QLatin1Char('\r')))
        base = QStringLiteral("Project");
    QDir root(m_directory);
    QString name;
    for (int i = 1; i <= 10000; ++i) {
        const QString candidate = i == 1 ? base : base + QStringLiteral(" (%1)").arg(i);
        if (root.mkdir(candidate)) {
            name = candidate;
            break;
        }
        if (!QFileInfo::exists(root.filePath(candidate))) {
            fail(tr("Could not create the project folder."));
            return {};
        }
    }
    if (name.isEmpty()) {
        fail(tr("Could not find an available project name."));
        return {};
    }
    const QDir project(root.filePath(name));
    QString openFile = info.fileName();
    QString outputFile = info.fileName();
    QByteArray outputContents = bytes;
    QString secondaryFile;
    QByteArray secondaryContents;
    int initialCursorPosition = -1;
    if (python) {
        const QString originalCode = decodeUtf8PreservingBom(bytes);
        QString code = originalCode;
        if (code.startsWith(QChar(0xfeff)))
            code.remove(0, 1);
        code.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        code.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        const bool needsSeparateFile = code.contains(QStringLiteral("\\end{lstlisting}"));
        const QString documentPrefix = QStringLiteral(
            "\\documentclass{article}\n"
            "\\usepackage{listings}\n"
            "\\begin{document}\n");
        const QString documentSuffix = QStringLiteral("\n\\end{document}\n");
        const QString listingPrefix = QStringLiteral("\\begin{lstlisting}[language=Python]\n");
        outputFile = QStringLiteral("main.tex");
        if (needsSeparateFile) {
            openFile = QStringLiteral("main.py");
            initialCursorPosition = 0;
            secondaryFile = openFile;
            secondaryContents = bytes;
            outputContents = (documentPrefix
                              + QStringLiteral("\\lstinputlisting[language=Python]{main.py}\n")
                              + documentSuffix).toUtf8();
        } else {
            openFile = outputFile;
            initialCursorPosition = documentPrefix.size() + listingPrefix.size();
            if (!code.endsWith(QLatin1Char('\n')))
                code.append(QLatin1Char('\n'));
            outputContents = (documentPrefix
                              + listingPrefix
                              + code + QStringLiteral("\\end{lstlisting}\n")
                              + documentSuffix).toUtf8();
        }
    }
    if (outputContents.size() + secondaryContents.size() > 8 * 1024 * 1024) {
        if (!root.rmdir(name))
            fail(tr("Could not import the file: %1. The project folder could not be removed.")
                 .arg(tr("The selected file is too large or contains unsupported text.")));
        else
            fail(tr("The selected file is too large or contains unsupported text."));
        return {};
    }
    QStringList createdFiles;
    auto removeProject = [&]() {
        bool removed = true;
        for (const QString &file : createdFiles) {
            const QString path = project.filePath(file);
            if (QFileInfo::exists(path) && !QFile::remove(path))
                removed = false;
        }
        return root.rmdir(name) && removed;
    };
    auto writeProjectFile = [&project](const QString &fileName, const QByteArray &contents,
                                       QString *writeError) {
        QSaveFile output(project.filePath(fileName));
        if (!output.open(QIODevice::WriteOnly) || output.write(contents) != contents.size()
                || !output.commit()) {
            *writeError = output.errorString();
            output.cancelWriting();
            return false;
        }
        return true;
    };
    QString writeError;
    if (!secondaryFile.isEmpty()) {
        if (!writeProjectFile(secondaryFile, secondaryContents, &writeError)) {
            if (!removeProject())
                fail(tr("Could not import the file: %1. The project folder could not be removed.").arg(writeError));
            else
                fail(tr("Could not import the file: %1").arg(writeError));
            return {};
        }
        createdFiles.append(secondaryFile);
    }
    if (!writeProjectFile(outputFile, outputContents, &writeError)) {
        if (!removeProject())
            fail(tr("Could not import the file: %1. The project folder could not be removed.").arg(writeError));
        else
            fail(tr("Could not import the file: %1").arg(writeError));
        return {};
    }
    createdFiles.append(outputFile);
    {
        QSaveFile marker(project.filePath(sourceFile));
        QJsonObject metadata{{QStringLiteral("instanceId"), QUuid::createUuid().toString()}};
        if (typst)
            metadata.insert(QStringLiteral("type"), QStringLiteral("typst"));
        const QByteArray data = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
        if (!marker.open(QIODevice::WriteOnly) || marker.write(data) != data.size() || !marker.commit()) {
            const QString detail = marker.errorString();
            marker.cancelWriting();
            if (!removeProject())
                fail(tr("Could not import the file: %1. The project folder could not be removed.").arg(detail));
            else
                fail(tr("Could not import the file: %1").arg(detail));
            return {};
        }
    }
    refresh();
    QVariantMap result{{QStringLiteral("project"), name}, {QStringLiteral("file"), openFile}};
    if (initialCursorPosition >= 0)
        result.insert(QStringLiteral("cursorPosition"), initialCursorPosition);
    return result;
}

bool LocalProjects::createTypedProject(const QString &name, const QString &type)
{
    if (type != QStringLiteral("tex") && type != QStringLiteral("typst"))
        return fail(tr("The local project type is invalid."));
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral(".") || trimmed == QStringLiteral("..")
            || trimmed.startsWith(QLatin1Char('.')) || trimmed.size() > 150
            || trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))
            || trimmed.contains(QChar::Null) || trimmed.contains(QLatin1Char('\n'))
            || trimmed.contains(QLatin1Char('\r')))
        return fail(tr("Enter a valid project name."));
    if (!prepareDirectory())
        return false;
    QDir root(m_directory);
    if (!root.mkdir(trimmed))
        return fail(tr("Could not create the project. A folder with this name may already exist."));
    const QString path = root.filePath(trimmed);
    const bool typst = type == QStringLiteral("typst");
    QSaveFile file(QDir(path).filePath(typst ? QStringLiteral("main.typ") : QStringLiteral("main.tex")));
    const QByteArray contents = typst ? QByteArray("= Untitled\n\n")
            : QByteArray("\\documentclass{article}\n\n\\begin{document}\n\n\\end{document}\n");
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
        const QString detail = file.errorString();
        file.cancelWriting();
        if (!root.rmdir(trimmed))
            return fail(tr("Could not create the project: %1. The empty project folder could not be removed.").arg(detail));
        return fail(tr("Could not create the project: %1").arg(detail));
    }
    {
        QSaveFile marker(QDir(path).filePath(sourceFile));
        QJsonObject metadata{{QStringLiteral("instanceId"), QUuid::createUuid().toString()}};
        if (typst)
            metadata.insert(QStringLiteral("type"), QStringLiteral("typst"));
        const QByteArray markerData = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
        if (!marker.open(QIODevice::WriteOnly) || marker.write(markerData) != markerData.size()
                || !marker.commit()) {
            const QString detail = marker.errorString();
            marker.cancelWriting();
            if (!QFile::remove(file.fileName()) || !root.rmdir(trimmed))
                return fail(tr("Could not create the project: %1. The project folder could not be removed.").arg(detail));
            return fail(tr("Could not create the project: %1").arg(detail));
        }
    }
    refresh();
    return true;
}

bool LocalProjects::findServerCopy(const QString &server, const QString &userId,
                                   const QString &projectId, QString *path)
{
    path->clear();
    if (server.isEmpty() || userId.isEmpty() || projectId.isEmpty())
        return fail(tr("The server project identity is incomplete."));
    if (!prepareDirectory())
        return false;
    const QFileInfoList directories = QDir(m_directory).entryInfoList(
                QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo &directory : directories) {
        const QString marker = QDir(directory.absoluteFilePath()).filePath(sourceFile);
        const QFileInfo markerInfo(marker);
        if (!markerInfo.exists() || markerInfo.isSymLink() || !markerInfo.isFile())
            continue;
        QFile file(marker);
        if (!file.open(QIODevice::ReadOnly))
            return fail(tr("Could not read the local project identity: %1").arg(file.errorString()));
        const QByteArray data = file.read(8193);
        if (file.error() != QFileDevice::NoError || data.size() > 8192)
            return fail(tr("Could not read the local project identity."));
        const QJsonObject identity = QJsonDocument::fromJson(data).object();
        if (identity.value(QStringLiteral("server")).toString() != server
                || identity.value(QStringLiteral("userId")).toString() != userId
                || identity.value(QStringLiteral("projectId")).toString() != projectId)
            continue;
        if (!path->isEmpty())
            return fail(tr("More than one local copy is linked to this server project."));
        *path = directory.absoluteFilePath();
    }
    return true;
}

bool LocalProjects::hasServerCopy(const QString &server, const QString &userId, const QString &projectId)
{
    const bool hadError = !m_error.isEmpty();
    m_error.clear();
    QString path;
    const bool ok = findServerCopy(server, userId, projectId, &path);
    if (hadError && m_error.isEmpty())
        emit changed();
    return ok && !path.isEmpty();
}

QString LocalProjects::serverCopyFingerprint(const QString &server, const QString &userId,
                                             const QString &projectId)
{
    m_uploadSnapshot.reset();
    m_error.clear();
    QString path;
    if (!findServerCopy(server, userId, projectId, &path) || path.isEmpty()) {
        emit changed();
        return QString();
    }
    QString error;
    const QString fingerprint = localTreeFingerprint(path, nullptr, QString(), &error);
    if (fingerprint.isEmpty())
        fail(error);
    else
        emit changed();
    return fingerprint;
}

QVariantList LocalProjects::snapshotServerCopy(const QString &server, const QString &userId,
                                               const QString &projectId,
                                               const QString &expectedFingerprint)
{
    m_uploadSnapshot.reset();
    m_error.clear();
    QString path;
    if (!findServerCopy(server, userId, projectId, &path))
        return {};
    if (path.isEmpty()) {
        fail(tr("The local copy no longer exists."));
        return {};
    }
    if (expectedFingerprint.isEmpty()) {
        fail(tr("The local copy could not be verified."));
        return {};
    }

    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty() || !QDir().mkpath(cache)) {
        fail(tr("Could not access the temporary folder."));
        return {};
    }
    m_uploadSnapshot.reset(new QTemporaryDir(QDir(cache).filePath(QStringLiteral(".abedul-upload-XXXXXX"))));
    if (!m_uploadSnapshot->isValid()) {
        fail(tr("Could not create the upload snapshot."));
        return {};
    }

    QVariantList entries;
    QString error;
    const QString snapshotFingerprint = localTreeFingerprint(path, &entries, m_uploadSnapshot->path(), &error);
    if (snapshotFingerprint.isEmpty()) {
        m_uploadSnapshot.reset();
        fail(error);
        return {};
    }
    if (snapshotFingerprint != expectedFingerprint) {
        m_uploadSnapshot.reset();
        fail(tr("The local copy changed after confirmation. Review it and try again."));
        return {};
    }
    QString verificationError;
    const QString currentFingerprint = localTreeFingerprint(path, nullptr, QString(), &verificationError);
    if (currentFingerprint.isEmpty() || currentFingerprint != snapshotFingerprint) {
        m_uploadSnapshot.reset();
        fail(currentFingerprint.isEmpty() ? verificationError
             : tr("The local copy changed while preparing the upload. Review it and try again."));
        return {};
    }
    emit changed();
    return entries;
}

void LocalProjects::releaseUploadSnapshot()
{
    m_uploadSnapshot.reset();
}

bool LocalProjects::readCompilationSnapshot(const QString &projectName, QMap<QString, QByteArray> *files)
{
    m_error.clear();
    files->clear();
    if (projectName.isEmpty() || projectName == QStringLiteral(".")
            || projectName == QStringLiteral("..") || projectName.startsWith(QLatin1Char('.'))
            || projectName.contains(QLatin1Char('/')) || projectName.contains(QLatin1Char('\\'))
            || projectName.contains(QChar::Null))
        return fail(tr("The local project name is invalid."));
    if (m_directory.isEmpty())
        return fail(tr("Could not locate the Documents folder."));
    const QFileInfo root(m_directory);
    if (root.isSymLink() || !root.isDir())
        return fail(tr("Could not access the local projects folder."));
    const QFileInfo project(QDir(m_directory).filePath(projectName));
    if (project.isSymLink() || !project.isDir())
        return fail(tr("The local project changed or became inaccessible."));

    QMap<QString, QByteArray> snapshot;
    QString detail;
    const QString fingerprint = localTreeFingerprint(project.absoluteFilePath(), nullptr, QString(),
                                                       &detail, &snapshot);
    if (fingerprint.isEmpty())
        return fail(detail);
    QString verifyError;
    const QString current = localTreeFingerprint(project.absoluteFilePath(), nullptr, QString(), &verifyError);
    if (current.isEmpty() || current != fingerprint)
        return fail(current.isEmpty() ? verifyError
                    : tr("The local project changed while preparing the snapshot. Try again."));
    *files = snapshot;
    emit changed();
    return true;
}

bool LocalProjects::localFilePath(const QString &projectName, const QString &path, QString *absolutePath)
{
    bool isDirectory = false;
    if (!localEntityPath(projectName, path, absolutePath, &isDirectory))
        return false;
    if (isDirectory)
        return fail(tr("The local project file changed or became inaccessible."));
    return true;
}

bool LocalProjects::localDirectoryPath(const QString &projectName, const QString &directory,
                                       QString *absolutePath)
{
    const QStringList parts = directory.isEmpty() ? QStringList()
                                                   : directory.split(QLatin1Char('/'));
    if (!validLocalProjectName(projectName) || directory.contains(QLatin1Char('\\'))
            || directory.contains(QChar::Null) || parts.contains(QString())
            || parts.contains(QStringLiteral(".")) || parts.contains(QStringLiteral(".."))
            || (!parts.isEmpty() && parts.first() == sourceFile))
        return fail(tr("The local project file path is invalid."));

    QFileInfo rootInfo(m_directory);
    if (rootInfo.isSymLink() || !rootInfo.isDir())
        return fail(tr("Could not access the local projects folder."));

    QString current = QDir(m_directory).filePath(projectName);
    QFileInfo info(current);
    if (info.isSymLink() || !info.isDir() || !info.isReadable())
        return fail(tr("The local project changed or became inaccessible."));
    for (const QString &part : parts) {
        if (!validLocalName(part))
            return fail(tr("The local project file path is invalid."));
        current = QDir(current).filePath(part);
        info.setFile(current);
        if (info.isSymLink() || !info.isDir() || !info.isReadable())
            return fail(tr("The local project file changed or became inaccessible."));
    }
    *absolutePath = current;
    return true;
}

bool LocalProjects::localEntityPath(const QString &projectName, const QString &path,
                                   QString *absolutePath, bool *isDirectory)
{
    const QStringList parts = path.split(QLatin1Char('/'));
    if (!validLocalProjectName(projectName) || path.isEmpty()
            || path.contains(QLatin1Char('\\')) || path.contains(QChar::Null)
            || parts.contains(QString()) || parts.contains(QStringLiteral("."))
            || parts.contains(QStringLiteral("..")) || parts.first() == sourceFile)
        return fail(tr("The local project file path is invalid."));
    const QStringList parentParts = parts.mid(0, parts.size() - 1);
    const QString parentDirectory = parentParts.join(QLatin1String("/"));
    QString current;
    if (!localDirectoryPath(projectName, parentDirectory, &current))
        return false;
    const QString name = parts.last();
    if (!validLocalName(name))
        return fail(tr("The local project file path is invalid."));
    current = QDir(current).filePath(name);
    const QFileInfo info(current);
    if (info.isSymLink() || (!info.isFile() && !info.isDir()))
        return fail(tr("The local project file changed or became inaccessible."));
    *absolutePath = current;
    *isDirectory = info.isDir();
    return true;
}

QVariantList LocalProjects::localFiles(const QString &projectName)
{
    m_error.clear();
    const QFileInfo root(m_directory);
    if (projectName.isEmpty() || projectName.startsWith(QLatin1Char('.'))
            || projectName.contains(QLatin1Char('/')) || projectName.contains(QLatin1Char('\\'))
            || projectName.contains(QChar::Null) || root.isSymLink() || !root.isDir()) {
        fail(tr("The local project changed or became inaccessible."));
        return {};
    }
    const QFileInfo project(QDir(m_directory).filePath(projectName));
    if (project.isSymLink() || !project.isDir() || !project.isReadable()) {
        fail(tr("The local project changed or became inaccessible."));
        return {};
    }
    QStringList paths;
    QDirIterator iterator(project.absoluteFilePath(),
                          QDir::Files | QDir::Hidden | QDir::NoSymLinks,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const QString path = QDir(project.absoluteFilePath()).relativeFilePath(iterator.filePath());
        if (path == sourceFile)
            continue;
        if (paths.size() >= maxEntries) {
            fail(tr("The local project contains too many files."));
            return {};
        }
        paths.append(path);
    }
    paths.sort(Qt::CaseInsensitive);
    QVariantList result;
    for (const QString &path : paths)
        result.append(QVariantMap{{QStringLiteral("path"), path}});
    emit changed();
    return result;
}

QVariantList LocalProjects::localFileEntries(const QString &projectName, const QString &directory)
{
    m_error.clear();
    QString absoluteDirectory;
    if (!localDirectoryPath(projectName, directory, &absoluteDirectory))
        return {};

    const QFileInfoList children = QDir(absoluteDirectory).entryInfoList(
                QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                QDir::Name | QDir::IgnoreCase);
    QVariantList result;
    for (const QFileInfo &entry : children) {
        if (directory.isEmpty() && entry.fileName() == sourceFile)
            continue;
        if (entry.isSymLink()) {
            fail(tr("The local project contains a symbolic link."));
            return {};
        }
        if (!entry.isDir() && !entry.isFile()) {
            fail(tr("The local project contains an unsupported file."));
            return {};
        }
        if (!validLocalName(entry.fileName())) {
            fail(tr("The local project contains an unsupported file name."));
            return {};
        }
        if (result.size() >= maxEntries) {
            fail(tr("The local project contains too many files."));
            return {};
        }
        const QString path = directory.isEmpty() ? entry.fileName()
                : directory + QLatin1Char('/') + entry.fileName();
        const QString type = entry.isDir() ? QStringLiteral("folder")
                : (entry.suffix().compare(QStringLiteral("tex"), Qt::CaseInsensitive) == 0
                   || entry.suffix().compare(QStringLiteral("typ"), Qt::CaseInsensitive) == 0
                   || entry.suffix().compare(QStringLiteral("bib"), Qt::CaseInsensitive) == 0
                   || entry.suffix().compare(QStringLiteral("py"), Qt::CaseInsensitive) == 0)
                  ? QStringLiteral("doc") : QStringLiteral("file");
        result.append(QVariantMap{{QStringLiteral("name"), entry.fileName()},
                                  {QStringLiteral("path"), path},
                                  {QStringLiteral("type"), type}});
    }
    m_error.clear();
    emit changed();
    return result;
}

QString LocalProjects::localFileUrl(const QString &projectName, const QString &path)
{
    m_error.clear();
    QString absolutePath;
    bool isDirectory = false;
    if (!localEntityPath(projectName, path, &absolutePath, &isDirectory))
        return QString();
    if (isDirectory) {
        fail(tr("The local project file changed or became inaccessible."));
        return QString();
    }
    emit changed();
    return QUrl::fromLocalFile(absolutePath).toString();
}

bool LocalProjects::createLocalEntity(const QString &projectName, const QString &directory,
                                      const QString &name, const QString &type)
{
    m_error.clear();
    QString parent;
    if (!localDirectoryPath(projectName, directory, &parent))
        return false;
    if (!validLocalName(name) || (directory.isEmpty() && name == sourceFile)
            || (type != QStringLiteral("doc") && type != QStringLiteral("folder")))
        return fail(tr("Enter a valid file or folder name."));
    const QString target = QDir(parent).filePath(name);
    const QFileInfo existing(target);
    if (existing.exists() || existing.isSymLink())
        return fail(tr("An item with this name already exists."));
    if (type == QStringLiteral("folder")) {
        if (!QDir(parent).mkdir(name))
            return fail(tr("Could not create the project folder."));
    } else {
        QTemporaryFile file(QDir(parent).filePath(QStringLiteral(".abedul-new-XXXXXX")));
        if (!file.open())
            return fail(tr("Could not write a project file: %1").arg(file.errorString()));
        file.close();
        if (!file.rename(target))
            return fail(tr("Could not write a project file: %1").arg(file.errorString()));
        file.setAutoRemove(false);
    }
    emit changed();
    return true;
}

bool LocalProjects::importLocalFile(const QString &projectName, const QString &directory,
                                    const QString &sourceUrl, const QString &name, bool overwrite)
{
    m_error.clear();
    QString destinationDirectory;
    if (!localDirectoryPath(projectName, directory, &destinationDirectory))
        return false;

    const QUrl url(sourceUrl);
    if (!url.isValid() || !url.isLocalFile()
            || (!url.host().isEmpty() && url.host().compare(QStringLiteral("localhost"),
                                                            Qt::CaseInsensitive) != 0)
            || !url.userInfo().isEmpty() || !url.query().isEmpty() || !url.fragment().isEmpty())
        return fail(tr("Select a local file to import."));
    const QString sourcePath = url.toLocalFile();
    const QFileInfo sourceInfo(sourcePath);
    if (sourceInfo.isSymLink() || !sourceInfo.isFile() || !sourceInfo.isReadable()
            || sourceInfo.size() < 0 || sourceInfo.size() > maxFileSize)
        return fail(tr("The selected file is unavailable or too large."));
    if (!validLocalName(name) || (directory.isEmpty() && name == sourceFile))
        return fail(tr("The selected file name is not supported."));

    const QString targetPath = QDir(destinationDirectory).filePath(name);
    const QFileInfo targetInfo(targetPath);
    if (targetInfo.isSymLink() || (targetInfo.exists() && !targetInfo.isFile()))
        return fail(tr("The destination is not a regular project file."));
    if (targetInfo.exists() && !overwrite)
        return fail(tr("A local project file already exists. Confirm replacement first."));
    if (!targetInfo.exists() && overwrite)
        return fail(tr("The local project file no longer exists. Try again."));
    if (QFileInfo(sourcePath).absoluteFilePath() == targetInfo.absoluteFilePath())
        return fail(tr("The selected file is already in this project folder."));

    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly))
        return fail(tr("Could not read the selected file: %1").arg(source.errorString()));
    QSaveFile target(targetPath);
    if (!target.open(QIODevice::WriteOnly))
        return fail(tr("Could not write a project file: %1").arg(target.errorString()));
    qint64 copied = 0;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() && source.error() != QFileDevice::NoError) {
            target.cancelWriting();
            return fail(tr("Could not read the selected file: %1").arg(source.errorString()));
        }
        copied += chunk.size();
        if (copied > maxFileSize || target.write(chunk) != chunk.size()) {
            target.cancelWriting();
            return fail(copied > maxFileSize ? tr("The selected file is unavailable or too large.")
                                             : tr("Could not write a project file: %1")
                                               .arg(target.errorString()));
        }
    }
    if (copied != sourceInfo.size()) {
        target.cancelWriting();
        return fail(tr("The selected file changed while it was being imported."));
    }
    if (!target.commit())
        return fail(tr("Could not write a project file: %1").arg(target.errorString()));
    emit changed();
    return true;
}

bool LocalProjects::renameLocalEntity(const QString &projectName, const QString &path,
                                      const QString &newName)
{
    m_error.clear();
    QString absolutePath;
    bool isDirectory = false;
    if (!localEntityPath(projectName, path, &absolutePath, &isDirectory))
        return false;
    if (!validLocalName(newName) || (path.lastIndexOf(QLatin1Char('/')) < 0 && newName == sourceFile))
        return fail(tr("Enter a valid file or folder name."));
    const QString oldName = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    if (newName == oldName) {
        emit changed();
        return true;
    }
    if (isDirectory) {
        const QString error = localTreeError(absolutePath);
        if (!error.isEmpty())
            return fail(error);
    }
    const QString parent = QFileInfo(absolutePath).absolutePath();
    const QString targetPath = QDir(parent).filePath(newName);
    const QFileInfo targetInfo(targetPath);
    if (targetInfo.exists() || targetInfo.isSymLink())
        return fail(tr("A file or folder with this name already exists."));
    if (!QDir(parent).rename(oldName, newName))
        return fail(tr("Could not rename the local project file or folder."));
    emit changed();
    return true;
}

bool LocalProjects::deleteLocalEntity(const QString &projectName, const QString &path)
{
    m_error.clear();
    QString absolutePath;
    bool isDirectory = false;
    if (!localEntityPath(projectName, path, &absolutePath, &isDirectory))
        return false;
    if (isDirectory) {
        const QString error = localTreeError(absolutePath);
        if (!error.isEmpty())
            return fail(error);
        if (!QDir(absolutePath).removeRecursively())
            return fail(tr("Could not delete the local project folder."));
    } else if (!QFile::remove(absolutePath)) {
        return fail(tr("Could not delete the local project file."));
    }
    emit changed();
    return true;
}

bool LocalProjects::readLocalText(const QString &projectName, const QString &path, QString *text)
{
    m_error.clear();
    QString absolutePath;
    if (!localFilePath(projectName, path, &absolutePath))
        return false;
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(tr("Could not read a local project file: %1").arg(file.errorString()));
    const QByteArray bytes = file.read(8 * 1024 * 1024 + 1);
    if (file.error() != QFileDevice::NoError)
        return fail(tr("Could not read a local project file: %1").arg(file.errorString()));
    const QString decoded = decodeUtf8PreservingBom(bytes);
    if (bytes.size() > 8 * 1024 * 1024 || bytes.contains('\0') || decoded.toUtf8() != bytes
            || decoded.contains(QChar(0x2028)) || decoded.contains(QChar(0x2029)))
        return fail(tr("The file is too large or contains unsupported text."));
    *text = decoded;
    emit changed();
    return true;
}

bool LocalProjects::saveLocalText(const QString &projectName, const QString &path,
                                  const QString &expected, const QString &text)
{
    if (text.toUtf8().size() > 8 * 1024 * 1024 || text.contains(QChar::Null)
            || decodeUtf8PreservingBom(text.toUtf8()) != text)
        return fail(tr("The file is too large or contains unsupported text."));
    QString current;
    if (!readLocalText(projectName, path, &current))
        return false;
    if (current != expected)
        return fail(tr("The file changed outside Abedul. Your draft was kept; review it before saving."));
    QString normalized = expected;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (normalized == text)
        return true;
    bool crlf = false;
    bool lf = false;
    bool cr = false;
    for (int i = 0; i < expected.size(); ++i) {
        if (expected.at(i) == QLatin1Char('\r')) {
            if (i + 1 < expected.size() && expected.at(i + 1) == QLatin1Char('\n')) {
                crlf = true;
                ++i;
            } else {
                cr = true;
            }
        } else if (expected.at(i) == QLatin1Char('\n')) {
            lf = true;
        }
    }
    if (int(crlf) + int(lf) + int(cr) > 1)
        return fail(tr("The file has mixed line endings. Your draft was kept; convert the file before saving."));
    QString formatted = text;
    if (crlf)
        formatted.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    else if (cr)
        formatted.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    const QByteArray bytes = formatted.toUtf8();
    if (bytes.size() > 8 * 1024 * 1024)
        return fail(tr("The file is too large or contains unsupported text."));
    QString absolutePath;
    if (!localFilePath(projectName, path, &absolutePath))
        return false;
    QSaveFile output(absolutePath);
    if (!output.open(QIODevice::WriteOnly))
        return fail(tr("Could not write a project file: %1").arg(output.errorString()));
    if (output.write(bytes) != bytes.size()) {
        output.cancelWriting();
        return fail(tr("Could not write a project file: %1").arg(output.errorString()));
    }
    if (!readLocalText(projectName, path, &current) || current != expected) {
        output.cancelWriting();
        if (m_error.isEmpty())
            fail(tr("The file changed outside Abedul. Your draft was kept; review it before saving."));
        return false;
    }
    if (!output.commit())
        return fail(tr("Could not write a project file: %1").arg(output.errorString()));
    emit changed();
    return true;
}

bool LocalProjects::importServerArchive(const QString &server, const QString &userId,
                                        const QString &projectId, const QString &projectName,
                                        const QString &archivePath, bool overwrite)
{
    m_error.clear();
    QString destination;
    if (!findServerCopy(server, userId, projectId, &destination))
        return false;
    if (!destination.isEmpty() && !overwrite)
        return fail(tr("A local copy already exists. Confirm replacement first."));
    if (destination.isEmpty() && overwrite)
        return fail(tr("The local copy no longer exists. Try again."));

    QFileInfo archiveInfo(archivePath);
    if (!archiveInfo.isFile() || archiveInfo.isSymLink() || archiveInfo.size() > maxArchiveSize)
        return fail(tr("The project archive is unavailable or too large."));
    QFile archive(archivePath);
    if (!archive.open(QIODevice::ReadOnly) || archive.size() != archiveInfo.size())
        return fail(tr("Could not open the project archive."));
    QVector<ZipEntry> entries;
    if (!readZipDirectory(archive, &entries))
        return fail(tr("The project archive is damaged or unsupported."));
    if (entries.size() > maxEntries)
        return fail(tr("The project archive is damaged or contains too many files."));

    QSet<QString> paths;
    qint64 totalSize = 0;
    for (const ZipEntry &entry : entries) {
        QString path = entry.path;
        if (entry.isDir && path.endsWith(QLatin1Char('/')))
            path.chop(1);
        const QStringList segments = path.split(QLatin1Char('/'));
        if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\'))
                || path.contains(QChar::Null) || segments.contains(QString())
                || segments.contains(QStringLiteral(".")) || segments.contains(QStringLiteral(".."))
                || segments.first().contains(QLatin1Char(':')) || path == sourceFile
                || entry.isSymLink || (!entry.isDir && !entry.isFile) || paths.contains(path))
            return fail(tr("The project archive contains an unsafe or unsupported file."));
        paths.insert(path);
        if (entry.isFile) {
            totalSize += entry.size;
            if (totalSize > maxArchiveSize)
                return fail(tr("The extracted project is too large."));
        }
    }

    QDir root(m_directory);
    QTemporaryDir temporary(root.filePath(QStringLiteral(".abedul-import-XXXXXX")));
    if (!temporary.isValid())
        return fail(tr("Could not create a temporary project folder."));
    const QDir staged(temporary.path());
    for (const ZipEntry &entry : entries) {
        QString relativePath = entry.path;
        if (entry.isDir && relativePath.endsWith(QLatin1Char('/')))
            relativePath.chop(1);
        const QString path = staged.filePath(relativePath);
        if (entry.isDir) {
            if (!QDir().mkpath(path))
                return fail(tr("Could not create a project folder."));
            continue;
        }
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            return fail(tr("Could not create a project folder."));
        QByteArray data;
        if (!readZipEntryData(archive, entry, &data))
            return fail(tr("The project archive contains a damaged file."));
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
            return fail(tr("Could not write a project file: %1").arg(file.errorString()));
    }

    QJsonObject metadata{
        {QStringLiteral("server"), server}, {QStringLiteral("userId"), userId},
        {QStringLiteral("projectId"), projectId}
    };
    if (overwrite) {
        const QString oldDraftId = projectDraftId(QFileInfo(destination).fileName());
        if (oldDraftId.isEmpty())
            return fail(tr("Could not read the local project identity."));
        const int separator = oldDraftId.indexOf(QLatin1Char('/'));
        if (separator >= 0)
            metadata.insert(QStringLiteral("instanceId"), oldDraftId.mid(separator + 1));
    } else {
        metadata.insert(QStringLiteral("instanceId"), QUuid::createUuid().toString());
    }
    QSaveFile marker(staged.filePath(sourceFile));
    const QByteArray identity = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
    if (!marker.open(QIODevice::WriteOnly) || marker.write(identity) != identity.size() || !marker.commit())
        return fail(tr("Could not record the local project identity: %1").arg(marker.errorString()));

    if (destination.isEmpty()) {
        QString safeName = projectName.trimmed();
        safeName.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")), QStringLiteral("_"));
        safeName = safeName.left(100);
        if (safeName.isEmpty() || safeName.startsWith(QLatin1Char('.')))
            safeName = QStringLiteral("Project");
        QString candidate = safeName;
        for (int suffix = 2; QFileInfo::exists(root.filePath(candidate)); ++suffix)
            candidate = safeName + QStringLiteral(" (%1)").arg(suffix);
        destination = root.filePath(candidate);
    }

    QString backup;
    if (overwrite) {
        QString current;
        if (!findServerCopy(server, userId, projectId, &current) || current != destination)
            return fail(tr("The local copy changed while downloading. Try again."));
        backup = root.filePath(QStringLiteral(".abedul-backup-")
                               + QUuid::createUuid().toString());
        if (QFileInfo::exists(backup) || !QDir().rename(destination, backup))
            return fail(tr("Could not protect the existing local project."));
    }
    if (!QDir().rename(temporary.path(), destination)) {
        if (!backup.isEmpty() && !QDir().rename(backup, destination))
            return fail(tr("Could not replace the project. Its previous copy remains at %1.").arg(backup));
        return fail(tr("Could not save the project in Documents."));
    }
    temporary.setAutoRemove(false);
    if (!backup.isEmpty() && !QDir(backup).removeRecursively())
        return fail(tr("The project was saved, but its previous copy could not be removed from %1.").arg(backup));
    refresh();
    emit serverCopySaved(projectId, destination);
    return true;
}
