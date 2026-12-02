#include "../src/pythonclient.h"

#include <QFile>
#include <QDir>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class FakePythonService : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "ru.abedul.python")
public:
    explicit FakePythonService(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    bool oversized = false;
    bool invalidPlot = false;
public slots:
    QString Probe() const
    {
        return QStringLiteral("{\"protocol\":1,\"ready\":true,\"reason\":\"\"}");
    }
    bool Run(const QString &, QString &out, QString &err, QString &error)
    {
        out = oversized ? QString(65537, QLatin1Char('a')) : QStringLiteral("output");
        err = QStringLiteral("traceback");
        error = QStringLiteral("Python exited with code 1");
        return false;
    }
    bool RunWithPlots(const QString &, QString &out, QString &err, QString &error,
                      QStringList &plots, bool &executed)
    {
        out = oversized ? QString(65537, QLatin1Char('a')) : QStringLiteral("output");
        err = QStringLiteral("traceback");
        error = QStringLiteral("Python exited with code 1");
        plots = invalidPlot
                ? QStringList{QStringLiteral("not-base64")}
                : QStringList{QStringLiteral("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/YQAAAABJRU5ErkJggg==")};
        executed = true;
        return false;
    }
};

class PythonClientTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(QDBusConnection::sessionBus().registerService(QStringLiteral("ru.abedul.python")));
        m_service = new FakePythonService(&m_object);
        QVERIFY(QDBusConnection::sessionBus().registerObject(
                    QStringLiteral("/ru/abedul/python"), &m_object, QDBusConnection::ExportAdaptors));
        QVERIFY(m_directory.isValid());
        QFile manifest(QDir(m_directory.path()).filePath(QStringLiteral("manifest.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write("{\"id\":\"ru.abedul.python\",\"protocol\":1}");
    }
    void missingPlugin()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        PythonClient client(QDir(directory.path()).filePath(QStringLiteral("manifest.json")));
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QStringLiteral("print(1)"));
        QCOMPARE(finished.count(), 1);
        QVERIFY(finished.at(0).at(2).toString().contains(QStringLiteral("not installed")));
        QVERIFY(!client.busy());
    }

    void invalidManifest()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile manifest(QDir(directory.path()).filePath(QStringLiteral("manifest.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write("{\"id\":\"ru.abedul.python\",\"protocol\":2}");
        manifest.close();
        PythonClient client(manifest.fileName());
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QStringLiteral("print(1)"));
        QCOMPARE(finished.count(), 1);
        QVERIFY(finished.at(0).at(2).toString().contains(QStringLiteral("invalid")));
    }

    void boundedSource()
    {
        PythonClient client{QString()};
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QString(131073, QChar(0x0410)));
        QCOMPARE(finished.count(), 1);
        QVERIFY(finished.at(0).at(2).toString().contains(QStringLiteral("256 KiB")));
        client.run(QString(QChar::Null));
        QCOMPARE(finished.count(), 2);
        QVERIFY(finished.at(1).at(2).toString().contains(QStringLiteral("null character")));
    }
    void runAndValidateResponse()
    {
        PythonClient client(QDir(m_directory.path()).filePath(QStringLiteral("manifest.json")));
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QStringLiteral("raise ValueError()"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("output"));
        QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("traceback"));
        QVERIFY(finished.at(0).at(2).toString().contains(QStringLiteral("code 1")));
        QCOMPARE(finished.at(0).at(3).toStringList().size(), 1);
        QVERIFY(finished.at(0).at(3).toStringList().first().startsWith(QStringLiteral("data:image/png;base64,")));
        QVERIFY(finished.at(0).at(4).toBool());
        m_service->oversized = true;
        client.run(QStringLiteral("print(1)"));
        QTRY_COMPARE(finished.count(), 2);
        QVERIFY(finished.at(1).at(2).toString().contains(QStringLiteral("invalid response")));
        m_service->oversized = false;
        m_service->invalidPlot = true;
        client.run(QStringLiteral("print(1)"));
        QTRY_COMPARE(finished.count(), 3);
        QVERIFY(finished.at(2).at(2).toString().contains(QStringLiteral("invalid response")));
    }
    void invalidatePending()
    {
        PythonClient client(QDir(m_directory.path()).filePath(QStringLiteral("manifest.json")));
        QSignalSpy finished(&client, &PythonClient::finished);
        client.run(QStringLiteral("print(1)"));
        client.invalidate();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(finished.count(), 0);
    }
private:
    QTemporaryDir m_directory;
    QObject m_object;
    FakePythonService *m_service = nullptr;
};

QTEST_GUILESS_MAIN(PythonClientTests)
#include "pythonclient_tests.moc"
