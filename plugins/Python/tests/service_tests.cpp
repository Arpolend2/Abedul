#include "../src/service.h"
#ifdef ABEDUL_CLIENT_INTEGRATION
#include "../../OverleafAurora/src/pythonclient.h"
#include <QJSEngine>
#endif
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class Identity : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.omp.am.Identify")
public:
    explicit Identity(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    QString client;
    QString service;
    QString pythonClient;
    bool authorized = true;
public slots:
    QString IdentifyByBusName(const QString &name, QString &key)
    {
        key = QStringLiteral("same-key");
        if (name == client && authorized)
            return QStringLiteral("/usr/bin/ru.abedul.abedul");
        if (name == service || name == pythonClient)
            return QStringLiteral("/usr/bin/ru.abedul.python");
        return QStringLiteral("/usr/bin/other");
    }
};

class ServiceTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        QVERIFY(QDir().mkpath(m_home.path() + QStringLiteral("/lib")));
        QVERIFY(QFile::link(QStringLiteral("/usr/lib64"),
                            m_home.path() + QStringLiteral("/lib64")));
        QFile marker(m_home.path() + QStringLiteral("/lib/python311.zip"));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();
        QFile manifest(m_home.path() + QStringLiteral("/manifest.json"));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write("{\"id\":\"ru.abedul.python\",\"protocol\":1}");
        manifest.close();
        m_identity = new Identity(&m_identityObject);
        m_identity->client = m_client.baseService();
        m_identity->service = m_bus.baseService();
        m_identity->pythonClient = m_pythonClient.baseService();
        QVERIFY(m_bus.registerService(QStringLiteral("ru.omp.am")));
        QVERIFY(m_bus.registerObject(QStringLiteral("/ru/omp/am"), &m_identityObject,
                                     QDBusConnection::ExportAdaptors));
        m_service = new PythonService(&m_object, m_bus, m_home.path(),
                                      QStringLiteral("/usr/bin/python3"), QStringLiteral("/tmp/python-launcher"));
        QVERIFY(m_bus.registerService(QStringLiteral("ru.abedul.python")));
        QVERIFY(m_bus.registerObject(QStringLiteral("/ru/abedul/python"), &m_object,
                                     QDBusConnection::ExportAdaptors));
    }
    void outputAndTraceback()
    {
        QDBusMessage reply = run(QStringLiteral("import sys\nprint('hello')\nprint('oops', file=sys.stderr)\nraise ValueError('bad')"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QCOMPARE(reply.arguments().at(0).toBool(), false);
        QVERIFY2(reply.arguments().at(1).toString().contains(QStringLiteral("hello")),
                 qPrintable(reply.arguments().at(2).toString() + reply.arguments().at(3).toString()));
        QVERIFY(reply.arguments().at(2).toString().contains(QStringLiteral("ValueError: bad")));
        QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("code 1")));
    }
    void plotsAreReturnedWithExecutionStatus()
    {
        const QByteArray png = QByteArrayLiteral(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/YQAAAABJRU5ErkJggg==");
        const QString source = QStringLiteral(
            "import base64, os\n"
            "path = os.path.join(os.environ['ABEDUL_PLOT_DIR'], 'plot-000.png')\n"
            "with open(path, 'wb') as image:\n"
            "    image.write(base64.b64decode('%1'))\n"
            "print('plot captured')\n").arg(QString::fromLatin1(png));
        const QDBusMessage reply = runWithPlots(source);
        QCOMPARE(reply.signature(), QStringLiteral("bsssasb"));
        QVERIFY2(reply.arguments().at(0).toBool(), qPrintable(reply.arguments().at(3).toString()));
        QCOMPARE(reply.arguments().at(1).toString(), QStringLiteral("plot captured\n"));
        const QStringList plots = reply.arguments().at(4).toStringList();
        QCOMPARE(plots.size(), 1);
        QCOMPARE(QByteArray::fromBase64(plots.first().toLatin1()).left(8),
                 QByteArray::fromHex("89504e470d0a1a0a"));
        QVERIFY(reply.arguments().at(5).toBool());
    }
#ifdef ABEDUL_CLIENT_INTEGRATION
    void clientIntegration()
    {
        PythonClient client(m_home.path() + QStringLiteral("/manifest.json"));
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QStringLiteral("import sys\nprint('result')\nprint('warning', file=sys.stderr)"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("result\n"));
        QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("warning\n"));
        QVERIFY(finished.at(0).at(2).toString().isEmpty());
    }
    void unsavedBlockIntegration()
    {
        QFile script(QString::fromLocal8Bit(qgetenv("PYTHON_BLOCKS_JS")));
        QVERIFY(script.open(QIODevice::ReadOnly));
        QString code = QString::fromUtf8(script.readAll());
        QVERIFY(code.startsWith(QStringLiteral(".pragma library")));
        code = code.mid(code.indexOf(QLatin1Char('\n')) + 1);
        QJSEngine js;
        QJSValue declaration = js.evaluate(code);
        QVERIFY2(!declaration.isError(), qPrintable(declaration.toString()));
        QJSValue extract = js.globalObject().property(QStringLiteral("extract"));
        const QString document = QStringLiteral("text\n```python\nprint('unsaved')\n```\n");
        QJSValue block = extract.call(QJSValueList() << QJSValue(document)
                                      << QJSValue(document.indexOf(QStringLiteral("unsaved")))
                                      << QJSValue(true));
        QVERIFY(block.property(QStringLiteral("ok")).toBool());
        PythonClient client(m_home.path() + QStringLiteral("/manifest.json"));
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(block.property(QStringLiteral("source")).toString());
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("unsaved\n"));
        QVERIFY(finished.at(0).at(2).toString().isEmpty());
    }
#endif
    void rejectUnauthorized()
    {
        m_identity->authorized = false;
        const QDBusMessage reply = run(QStringLiteral("print('must not run')"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QVERIFY(reply.arguments().at(1).toString().isEmpty());
        QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("authenticated")));
        m_identity->authorized = true;
    }
    void showWindowAuthentication()
    {
        bool opened = false;
        m_service->setWindowOpener([&opened]() { opened = true; return true; });
        QDBusMessage request = QDBusMessage::createMethodCall(
                    QStringLiteral("ru.abedul.python"), QStringLiteral("/ru/abedul/python"),
                    QStringLiteral("ru.abedul.python"), QStringLiteral("ShowWindow"));
        QDBusPendingCallWatcher rejected(m_client.asyncCall(request, 10000));
        QSignalSpy rejectedSpy(&rejected, &QDBusPendingCallWatcher::finished);
        if (!rejected.isFinished())
            rejectedSpy.wait(10000);
        QCOMPARE(rejected.reply().signature(), QStringLiteral("bs"));
        QVERIFY(!rejected.reply().arguments().at(0).toBool());
        QVERIFY(!opened);
        QDBusPendingCallWatcher accepted(m_pythonClient.asyncCall(request, 10000));
        QSignalSpy acceptedSpy(&accepted, &QDBusPendingCallWatcher::finished);
        if (!accepted.isFinished())
            acceptedSpy.wait(10000);
        QCOMPARE(accepted.reply().signature(), QStringLiteral("bs"));
        QVERIFY(accepted.reply().arguments().at(0).toBool());
        QVERIFY(opened);
        m_service->setWindowOpener(std::function<bool()>());
    }
    void truncateOutput()
    {
        const QDBusMessage reply = run(QStringLiteral("print('x' * 200000)"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QVERIFY(reply.arguments().at(1).toString().toUtf8().size() <= 65536);
        QVERIFY2(reply.arguments().at(1).toString().contains(QStringLiteral("[output truncated]")),
                 qPrintable(reply.arguments().at(2).toString() + reply.arguments().at(3).toString()));
        QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("limit")));
    }
    void truncateUnicodeStderr()
    {
        const QDBusMessage reply = run(QStringLiteral("import sys\nsys.stderr.write('\\u042f' * 100000)"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QVERIFY(reply.arguments().at(2).toString().toUtf8().size() <= 65536);
        QVERIFY(reply.arguments().at(2).toString().contains(QStringLiteral("[output truncated]")));
    }
    void denyNetworkAndChildren()
    {
        const QDBusMessage reply = run(QStringLiteral(
            "import socket, subprocess\n"
            "for f in (lambda: socket.socket(), lambda: subprocess.run(['/bin/true'])):\n"
            " try: f()\n"
            " except OSError: print('denied')\n"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QCOMPARE(reply.arguments().at(1).toString().count(QStringLiteral("denied")), 2);
    }
    void allowThreads()
    {
        const QDBusMessage reply = run(QStringLiteral(
            "import threading\n"
            "t = threading.Thread(target=lambda: print('thread ran'))\n"
            "t.start()\n"
            "t.join()\n"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QVERIFY2(reply.arguments().at(0).toBool(), qPrintable(reply.arguments().at(3).toString()));
        QCOMPARE(reply.arguments().at(1).toString(), QStringLiteral("thread ran\n"));
    }
    void timeout()
    {
        const QDBusMessage reply = run(QStringLiteral("while True: pass"));
        QCOMPARE(reply.signature(), QStringLiteral("bsss"));
        QVERIFY(reply.arguments().at(3).toString().contains(QStringLiteral("timed out")));
    }
private:
    QDBusMessage run(const QString &source)
    {
        QDBusMessage request = QDBusMessage::createMethodCall(
                    QStringLiteral("ru.abedul.python"), QStringLiteral("/ru/abedul/python"),
                    QStringLiteral("ru.abedul.python"), QStringLiteral("Run"));
        request << source;
        QDBusPendingCallWatcher watcher(m_client.asyncCall(request, 25000));
        QSignalSpy spy(&watcher, &QDBusPendingCallWatcher::finished);
        if (!watcher.isFinished())
            spy.wait(25000);
        return watcher.reply();
    }
    QDBusMessage runWithPlots(const QString &source)
    {
        QDBusMessage request = QDBusMessage::createMethodCall(
                    QStringLiteral("ru.abedul.python"), QStringLiteral("/ru/abedul/python"),
                    QStringLiteral("ru.abedul.python"), QStringLiteral("RunWithPlots"));
        request << source;
        QDBusPendingCallWatcher watcher(m_client.asyncCall(request, 25000));
        QSignalSpy spy(&watcher, &QDBusPendingCallWatcher::finished);
        if (!watcher.isFinished())
            spy.wait(25000);
        return watcher.reply();
    }
    QTemporaryDir m_home;
    QDBusConnection m_bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                          QStringLiteral("test-service"));
    QDBusConnection m_client = QDBusConnection::sessionBus();
    QDBusConnection m_pythonClient = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                                   QStringLiteral("test-python-client"));
    QObject m_identityObject, m_object;
    Identity *m_identity = nullptr;
    PythonService *m_service = nullptr;
};

QTEST_GUILESS_MAIN(ServiceTests)
#include "service_tests.moc"
