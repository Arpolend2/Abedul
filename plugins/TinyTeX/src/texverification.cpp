#include "texverification.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace {
const int MaxCatalogBytes = 32 * 1024 * 1024;
const int MaxChecksumBytes = 1024;
const int MaxSignatureBytes = 16384;
const int VerifyTimeoutMs = 10000;
const char SigningFingerprint[] = "D8F2F86057A857E42A88106A4CE1877E19438C70";
const char PrimaryFingerprint[] = "C78B82D8C79512F79CC0D7C80D5E5D9106BAB6BC";

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool readSmallFile(const QString &path, int maximum, QByteArray *contents)
{
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile() || info.isSymLink() || info.size() > maximum)
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *contents = file.read(maximum + 1);
    return file.error() == QFileDevice::NoError && contents->size() <= maximum;
}
}

bool TexVerification::verifyCatalog(const QString &launcher, const QString &runtimeRoot, const QString &texRoot,
                                    const QString &verifier, const QString &keyring,
                                    const QString &signaturePath, const QString &checksumPath,
                                    const QByteArray &catalog, QString *error)
{
    if (error)
        error->clear();
    const QFileInfo executable(verifier);
    const QFileInfo trustedKeys(keyring);
    if (!executable.isAbsolute() || !executable.isFile() || !executable.isExecutable()
            || !trustedKeys.isAbsolute() || !trustedKeys.isFile() || trustedKeys.isSymLink())
        return fail(error, QStringLiteral("The TeX Live signature verifier is unavailable."));
    if (!launcher.isEmpty()
            && (!QFileInfo(runtimeRoot).isAbsolute() || !QFileInfo(runtimeRoot).isDir()
                || !QFileInfo(texRoot).isAbsolute() || !QFileInfo(texRoot).isDir()))
        return fail(error, QStringLiteral("The filesystem sandbox is unavailable."));
    if (QDateTime::currentDateTimeUtc() >= QDateTime(QDate(2027, 7, 13), QTime(0, 0), Qt::UTC))
        return fail(error, QStringLiteral("The trusted TeX Live signing key must be updated."));
    if (catalog.isEmpty() || catalog.size() > MaxCatalogBytes)
        return fail(error, QStringLiteral("The TeX Live catalog has an invalid size."));
    QByteArray checksum;
    QByteArray signature;
    if (!readSmallFile(checksumPath, MaxChecksumBytes, &checksum)
            || !readSmallFile(signaturePath, MaxSignatureBytes, &signature))
        return fail(error, QStringLiteral("Could not read the TeX Live catalog signature."));
    static const QRegularExpression checksumPattern(
        QStringLiteral("^([0-9a-f]{128})  texlive\\.tlpdb\\r?\\n?$"));
    const QRegularExpressionMatch match = checksumPattern.match(QString::fromLatin1(checksum));
    if (!match.hasMatch()
            || QCryptographicHash::hash(catalog, QCryptographicHash::Sha512).toHex()
                    != match.captured(1).toLatin1())
        return fail(error, QStringLiteral("The TeX Live catalog checksum does not match."));

    const QString work = QFileInfo(checksumPath).absolutePath();
    QTemporaryDir home(QDir(work).filePath(QStringLiteral("gpg-home-XXXXXX")));
    if (!home.isValid())
        return fail(error, QStringLiteral("Could not create the signature verification directory."));
    QProcess process;
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("HOME"), home.path());
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    if (!launcher.isEmpty())
        environment.insert(QStringLiteral("ABEDUL_LAUNCHER_PARENT_PID"),
                           QString::number(QCoreApplication::applicationPid()));
    process.setProcessEnvironment(environment);
    process.setStandardInputFile(QProcess::nullDevice());
    QStringList arguments{QStringLiteral("--homedir"), home.path(), QStringLiteral("--keyring"), keyring,
                          QStringLiteral("--status-fd"), QStringLiteral("1"), signaturePath, checksumPath};
    if (!launcher.isEmpty()) {
        arguments.prepend(verifier);
        arguments.prepend(work);
        arguments.prepend(texRoot);
        arguments.prepend(runtimeRoot);
    }
    process.start(launcher.isEmpty() ? verifier : launcher, arguments);
    if (!process.waitForStarted(VerifyTimeoutMs))
        return fail(error, QStringLiteral("Could not start the TeX Live signature verifier."));
    if (!process.waitForFinished(VerifyTimeoutMs)) {
        process.kill();
        process.waitForFinished();
        return fail(error, QStringLiteral("TeX Live signature verification timed out."));
    }
    const QByteArray status = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0
            || status.size() > 16384)
        return fail(error, QStringLiteral("The TeX Live catalog signature is invalid."));
    bool valid = false;
    const QList<QByteArray> lines = status.split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith("[GNUPG:] VALIDSIG ")) {
            const QList<QByteArray> fields = line.split(' ');
            if (fields.size() >= 12 && fields.at(2) == SigningFingerprint
                    && fields.last() == PrimaryFingerprint)
                valid = true;
        }
        if (line.startsWith("[GNUPG:] BADSIG ") || line.startsWith("[GNUPG:] ERRSIG ")
                || line.startsWith("[GNUPG:] EXPKEYSIG ") || line.startsWith("[GNUPG:] EXPSIG ")
                || line.startsWith("[GNUPG:] REVKEYSIG ") || line.startsWith("[GNUPG:] KEYEXPIRED ")
                || line.startsWith("[GNUPG:] SIGEXPIRED ") || line.startsWith("[GNUPG:] NO_PUBKEY ")
                || line.startsWith("[GNUPG:] NODATA "))
            return fail(error, QStringLiteral("The TeX Live catalog signature is not trusted."));
    }
    QByteArray checksumAfter;
    QByteArray signatureAfter;
    if (!valid || !readSmallFile(checksumPath, MaxChecksumBytes, &checksumAfter)
            || !readSmallFile(signaturePath, MaxSignatureBytes, &signatureAfter)
            || checksumAfter != checksum || signatureAfter != signature)
        return fail(error, QStringLiteral("The TeX Live catalog signature is not trusted."));
    return true;
}
