#pragma once

#include <QByteArray>
#include <QString>

class TexVerification
{
public:
    static bool verifyCatalog(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                              const QString &verifier, const QString &keyring,
                              const QString &signaturePath, const QString &checksumPath,
                              const QByteArray &catalog, QString *error);
};
