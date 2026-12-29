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
    static QJsonObject release(const QString &id = QStringLiteral("typst"),
                               const QString &version = QStringLiteral("2.1.3-10"),
                               const QString &arch = QStringLiteral("aarch64"),
                               const QString &published = QStringLiteral("2026-12-24T12:00:00Z"),
                               bool includeDigest = true)
    {
        const QString tag = id + QStringLiteral("-v") + version;
        const QString name = QStringLiteral("ru.abedul.%1-%2.%3.rpm").arg(id, version, arch);
        QJsonObject asset{
            {QStringLiteral("name"), name},
            {QStringLiteral("state"), QStringLiteral("uploaded")},
            {QStringLiteral("size"), 7},
            {QStringLiteral("browser_download_url"), QStringLiteral("https://github.com/Arpolend2/Abedul/releases/download/%1/%2").arg(tag, name)}
        };
        if (includeDigest)
            asset.insert(QStringLiteral("digest"), QStringLiteral("sha256:")
                         + QString::fromLatin1(QCryptographicHash::hash("package", QCryptographicHash::Sha256).toHex()));
        return QJsonObject{{QStringLiteral("tag_name"), tag},
                           {QStringLiteral("draft"), false},
                           {QStringLiteral("prerelease"), false},
                           {QStringLiteral("published_at"), published},
                           {QStringLiteral("assets"), QJsonArray{asset}}};
    }
    static DoiTestResponse response(const QByteArray &body) {
        DoiTestResponse result;
        result.body = body;
        return result;
    }
    static DoiTestResponse releases(const QJsonArray &values) {
        return response(QJsonDocument(values).toJson());
    }
private slots:
    void latestPluginReleaseAcrossPages()
    {
        QTemporaryDir dir;
        QJsonArray first;
        first.append(release(QStringLiteral("typst"), QStringLiteral("1.0.0-1")));
        for (int i = 1; i < 100; ++i)
            first.append(QJsonObject{{QStringLiteral("tag_name"), QStringLiteral("v2.1.3")}});
        QJsonObject draft = release(QStringLiteral("typst"), QStringLiteral("9.0.0-1"),
                                    QStringLiteral("aarch64"), QStringLiteral("2026-12-29T12:00:00Z"));
        draft.insert(QStringLiteral("draft"), true);
        DoiTestNetwork net;
        net.responses << releases(first)
                      << releases(QJsonArray{release(QStringLiteral("python")),
                                             draft,
                                             release(QStringLiteral("typst"), QStringLiteral("2.1.3-10"),
                                                     QStringLiteral("aarch64"), QStringLiteral("2026-12-25T12:00:00Z"))})
                      << response("package");
        PluginInstaller installer("aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
        QCOMPARE(net.requests.size(), 3);
        QVERIFY(net.requests.at(0).url().query().contains(QStringLiteral("page=1")));
        QVERIFY(net.requests.at(1).url().query().contains(QStringLiteral("page=2")));
        QVERIFY(net.requests.last().url().path().contains(QStringLiteral("/typst-v2.1.3-10/")));
        QCOMPARE(installer.received(), qint64(7));
        QFile saved(installer.filePath());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), QByteArray("package"));
    }
    void allPluginNamesAndArchitectures()
    {
        QTemporaryDir dir;
        for (const QString &id : {QStringLiteral("tinytex"), QStringLiteral("typst"), QStringLiteral("python")}) {
            for (const QString &arch : {QStringLiteral("aarch64"), QStringLiteral("armv7hl")}) {
                DoiTestNetwork net;
                net.responses << releases(QJsonArray{release(id, QStringLiteral("4.5.6-7"), arch)})
                              << response("package");
                PluginInstaller installer(arch, nullptr, &net, dir.path());
                installer.download(id);
                QTRY_VERIFY(!installer.busy());
                QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
                QVERIFY(net.requests.last().url().path().endsWith(
                            QStringLiteral("ru.abedul.%1-4.5.6-7.%2.rpm").arg(id, arch)));
            }
        }
    }
    void rejectsWrongOrMissingPackage()
    {
        QTemporaryDir dir;
        for (const QJsonArray &metadata : {
                 QJsonArray{release(QStringLiteral("python"))},
                 QJsonArray{release(QStringLiteral("typst"), QStringLiteral("2.1.3-10"), QStringLiteral("armv7hl"))},
                 QJsonArray{release(QStringLiteral("typst"), QStringLiteral("2.1.3-10"), QStringLiteral("aarch64"),
                                    QStringLiteral("2026-12-24T12:00:00Z"), false)}}) {
            DoiTestNetwork net;
            net.responses << releases(metadata);
            PluginInstaller installer("aarch64", nullptr, &net, dir.path());
            installer.download("typst");
            QTRY_VERIFY(!installer.busy());
            QVERIFY(!installer.error().isEmpty());
            QCOMPARE(net.requests.size(), 1);
        }
        DoiTestNetwork net;
        PluginInstaller unsupported("x86_64", nullptr, &net, dir.path());
        unsupported.download("typst");
        QVERIFY(!unsupported.error().isEmpty());
        PluginInstaller unknown("aarch64", nullptr, &net, dir.path());
        unknown.download("unknown");
        QVERIFY(!unknown.error().isEmpty());
        QVERIFY(net.requests.isEmpty());
    }
    void latestReleaseDoesNotFallBack()
    {
        QTemporaryDir dir;
        DoiTestNetwork net;
        net.responses << releases(QJsonArray{
            release(QStringLiteral("typst"), QStringLiteral("1.0.0-1")),
            release(QStringLiteral("typst"), QStringLiteral("2.0.0-1"), QStringLiteral("armv7hl"),
                    QStringLiteral("2026-12-25T12:00:00Z"))});
        PluginInstaller installer("aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());
        QCOMPARE(net.requests.size(), 1);
    }
    void rejectsBadMetadataAndContent()
    {
        QTemporaryDir dir;
        for (const QByteArray &body : {QByteArray("bad"), QByteArray("badbyte"), QByteArray("too long!")}) {
            DoiTestNetwork net;
            net.responses << releases(QJsonArray{release()}) << response(body);
            PluginInstaller installer("aarch64", nullptr, &net, dir.path());
            installer.download("typst");
            QTRY_VERIFY(!installer.busy());
            QVERIFY(!installer.error().isEmpty());
            QVERIFY(installer.fileUrl().isEmpty());
        }
        DoiTestNetwork invalid;
        invalid.responses << response("{}");
        PluginInstaller installer("aarch64", nullptr, &invalid, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 0);
    }
    void networkRedirectAndCancellation()
    {
        QTemporaryDir dir;
        DoiTestNetwork net;
        DoiTestResponse redirect;
        redirect.status = 302;
        redirect.redirect = QUrl("https://release-assets.githubusercontent.com/asset?signature=test");
        net.responses << releases(QJsonArray{release()}) << redirect << response("package");
        PluginInstaller installer("aarch64", nullptr, &net, dir.path());
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY2(installer.error().isEmpty(), qPrintable(installer.error()));
        QVERIFY(QFile::remove(installer.filePath()));

        redirect.redirect = QUrl("http://evil.example/package");
        net.responses << releases(QJsonArray{release()}) << redirect;
        installer.download("typst");
        QTRY_VERIFY(!installer.busy());
        QVERIFY(!installer.error().isEmpty());

        DoiTestResponse pending;
        pending.delay = -1;
        net.responses << pending;
        installer.download("typst");
        QVERIFY(installer.busy());
        installer.cancel();
        QVERIFY(!installer.busy());
        QCOMPARE(net.aborted, 1);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 0);
    }
};

QTEST_GUILESS_MAIN(PluginInstallerTests)
#include "plugininstaller_tests.moc"
