#include "plugininstaller.h"
#include "doi_testnetwork.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

class PluginInstallerTests : public QObject
{
    Q_OBJECT
private:
    static QByteArray release(const QString &mainArch = QStringLiteral("aarch64"),
                              const QString &revision = QStringLiteral("16"),
                              const QString &pluginArch = QStringLiteral("aarch64"),
                              bool includeDigest = true,
                              const QString &pluginId = QStringLiteral("typst"))
    {
        const QString app = QStringLiteral("ru.abedul.abedul-2.1.0-%1.%2.rpm").arg(revision, mainArch);
        const QString plugin = QStringLiteral("ru.abedul.%1-0.1.0-8.%2.rpm").arg(pluginId, pluginArch);
        QJsonObject asset{
            {QStringLiteral("name"), plugin},
            {QStringLiteral("state"), QStringLiteral("uploaded")},
            {QStringLiteral("size"), 7},
            {QStringLiteral("browser_download_url"), QStringLiteral("https://github.com/Arpolend2/Abedul/releases/download/v2.1.0/") + plugin}
        };
        if (includeDigest)
            asset.insert(QStringLiteral("digest"), QStringLiteral("sha256:")
                         + QString::fromLatin1(QCryptographicHash::hash("package", QCryptographicHash::Sha256).toHex()));
        QJsonObject root{{QStringLiteral("tag_name"), QStringLiteral("v2.1.0")},
                         {QStringLiteral("draft"), false},
                         {QStringLiteral("assets"), QJsonArray{QJsonObject{{QStringLiteral("name"), app},
                              {QStringLiteral("state"), QStringLiteral("uploaded")}}, asset}}};
        return QJsonDocument(root).toJson();
    }
    static DoiTestResponse response(const QByteArray &body) {
        DoiTestResponse result;
        result.body = body;
        return result;
    }
private slots:
    void exactIdentityAndIntegrity()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        DoiTestNetwork net;
        net.responses << response(release()) << response("package");
        PluginInstaller installer("2.1.0", "16", "aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
        QCOMPARE(net.requests.size(), 2);
        QCOMPARE(installer.received(), qint64(7));
        QFile saved(installer.fileUrl().toLocalFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), QByteArray("package"));
    }
    void rejectsWrongIdentity()
    {
        QTemporaryDir dir;
        for (const QByteArray &metadata : {release("aarch64", "16"), release("armv7hl", "17"),
                                           release("aarch64", "17", "armv7hl")}) {
            DoiTestNetwork net;
            net.responses << response(metadata);
            PluginInstaller installer("2.1.0", "17", "aarch64", nullptr, &net, dir.path());
            installer.download("typst");
            QTRY_VERIFY(!installer.busy());
            QVERIFY(!installer.error().isEmpty());
            QCOMPARE(net.requests.size(), 1);
        }
        DoiTestNetwork net;
        PluginInstaller unknown("2.1.0", "", "aarch64", nullptr, &net, dir.path());
        unknown.download("typst");
        QVERIFY(!unknown.error().isEmpty());
        QVERIFY(net.requests.isEmpty());
        PluginInstaller unsupported("2.1.0", "16", "x86_64", nullptr, &net, dir.path());
        unsupported.download("typst");
        QVERIFY(!unsupported.error().isEmpty());
        QVERIFY(net.requests.isEmpty());
        DoiTestNetwork arm;
        arm.responses << response(release("armv7hl", "16", "armv7hl")) << response("package");
        PluginInstaller armInstaller("2.1.0", "16", "armv7hl", nullptr, &arm, dir.path());
        armInstaller.download("typst");
        QTRY_VERIFY(!armInstaller.busy());
        QVERIFY2(armInstaller.error().isEmpty(), qPrintable(armInstaller.error()));
        QVERIFY(arm.requests.last().url().path().endsWith(QStringLiteral(".armv7hl.rpm")));
    }
    void allPluginNames()
    {
        QTemporaryDir dir;
        for (const QString &id : {QStringLiteral("tinytex"), QStringLiteral("typst"), QStringLiteral("python")}) {
            DoiTestNetwork net;
            net.responses << response(release("aarch64", "16", "aarch64", true, id)) << response("package");
            PluginInstaller installer("2.1.0", "16", "aarch64", nullptr, &net, dir.path());
            installer.download(id);
            QTRY_VERIFY(!installer.busy());
            QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
            QVERIFY(net.requests.last().url().path().contains(QStringLiteral("ru.abedul.") + id));
        }
    }
    void rejectsBadMetadataAndContent()
    {
        QTemporaryDir dir;
        DoiTestNetwork noDigest;
        noDigest.responses << response(release("aarch64", "16", "aarch64", false));
        PluginInstaller missing("2.1.0", "16", "aarch64", nullptr, &noDigest, dir.path());
        missing.download("typst");
        QTRY_VERIFY(!missing.busy());
        QVERIFY(!missing.error().isEmpty());
        QCOMPARE(noDigest.requests.size(), 1);

        for (const QByteArray &body : {QByteArray("bad"), QByteArray("badbyte"), QByteArray("too long!")}) {
            DoiTestNetwork net;
            net.responses << response(release()) << response(body);
            PluginInstaller installer("2.1.0", "16", "aarch64", nullptr, &net, dir.path());
            installer.download("typst");
            QTRY_VERIFY(!installer.busy());
            QVERIFY(!installer.error().isEmpty());
            QVERIFY(installer.fileUrl().isEmpty());
        }
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 0);
    }
    void networkFailureRedirectAndCancellation()
    {
        QTemporaryDir dir;
        DoiTestNetwork net;
        DoiTestResponse failure;
        failure.error = QNetworkReply::ConnectionRefusedError;
        net.responses << failure;
        PluginInstaller installer("2.1.0", "16", "aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());
        DoiTestResponse redirect;
        redirect.status = 302;
        redirect.redirect = QUrl("http://evil.example/package");
        net.responses << redirect;
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());
        QCOMPARE(net.requests.size(), 2);
        DoiTestResponse pending;
        pending.delay = -1;
        net.responses << pending;
        installer.download("typst");
        QVERIFY(installer.busy());
        installer.cancel();
        QVERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());
        QCOMPARE(net.aborted, 1);
    }
    void followsSafeRedirectAndCancelsDownload()
    {
        QTemporaryDir dir;
        DoiTestNetwork net;
        DoiTestResponse redirect;
        redirect.status = 302;
        redirect.redirect = QUrl("https://release-assets.githubusercontent.com/asset?signature=test");
        net.responses << response(release()) << redirect << response("package");
        PluginInstaller installer("2.1.0", "16", "aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
        QCOMPARE(net.requests.size(), 3);
        QVERIFY(QFile::remove(installer.filePath()));
        DoiTestResponse pending;
        pending.delay = -1;
        net.responses << response(release()) << pending;
        installer.download("typst");
        QTRY_COMPARE(net.requests.size(), 5);
        installer.cancel();
        QVERIFY(!installer.busy());
        QVERIFY(installer.fileUrl().isEmpty());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 0);
    }
};

QTEST_GUILESS_MAIN(PluginInstallerTests)
#include "plugininstaller_tests.moc"
