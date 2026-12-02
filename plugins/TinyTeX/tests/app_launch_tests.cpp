#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>

class PluginIdentity : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.omp.am.Identify")
public:
    explicit PluginIdentity(QObject *parent) : QDBusAbstractAdaptor(parent) {}
public slots:
    void IdentifyByBusName(const QString &, QString &exe, QString &key)
    {
        exe = QStringLiteral("/usr/bin/ru.abedul.tinytex");
        key = QStringLiteral("test-signing-key");
    }
};

class AppLaunchTests : public QObject
{
    Q_OBJECT
private slots:
    void windowUsesExistingService();
};

void AppLaunchTests::windowUsesExistingService()
{
    qRegisterMetaType<QProcess::ExitStatus>("QProcess::ExitStatus");
    const QString executable = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_APP"));
    QVERIFY2(!executable.isEmpty(), "ABEDUL_TEST_APP must point to the test application");
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.isConnected());
    QObject identityObject;
    new PluginIdentity(&identityObject);
    QVERIFY(bus.registerObject(QStringLiteral("/ru/omp/am"), &identityObject,
                               QDBusConnection::ExportAdaptors));
    QVERIFY(bus.registerService(QStringLiteral("ru.omp.am")));
    const auto probeService = [&bus]() {
        QDBusMessage probe = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
            QStringLiteral("ru.abedul.tinytex"), QStringLiteral("Probe"));
        const QDBusMessage reply = bus.call(probe, QDBus::Block, 10000);
        return reply.type() == QDBusMessage::ReplyMessage && reply.signature() == QStringLiteral("s");
    };
    QProcess service;
    service.start(executable, QStringList() << QStringLiteral("--service"));
    QVERIFY(service.waitForStarted());
    QTRY_VERIFY(bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.tinytex")));
    QVERIFY(probeService());
    for (int attempt = 0; attempt < 2; ++attempt) {
        QProcess launcher;
        QSignalSpy finished(&launcher, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished));
        launcher.start(executable);
        QVERIFY(launcher.waitForStarted());
        if (finished.isEmpty())
            QVERIFY2(finished.wait(15000), qPrintable(QString::fromUtf8(launcher.readAllStandardError())));
        QVERIFY2(launcher.exitStatus() == QProcess::NormalExit && launcher.exitCode() == 0,
                 qPrintable(QString::fromUtf8(launcher.readAllStandardError())
                            + QString::fromUtf8(service.readAllStandardError())));
        QCOMPARE(service.state(), QProcess::Running);
        QVERIFY(probeService());
    }
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
    QTRY_VERIFY(!bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.tinytex")));
    QProcess gui;
    gui.start(executable);
    QVERIFY(gui.waitForStarted());
    QTRY_VERIFY(bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.tinytex")));
    QTest::qWait(500);
    QCOMPARE(gui.state(), QProcess::Running);
    QVERIFY(probeService());
    gui.terminate();
    QVERIFY(gui.waitForFinished(5000));
}

QTEST_GUILESS_MAIN(AppLaunchTests)
#include "app_launch_tests.moc"
