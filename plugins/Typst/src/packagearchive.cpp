#include "packagearchive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <zlib.h>

namespace {
const int MaxExpandedBytes = 32 * 1024 * 1024;
const int MaxEntries = 4096;

bool fail(QString *error, const QString &detail)
{
    *error = detail;
    return false;
}

QString specPattern(QChar separator)
{
    return QStringLiteral("([a-z0-9][a-z0-9_-]{0,127})") + separator
        + QStringLiteral("((?:0|[1-9][0-9]{0,8})\\.(?:0|[1-9][0-9]{0,8})\\.(?:0|[1-9][0-9]{0,8}))");
}

bool validPath(const QString &path)
{
    if (path.isEmpty() || path.size() > 1024 || path.contains(QLatin1Char('\\'))
            || path.contains(QLatin1Char(':')))
        return false;
    for (const QString &part : path.split(QLatin1Char('/'))) {
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral(".."))
            return false;
        for (const QChar c : part) {
            if (c.category() == QChar::Other_Control || c.isSurrogate())
                return false;
        }
    }
    return true;
}

QByteArray field(const char *bytes, int size)
{
    QByteArray result(bytes, size);
    const int nul = result.indexOf('\0');
    if (nul >= 0)
        result.truncate(nul);
    return result;
}

bool octal(const char *bytes, int length, quint64 *value)
{
    QByteArray text(bytes, length);
    text.replace('\0', ' ');
    text = text.trimmed();
    if (text.isEmpty()) {
        *value = 0;
        return true;
    }
    for (const char c : text) {
        if (c < '0' || c > '7')
            return false;
    }
    bool ok = false;
    *value = text.toULongLong(&ok, 8);
    return ok;
}

bool gunzip(const QByteArray &input, QByteArray *output, QString *error)
{
    z_stream stream{};
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return fail(error, QStringLiteral("Could not initialise the package decompressor."));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = static_cast<uInt>(input.size());
    char buffer[65536];
    int result;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        result = inflate(&stream, Z_NO_FLUSH);
        const int produced = sizeof(buffer) - stream.avail_out;
        if (produced > MaxExpandedBytes - output->size()) {
            inflateEnd(&stream);
            return fail(error, QStringLiteral("The expanded Typst archive exceeds 32 MiB."));
        }
        output->append(buffer, produced);
    } while (result == Z_OK);
    const bool ok = result == Z_STREAM_END && stream.avail_in == 0;
    inflateEnd(&stream);
    return ok || fail(error, QStringLiteral("Invalid or truncated Typst gzip archive."));
}

bool manifest(const QString &directory, const QString &spec, QString *error)
{
    QFile file(QDir(directory).filePath(QStringLiteral("typst.toml")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return fail(error, QStringLiteral("The package manifest is missing or too large."));
    const QByteArray bytes = file.read(65537);
    const QString text = QString::fromUtf8(bytes);
    if (file.error() != QFileDevice::NoError || text.toUtf8() != bytes || bytes.contains('\0'))
        return fail(error, QStringLiteral("The package manifest is unreadable or invalid UTF-8."));
    const QRegularExpression table(QStringLiteral("^\\s*\\[([^\\]\\r\\n]+)\\]\\s*(?:#.*)?$"));
    const QRegularExpression key(QStringLiteral("^\\s*(name|version|entrypoint)\\s*=\\s*(.*)$"));
    const QRegularExpression literal(QStringLiteral("^(?:\"([^\"\\\\]*)\"|'([^']*)')\\s*(?:#.*)?$"));
    bool section = false, found = false;
    QMap<QString, QString> values;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const auto header = table.match(line);
        if (header.hasMatch()) {
            section = header.captured(1).trimmed() == QStringLiteral("package");
            if (section && found)
                return fail(error, QStringLiteral("Duplicate package manifest table."));
            found = found || section;
            continue;
        }
        const auto assignment = key.match(line);
        if (!section || !assignment.hasMatch())
            continue;
        const auto value = literal.match(assignment.captured(2));
        const QString name = assignment.captured(1);
        if (!value.hasMatch() || values.contains(name))
            return fail(error, QStringLiteral("Invalid or duplicate package identity field."));
        values.insert(name, value.captured(1).isNull() ? value.captured(2) : value.captured(1));
    }
    if (values.value(QStringLiteral("name")) != spec.section(QLatin1Char(':'), 0, 0)
            || values.value(QStringLiteral("version")) != spec.section(QLatin1Char(':'), 1, 1))
        return fail(error, QStringLiteral("The package manifest does not match the requested name/version."));
    const QString entrypoint = values.value(QStringLiteral("entrypoint"));
    const QFileInfo entry(QDir(directory).filePath(entrypoint));
    if (!validPath(entrypoint) || !entry.isFile() || entry.isSymLink())
        return fail(error, QStringLiteral("The package manifest has an invalid entrypoint."));
    return true;
}
}

bool PackageArchive::validSpec(const QString &spec)
{
    return QRegularExpression(QStringLiteral("\\A") + specPattern(QLatin1Char(':')) + QStringLiteral("\\z")).match(spec).hasMatch();
}

QString PackageArchive::missingSpec(const QByteArray &diagnostics)
{
    const QRegularExpression error(QStringLiteral(
        "(?:^|\\n)[^\\r\\n]{1,1024}: error: failed to download package "
        "\\(https://packages\\.typst\\.org/preview/") + specPattern(QLatin1Char('-')) + QStringLiteral("\\.tar\\.gz[:)]"));
    const auto match = error.match(QString::fromUtf8(diagnostics));
    return match.hasMatch() ? match.captured(1) + QLatin1Char(':') + match.captured(2) : QString();
}

bool PackageArchive::extract(const QByteArray &archive, const QString &spec,
                            const QString &emptyDirectory, qint64 *expandedBytes, QString *error)
{
    error->clear();
    *expandedBytes = 0;
    const QFileInfo target(emptyDirectory);
    if (!validSpec(spec) || archive.isEmpty() || archive.size() > MaxCompressedBytes
            || !target.isAbsolute() || !target.isDir() || target.isSymLink()
            || !QDir(emptyDirectory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System
                                               | QDir::NoDotAndDotDot).isEmpty())
        return fail(error, QStringLiteral("Invalid package archive or staging directory."));
    QByteArray tar;
    if (!gunzip(archive, &tar, error))
        return false;
    *expandedBytes = tar.size();
    QSet<QString> entries;
    QByteArray longName;
    int offset = 0;
    bool ended = false;
    int headers = 0;
    while (offset + 512 <= tar.size()) {
        const char *header = tar.constData() + offset;
        if (QByteArray(header, 512) == QByteArray(512, '\0')) {
            if (!longName.isEmpty() || offset + 1024 > tar.size())
                return fail(error, QStringLiteral("Incomplete package tar ending."));
            for (int i = offset; i < tar.size(); ++i) {
                if (tar.at(i) != '\0')
                    return fail(error, QStringLiteral("Trailing package tar content."));
            }
            ended = true;
            break;
        }
        quint64 checksum = 0, size = 0, actualChecksum = 0;
        if (++headers > MaxEntries || !octal(header + 148, 8, &checksum)
                || !octal(header + 124, 12, &size) || size > MaxExpandedBytes
                || QByteArray(header + 257, 5) != QByteArrayLiteral("ustar"))
            return fail(error, QStringLiteral("Invalid or oversized package tar header."));
        for (int i = 0; i < 512; ++i)
            actualChecksum += i >= 148 && i < 156 ? 32 : static_cast<unsigned char>(header[i]);
        if (actualChecksum != checksum)
            return fail(error, QStringLiteral("Package tar checksum mismatch."));
        offset += 512;
        const quint64 padded = (size + 511) & ~quint64(511);
        if (padded > static_cast<quint64>(tar.size() - offset))
            return fail(error, QStringLiteral("Truncated package tar entry."));
        const char type = header[156];
        if (type == 'L') {
            if (!longName.isEmpty() || size == 0 || size > 1025 || tar.at(offset + size - 1) != '\0')
                return fail(error, QStringLiteral("Invalid GNU tar long filename."));
            longName = QByteArray(tar.constData() + offset, static_cast<int>(size) - 1);
            offset += static_cast<int>(padded);
            continue;
        }
        if ((type != '0' && type != '\0' && type != '5') || (type == '5' && size != 0))
            return fail(error, QStringLiteral("Unsupported package tar entry (links, devices and metadata are forbidden)."));
        QByteArray name = field(header, 100);
        const QByteArray prefix = field(header + 345, 155);
        if (QByteArray(header + 257, 6) == QByteArrayLiteral("ustar\0") && !prefix.isEmpty())
            name.prepend(prefix + '/');
        if (!longName.isEmpty()) {
            name = longName;
            longName.clear();
        }
        if (type == '5' && name.endsWith('/'))
            name.chop(1);
        while (name.startsWith("./"))
            name.remove(0, 2);
        const QString path = QString::fromUtf8(name);
        if (path.toUtf8() != name || (path != QStringLiteral(".") && !validPath(path))
                || entries.contains(path) || (path == QStringLiteral(".") && type != '5'))
            return fail(error, QStringLiteral("Unsafe or duplicate package archive path."));
        entries.insert(path);
        if (path != QStringLiteral(".")) {
            const QString destination = QDir(emptyDirectory).filePath(path);
            if (type == '5') {
                if (!QDir().mkpath(destination))
                    return fail(error, QStringLiteral("Could not create a package directory."));
            } else {
                if (!QDir().mkpath(QFileInfo(destination).path()))
                    return fail(error, QStringLiteral("Could not create a package directory."));
                QSaveFile output(destination);
                output.setDirectWriteFallback(false);
                if (!output.open(QIODevice::WriteOnly)
                        || !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                        || output.write(tar.constData() + offset, size) != static_cast<qint64>(size)
                        || !output.commit())
                    return fail(error, QStringLiteral("Could not write a package file."));
            }
        }
        offset += static_cast<int>(padded);
    }
    return (ended && manifest(emptyDirectory, spec, error))
            || (!ended && fail(error, QStringLiteral("Package archive has no tar ending.")));
}
