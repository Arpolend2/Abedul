#pragma once

#include "texcatalog.h"

#include <QByteArray>
#include <QString>

class TexArchive
{
public:
    static bool verify(const QByteArray &archive, const TexCatalog::Package &package,
                       QString *error);
    static bool extract(const QByteArray &archive, const TexCatalog::Package &package,
                        const QString &emptyDestination, QString *error);
};
