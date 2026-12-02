#pragma once

#include <QByteArray>
#include <QString>

namespace PackageArchive {
const int MaxCompressedBytes = 8 * 1024 * 1024;
bool validSpec(const QString &spec);
QString missingSpec(const QByteArray &diagnostics);
bool extract(const QByteArray &archive, const QString &spec, const QString &emptyDirectory,
             qint64 *expandedBytes, QString *error);
}
