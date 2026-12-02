#include <QtTest>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlContext>
#include <QProcess>
#include <QSslSocket>
#include <QSslKey>
#include <QSslConfiguration>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QSettings>
#include <QSurfaceFormat>
#include <QtCrypto>
#include <cookies/cookiemanager.h>
#include <cookies/cookie.h>
#include <preferencemanager.h>
#include <webenginecontext.h>
#include "overleafclient.h"
#include "draftstore.h"

class HeadlessFeatures : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.omp.deviceinfo.Features")
    Q_PROPERTY(bool isOsEmulated READ isOsEmulated CONSTANT)
public:
    bool isOsEmulated() const { return true; }
};

class LoginServer : public QTcpServer
{
public:
    QSslCertificate certificate;
    QSslKey key;
    int loginRequests = 0;
    QByteArray loginCookies;
    QByteArray projectCookies;
    bool rejectVerification = false;

    QString url(const QString &host = QStringLiteral("a.cookie.test")) const
    {
        return QStringLiteral("https://%1:%2").arg(host).arg(serverPort());
    }

protected:
    void incomingConnection(qintptr descriptor) override
    {
        auto *socket = new QSslSocket(this);
        socket->setSocketDescriptor(descriptor);
        socket->setLocalCertificate(certificate);
        socket->setPrivateKey(key);
        connect(socket, &QSslSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QSslSocket::readyRead, this, [this, socket]() {
            socket->setProperty("request", socket->property("request").toByteArray() + socket->readAll());
            const QByteArray request = socket->property("request").toByteArray();
            if (!request.contains("\r\n\r\n") || socket->property("sent").toBool())
                return;
            socket->setProperty("sent", true);
            const QByteArray path = request.split(' ').value(1);
            QByteArray cookie;
            for (const QByteArray &line : request.split('\n')) {
                if (line.toLower().startsWith("cookie:"))
                    cookie = line.mid(7).trimmed();
            }
            QByteArray status = "200 OK";
            QByteArray headers = "Content-Type: text/html; charset=utf-8\r\n";
            QByteArray body = "<html><body>seeded</body></html>";
            if (path == "/login") {
                ++loginRequests;
                loginCookies = cookie;
                body = "<html><body style='margin:0'><button id='signin' "
                       "style='width:100%;height:100vh;background:#cde9ff;color:#000' "
                       "onclick=\"location='/complete-login'\">Sign in</button></body></html>";
            } else if (path == "/complete-login") {
                status = "302 Found";
                headers += "Set-Cookie: session=fresh; HttpOnly; Secure; Path=/\r\nLocation: /project\r\n";
                body.clear();
            } else if (path == "/project") {
                projectCookies = cookie;
                body = "<meta name=\"ol-csrfToken\" content=\"test-token\">"
                       "<meta name=\"ol-user\" content='{&quot;id&quot;:&quot;test-user&quot;}'>"
                       "<h1>Projects</h1>";
                if (rejectVerification
                        && request.toLower().contains("\r\naccept: application/json, text/html\r\n")) {
                    status = "503 Service Unavailable";
                    body = "Sign-in verification unavailable";
                }
            } else if (path == "/api/project") {
                headers = "Content-Type: application/json\r\n";
                body = "{\"projects\":[{\"id\":\"one\",\"name\":\"Local test\",\"accessLevel\":\"owner\"}]}";
            } else if (path == "/seed") {
                headers += "Set-Cookie: stale=old; HttpOnly; Secure; Path=/\r\n"
                           "Set-Cookie: stale=hidden; HttpOnly; Secure; Path=/hidden\r\n"
                           "Set-Cookie: hidden=old; HttpOnly; Secure; Path=/hidden\r\n"
                           "Set-Cookie: partitioned=old; HttpOnly; Secure; SameSite=None; Partitioned; Path=/\r\n"
                           "Set-Cookie: shared=old; Domain=.cookie.test; Secure; Path=/\r\n";
            } else if (path == "/seed-other") {
                headers += "Set-Cookie: unrelated=keep; HttpOnly; Secure; Path=/\r\n";
            }
            socket->write("HTTP/1.1 " + status + "\r\n" + headers
                          + "Content-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        socket->startServerEncryption();
    }
};

class RealLoginTests : public QObject
{
    Q_OBJECT
public:
    LoginServer server;
    QSharedPointer<Aurora::WebView::CookieManager> cookies;
    QScopedPointer<QQuickView> view;
    QScopedPointer<OverleafClient> client;
    QScopedPointer<DraftStore> drafts;
    QObject *page = nullptr;

    void clearView()
    {
        if (view)
            view->setSource(QUrl());
    }

    bool load(const QByteArray &qml, const QSize &size = QSize(800, 600))
    {
        clearView();
        if (!view)
            view.reset(new QQuickView);
        view->resize(size);
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->rootContext()->setContextProperty(QStringLiteral("overleafClient"), client.data());
        view->rootContext()->setContextProperty(QStringLiteral("draftStore"), drafts.data());
        auto *component = new QQmlComponent(view->engine(), view->engine());
        const QUrl base = QUrl::fromLocalFile(QStringLiteral(WEBVIEW_LOGIN_QML_PATH));
        component->setData(qml, base.resolved(QUrl(QStringLiteral("RealLoginTest.qml"))));
        QObject *root = component->create();
        if (!root) {
            qWarning().noquote() << component->errorString();
            return false;
        }
        view->setContent(component->url(), component, root);
        view->show();
        return true;
    }

    bool openLogin(const QSize &size)
    {
        if (!load(
                "import QtQuick 2.0\nimport Sailfish.Silica 1.0\nimport \".\" as Pages\n"
                "ApplicationWindow { initialPage: Component { Pages.WebLoginPage { "
                "objectName: \"testedLoginPage\"; freshLogin: true; cookieCleaner: cleaner } } "
                "Pages.ServerCookieRemoval { id: cleaner; client: overleafClient; "
                "removeServerOnSuccess: false } }\n", size))
            return false;
        page = view->rootObject()->findChild<QObject *>(QStringLiteral("testedLoginPage"));
        return page;
    }

    void seed(const QString &url)
    {
        const QByteArray qml = "import QtQuick 2.0\nimport ru.auroraos.WebView 1.0\n"
                              "Item { WebView { objectName: \"seedView\"; anchors.fill: parent; url: \""
                + url.toUtf8() + "\" } }\n";
        QVERIFY(load(qml));
        QObject *browser = view->rootObject()->findChild<QObject *>(QStringLiteral("seedView"));
        QVERIFY(browser);
        QSignalSpy finished(browser, SIGNAL(loadFinished(int)));
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 10000);
        QCOMPARE(finished.last().first().toInt(), 200);
        clearView();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(server.isListening());
    }

    void init()
    {
        clearView();
        page = nullptr;
        QSettings().clear();
        if (cookies) {
            QSignalSpy deleted(cookies.data(), SIGNAL(cookiesDeleted(int)));
            QVERIFY(cookies->deleteCookies(QString(), QString()));
            QTRY_COMPARE_WITH_TIMEOUT(deleted.count(), 1, 10000);
        }
        client.reset(new OverleafClient);
        drafts.reset(new DraftStore);
        QVERIFY(client->setServer(server.url()));
        server.loginRequests = 0;
        server.loginCookies.clear();
        server.projectCookies.clear();
        server.rejectVerification = false;
    }

    void emptyStoreAndSignIn_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("portrait") << QSize(600, 800);
        QTest::newRow("landscape") << QSize(800, 600);
    }

    void emptyStoreAndSignIn()
    {
        QFETCH(QSize, size);
        QVERIFY(openLogin(size));
        QTRY_VERIFY_WITH_TIMEOUT(page->property("loginReady").toBool(), 8000);
        cookies = Aurora::WebView::CookieManager::GetInstance();
        QTRY_COMPARE_WITH_TIMEOUT(server.loginRequests, 1, 10000);
        QVERIFY(page->property("message").toString().isEmpty());
        QVERIFY(server.loginCookies.isEmpty());
        QVERIFY(!client->interactiveCookiePending());
        QObject *browser = page->findChild<QObject *>(QStringLiteral("loginWebView"));
        QVERIFY(browser);
        QTRY_VERIFY_WITH_TIMEOUT(!browser->property("loading").toBool(), 10000);
        auto *browserItem = qobject_cast<QQuickItem *>(browser);
        QVERIFY(browserItem);
        QVERIFY(browserItem->width() >= size.width() - 2);
        QVERIFY(browserItem->height() > size.height() / 2);
        QTRY_COMPARE_WITH_TIMEOUT(QColor::fromRgba(view->grabWindow().pixel(
                  size.width() / 2, size.height() - 40)), QColor(QStringLiteral("#cde9ff")), 5000);
        const QString output = QString::fromLocal8Bit(qgetenv("ABEDUL_WEBVIEW_TEST_OUTPUT"));
        if (!output.isEmpty()) {
            QVERIFY(view->grabWindow().save(QDir(output).filePath(
                QStringLiteral("login-%1x%2.png").arg(size.width()).arg(size.height()))));
        }
        QVERIFY(QMetaObject::invokeMethod(browser, "runJavaScript",
                    Q_ARG(QString, QStringLiteral("document.getElementById('signin').click()")),
                    Q_ARG(QJSValue, QJSValue()), Q_ARG(QJSValue, QJSValue())));
        QTRY_VERIFY_WITH_TIMEOUT(client->authenticated(), 10000);
        QCOMPARE(client->userId(), QStringLiteral("test-user"));
        QCOMPARE(client->projects().size(), 1);
        QVERIFY(server.projectCookies.contains("session=fresh"));
        QTRY_VERIFY(!client->busy());

        clearView();
        QVERIFY(client->setServer(server.url()));
        QVERIFY(openLogin(size));
        QTRY_VERIFY_WITH_TIMEOUT(page->property("loginReady").toBool(), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(server.loginRequests, 2, 10000);
        QVERIFY(server.loginCookies.isEmpty());
        QVERIFY(!client->authenticated());
        QVERIFY(!client->interactiveCookiePending());
    }

    void removesHostDomainAndPathCookies()
    {
        seed(server.url() + QStringLiteral("/seed"));
        QSignalSpy seeded(cookies.data(), SIGNAL(allCookiesAvailable(QVariantList)));
        QVERIFY(cookies->retrieveAllCookies());
        QTRY_COMPARE_WITH_TIMEOUT(seeded.count(), 1, 5000);
        const QVariantList stored = seeded.first().first().toList();
        QCOMPARE(stored.size(), 5);
        bool partitionedPresent = false;
        for (const QVariant &entry : stored)
            partitionedPresent |= entry.value<Aurora::WebView::Cookie>().name() == QStringLiteral("partitioned");
        QVERIFY(partitionedPresent);
        seed(server.url(QStringLiteral("b.cookie.test")) + QStringLiteral("/seed-other"));
        QVERIFY(openLogin(QSize(800, 600)));
        QTRY_VERIFY_WITH_TIMEOUT(page->property("loginReady").toBool(), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(server.loginRequests, 1, 10000);
        QVERIFY(server.loginCookies.isEmpty());
        QSignalSpy available(cookies.data(), SIGNAL(allCookiesAvailable(QVariantList)));
        QVERIFY(cookies->retrieveAllCookies());
        QTRY_COMPARE_WITH_TIMEOUT(available.count(), 1, 5000);
        const QVariantList remaining = available.first().first().toList();
        QCOMPARE(remaining.size(), 1);
        const auto kept = remaining.first().value<Aurora::WebView::Cookie>();
        QCOMPARE(kept.name(), QStringLiteral("unrelated"));
        QCOMPARE(kept.domain(), QStringLiteral("b.cookie.test"));
    }

    void nonemptyStoreBecomesEmpty()
    {
        seed(server.url() + QStringLiteral("/seed"));
        QVERIFY(openLogin(QSize(600, 800)));
        QTRY_VERIFY_WITH_TIMEOUT(page->property("loginReady").toBool(), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(server.loginRequests, 1, 10000);
        QVERIFY(server.loginCookies.isEmpty());
        QVERIFY(!client->interactiveCookiePending());
    }

    void savedServerRemoval_data()
    {
        QTest::addColumn<bool>("populated");
        QTest::newRow("empty") << false;
        QTest::newRow("populated") << true;
    }

    void retriesServerError()
    {
        server.rejectVerification = true;
        QVERIFY(openLogin(QSize(800, 600)));
        QTRY_VERIFY_WITH_TIMEOUT(page->property("loginReady").toBool(), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(server.loginRequests, 1, 10000);
        QObject *browser = page->findChild<QObject *>(QStringLiteral("loginWebView"));
        QVERIFY(browser);
        QTRY_VERIFY_WITH_TIMEOUT(!browser->property("loading").toBool(), 10000);
        QVERIFY(QMetaObject::invokeMethod(browser, "runJavaScript",
                    Q_ARG(QString, QStringLiteral("document.getElementById('signin').click()")),
                    Q_ARG(QJSValue, QJSValue()), Q_ARG(QJSValue, QJSValue())));
        QTRY_VERIFY_WITH_TIMEOUT(!client->error().isEmpty(), 10000);
        QVERIFY(client->error().contains(QStringLiteral("503")));
        QVERIFY(!client->authenticated());
        QVERIFY(!client->busy());
        QVERIFY(!client->interactiveCookiePending());
        server.rejectVerification = false;
        QVERIFY(QMetaObject::invokeMethod(page, "requestCookies", Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(client->authenticated(), 10000);
        QTRY_VERIFY(!client->busy());
        QVERIFY(client->error().isEmpty());
        QCOMPARE(client->projects().size(), 1);
    }

    void savedServerRemoval()
    {
        QFETCH(bool, populated);
        if (populated)
            seed(server.url() + QStringLiteral("/seed"));
        const QString otherServer = server.url(QStringLiteral("b.cookie.test"));
        QSettings().setValue(QStringLiteral("servers"), QStringList{server.url(), otherServer});
        client.reset(new OverleafClient);
        QVERIFY(client->setServer(server.url()));
        QCOMPARE(client->rememberedServers().size(), 2);
        client->setServerRemovalPending(true);
        QVERIFY(load("import QtQuick 2.0\nimport \".\" as Pages\n"
                     "Item { Pages.ServerCookieRemovalService { objectName: \"service\" } }\n"));
        QObject *service = view->rootObject()->findChild<QObject *>(QStringLiteral("service"));
        QVERIFY(service);
        QVERIFY(QMetaObject::invokeMethod(service, "start", Q_ARG(QVariant, server.url())));
        QTRY_VERIFY_WITH_TIMEOUT(!client->serverRemovalPending(), 8000);
        QCOMPARE(client->rememberedServers(), QStringList{otherServer});
        QVERIFY(client->error().isEmpty());
        QVERIFY(!client->interactiveCookiePending());
    }

    void cleanup()
    {
        clearView();
        client.reset();
    }
};

int main(int argc, char **argv)
{
    QGuiApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    QCA::Initializer cryptography;
    if (!QCA::isSupported("cert")) {
        qCritical() << "SETUP_FAILED QCA certificate provider" << QCA::supportedFeatures();
        return 3;
    }
    app.setOrganizationName(QStringLiteral("abedul-tests"));
    app.setApplicationName(QStringLiteral("real-login"));
    if (qgetenv("DBUS_SYSTEM_BUS_ADDRESS").isEmpty()
            || qgetenv("DBUS_SYSTEM_BUS_ADDRESS") != qgetenv("DBUS_SESSION_BUS_ADDRESS")) {
        qCritical() << "SETUP_FAILED use one private D-Bus for session and system buses";
        return 3;
    }
    HeadlessFeatures features;
    auto systemBus = QDBusConnection::systemBus();
    if (!systemBus.registerService(QStringLiteral("ru.omp.deviceinfo"))
            || !systemBus.registerObject(QStringLiteral("/ru/omp/deviceinfo/Features"),
                                         &features, QDBusConnection::ExportAllProperties)) {
        qCritical() << "SETUP_FAILED device capabilities";
        return 3;
    }
    QTemporaryDir directory;
    if (!directory.isValid()) {
        qCritical() << "SETUP_FAILED temporary directory";
        return 3;
    }
    const QString certificatePath = directory.path() + QStringLiteral("/cert.pem");
    const QString keyPath = directory.path() + QStringLiteral("/key.pem");
    QProcess openssl;
    QProcessEnvironment opensslEnvironment = QProcessEnvironment::systemEnvironment();
    opensslEnvironment.insert(QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("/usr/lib/cef"));
    openssl.setProcessEnvironment(opensslEnvironment);
    openssl.start(QStringLiteral("openssl"),
                  {QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"),
                   QStringLiteral("rsa:2048"), QStringLiteral("-nodes"), QStringLiteral("-keyout"), keyPath,
                   QStringLiteral("-out"), certificatePath, QStringLiteral("-days"), QStringLiteral("1"),
                   QStringLiteral("-subj"), QStringLiteral("/CN=a.cookie.test"),
                   QStringLiteral("-addext"), QStringLiteral("subjectAltName=DNS:a.cookie.test,DNS:b.cookie.test")});
    if (!openssl.waitForFinished() || openssl.exitCode() != 0) {
        qCritical() << "SETUP_FAILED certificate" << openssl.readAllStandardError();
        return 3;
    }
    QFile certificateFile(certificatePath), keyFile(keyPath);
    if (!certificateFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly)) {
        qCritical() << "SETUP_FAILED certificate files";
        return 3;
    }
    RealLoginTests tests;
    tests.server.certificate = QSslCertificate(&certificateFile);
    tests.server.key = QSslKey(&keyFile, QSsl::Rsa);
    QSslConfiguration trusted = QSslConfiguration::defaultConfiguration();
    trusted.setCaCertificates({tests.server.certificate});
    trusted.setProtocol(QSsl::TlsV1_2);
    QSslConfiguration::setDefaultConfiguration(trusted);
    if (!tests.server.listen(QHostAddress::LocalHost)) {
        qCritical() << "SETUP_FAILED HTTPS server" << tests.server.errorString();
        return 3;
    }
    openssl.start(QStringLiteral("openssl"),
                  {QStringLiteral("x509"), QStringLiteral("-in"), certificatePath,
                   QStringLiteral("-pubkey"), QStringLiteral("-noout")});
    if (!openssl.waitForFinished() || openssl.exitCode() != 0) {
        qCritical() << "SETUP_FAILED certificate public key" << openssl.readAllStandardError();
        return 3;
    }
    const QByteArray publicKey = openssl.readAllStandardOutput();
    openssl.start(QStringLiteral("openssl"),
                  {QStringLiteral("pkey"), QStringLiteral("-pubin"), QStringLiteral("-outform"), QStringLiteral("DER")});
    if (!openssl.waitForStarted()) {
        qCritical() << "SETUP_FAILED public key conversion startup" << openssl.errorString();
        return 3;
    }
    openssl.write(publicKey);
    openssl.closeWriteChannel();
    if (!openssl.waitForFinished() || openssl.exitCode() != 0) {
        qCritical() << "SETUP_FAILED public key conversion" << openssl.readAllStandardError();
        return 3;
    }
    const QByteArray pin = QCryptographicHash::hash(openssl.readAllStandardOutput(),
                                                  QCryptographicHash::Sha256).toBase64();
    Aurora::WebView::WebEngineContext::InitBrowser(
        argc, argv, {"--ignore-certificate-errors=" + pin.toStdString()});
    return QTest::qExec(&tests, argc, argv);
}

#include "main.moc"
