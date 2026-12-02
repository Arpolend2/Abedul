#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVariantList>

class LocalSyncTeX
{
public:
    using Files = QMap<QString, QByteArray>;
    static bool sourceToPdf(const QByteArray &gzip, const QString &snapshotSource,
                            const Files &files, const QString &file, int line, int column,
                            QVariantList *positions, QString *error);
    static bool pdfToSource(const QByteArray &gzip, const QString &snapshotSource,
                            const Files &files, int page, double h, double v,
                            QVariantList *positions, QString *error);
};
