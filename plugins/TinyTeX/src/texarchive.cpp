#include "texarchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <lzma.h>

namespace {
const qint64 MaxExpandedBytes = 64 * 1024 * 1024;
const qint64 MaxCmSuperExpandedBytes = 96 * 1024 * 1024;
const int MaxEntries = 8192;
const uint64_t MaxDecoderMemory = 128 * 1024 * 1024;

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool decompress(const QByteArray &input, qint64 limit, QByteArray *output, QString *error)
{
    lzma_stream stream = LZMA_STREAM_INIT;
    if (lzma_stream_decoder(&stream, MaxDecoderMemory, LZMA_CONCATENATED) != LZMA_OK)
        return fail(error, QStringLiteral("Could not initialise the package decompressor."));
    stream.next_in = reinterpret_cast<const uint8_t *>(input.constData());
    stream.avail_in = static_cast<size_t>(input.size());
    char buffer[65536];
    lzma_ret result;
    do {
        stream.next_out = reinterpret_cast<uint8_t *>(buffer);
        stream.avail_out = sizeof(buffer);
        result = lzma_code(&stream, LZMA_FINISH);
        const qint64 produced = static_cast<qint64>(sizeof(buffer) - stream.avail_out);
        if (produced > limit - output->size()) {
            lzma_end(&stream);
            return fail(error, QStringLiteral("The expanded TeX Live package is too large."));
        }
        output->append(buffer, static_cast<int>(produced));
    } while (result == LZMA_OK);
    const bool ok = result == LZMA_STREAM_END && stream.avail_in == 0;
    lzma_end(&stream);
    if (!ok)
        return fail(error, QStringLiteral("The TeX Live package is not a valid XZ archive."));
    return true;
}

QByteArray field(const char *data, int length)
{
    const QByteArray bytes(data, length);
    const int nul = bytes.indexOf('\0');
    return nul < 0 ? bytes : bytes.left(nul);
}

bool octal(const char *data, int length, quint64 *value)
{
    const QByteArray text(data, length);
    const QByteArray trimmed = text.trimmed();
    int start = 0;
    while (start < trimmed.size() && trimmed.at(start) == '\0')
        ++start;
    int end = start;
    while (end < trimmed.size() && trimmed.at(end) >= '0' && trimmed.at(end) <= '7')
        ++end;
    for (int i = end; i < trimmed.size(); ++i) {
        if (trimmed.at(i) != '\0' && trimmed.at(i) != ' ')
            return false;
    }
    if (start == end) {
        *value = 0;
        return true;
    }
    bool ok = false;
    *value = trimmed.mid(start, end - start).toULongLong(&ok, 8);
    return ok;
}

bool validPath(const QString &path)
{
    if (path.isEmpty() || path.size() > 1024 || path.startsWith(QLatin1Char('/'))
            || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':')))
        return false;
    for (const QString &part : path.split(QLatin1Char('/'))) {
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral(".."))
            return false;
        for (const QChar ch : part) {
            if (ch.category() == QChar::Other_Control)
                return false;
        }
    }
    return true;
}
}

bool TexArchive::verify(const QByteArray &archive, const TexCatalog::Package &package, QString *error)
{
    if (error)
        error->clear();
    if (package.archiveSize <= 0 || package.archiveSize != archive.size()
            || package.archiveSha512.size() != 128
            || QCryptographicHash::hash(archive, QCryptographicHash::Sha512).toHex()
                    != package.archiveSha512)
        return fail(error, QStringLiteral("The TeX Live package checksum does not match."));
    return true;
}

bool TexArchive::extract(const QByteArray &archive, const TexCatalog::Package &package,
                         const QString &emptyDestination, QString *error)
{
    if (error)
        error->clear();
    if (!verify(archive, package, error))
        return false;
    const QFileInfo target(emptyDestination);
    const QDir destination(emptyDestination);
    if (!target.isAbsolute() || !target.isDir() || target.isSymLink()
            || !destination.entryList(QDir::AllEntries | QDir::Hidden | QDir::System
                                      | QDir::NoDotAndDotDot).isEmpty())
        return fail(error, QStringLiteral("The package staging directory is not empty."));
    QByteArray tar;
    const qint64 limit = package.name == QStringLiteral("cm-super") ? MaxCmSuperExpandedBytes
                                                                      : MaxExpandedBytes;
    if (!decompress(archive, limit, &tar, error))
        return false;
    QSet<QString> entries;
    qint64 offset = 0;
    bool ended = false;
    while (offset + 512 <= tar.size()) {
        const char *header = tar.constData() + offset;
        if (QByteArray(header, 512) == QByteArray(512, '\0')) {
            if (offset + 1024 > tar.size() || QByteArray(header + 512, 512) != QByteArray(512, '\0'))
                return fail(error, QStringLiteral("The TeX Live package has an incomplete tar ending."));
            for (qint64 i = offset; i < tar.size(); ++i) {
                if (tar.at(static_cast<int>(i)) != '\0')
                    return fail(error, QStringLiteral("The TeX Live package has trailing tar content."));
            }
            ended = true;
            break;
        }
        quint64 storedChecksum = 0;
        quint64 size = 0;
        if (!octal(header + 148, 8, &storedChecksum) || !octal(header + 124, 12, &size))
            return fail(error, QStringLiteral("The TeX Live package contains an invalid tar header."));
        quint64 actualChecksum = 0;
        for (int i = 0; i < 512; ++i)
            actualChecksum += i >= 148 && i < 156 ? 32 : static_cast<unsigned char>(header[i]);
        if (storedChecksum != actualChecksum || QByteArray(header + 257, 5) != QByteArrayLiteral("ustar")
                || size > static_cast<quint64>(limit))
            return fail(error, QStringLiteral("The TeX Live package contains an invalid tar header."));
        const char type = header[156];
        if (type != '0' && type != '\0' && type != '5')
            return fail(error, QStringLiteral("The TeX Live package contains an unsupported tar entry."));
        if (type == '5' && size != 0)
            return fail(error, QStringLiteral("The TeX Live package contains an invalid directory."));
        QByteArray name = field(header, 100);
        const QByteArray prefix = field(header + 345, 155);
        if (!prefix.isEmpty())
            name.prepend(prefix + '/');
        if (type == '5' && name.endsWith('/'))
            name.chop(1);
        const QString path = QString::fromUtf8(name);
        if (path.toUtf8() != name || !validPath(path) || entries.contains(path)
                || entries.size() >= MaxEntries)
            return fail(error, QStringLiteral("The TeX Live package contains an unsafe or duplicate path."));
        entries.insert(path);
        offset += 512;
        const quint64 padded = (size + 511) & ~quint64(511);
        if (padded > static_cast<quint64>(tar.size() - offset))
            return fail(error, QStringLiteral("The TeX Live package contains a truncated file."));
        if (!path.startsWith(QStringLiteral("tlpkg/"))) {
            const QString outputPath = destination.filePath(path);
            if (type == '5') {
                if (!QDir().mkpath(outputPath))
                    return fail(error, QStringLiteral("Could not create a TeX package directory."));
            } else {
                if (!QDir().mkpath(QFileInfo(outputPath).path()))
                    return fail(error, QStringLiteral("Could not create a TeX package directory."));
                QSaveFile output(outputPath);
                output.setDirectWriteFallback(false);
                if (!output.open(QIODevice::WriteOnly)
                        || output.write(tar.constData() + offset, static_cast<qint64>(size)) != static_cast<qint64>(size)
                        || !output.commit())
                    return fail(error, QStringLiteral("Could not write a TeX package file."));
            }
        }
        offset += static_cast<qint64>(padded);
    }
    if (!ended)
        return fail(error, QStringLiteral("The TeX Live package has no tar ending."));
    return true;
}
