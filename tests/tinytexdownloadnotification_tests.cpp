#include <QDBusConnection>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScopedPointer>
#include <QTest>

#include <cstdio>

class NotificationService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public slots:
    uint Notify(const QString &, uint replaces, const QString &, const QString &summary,
                const QString &body, const QStringList &, const QVariantMap &hints, int)
    {
        QJsonObject result;
        result.insert(QStringLiteral("replaces"), int(replaces));
        result.insert(QStringLiteral("summary"), summary);
        result.insert(QStringLiteral("body"), body);
        result.insert(QStringLiteral("preview"), hints.value(QStringLiteral("x-nemo-preview-body")).toString());
        result.insert(QStringLiteral("hasProgress"), hints.contains(QStringLiteral("x-nemo-progress")));
        result.insert(QStringLiteral("progress"), hints.value(QStringLiteral("x-nemo-progress")).toDouble());
        std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
        std::fflush(stdout);
        static uint nextId = 42;
        return replaces ? replaces : nextId++;
    }
    void CloseNotification(uint) {}
};

class FakeProgressSource : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool compiling MEMBER compiling NOTIFY statusChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY statusChanged)
public:
    bool compiling = true;
    QString error;
signals:
    void statusChanged();
    void packageProgress(const QString &state, const QString &packageName, const QString &detail,
                         qulonglong downloaded, qulonglong total);
};

class TinyTeXDownloadNotificationTests : public QObject
{
    Q_OBJECT
private slots:
    void showsBannerAndUpdatesOneNotification();
    void tracksCompilerPackageProgress();
    void tracksTypstPackageProgress();
};

static QJsonObject nextRecord(QProcess &service)
{
    QTest::qWait(200);
    if (!service.canReadLine() && !service.waitForReadyRead(5000))
        return {};
    return QJsonDocument::fromJson(service.readLine()).object();
}

void TinyTeXDownloadNotificationTests::showsBannerAndUpdatesOneNotification()
{
    QProcess service;
    service.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--service")});
    QVERIFY(service.waitForStarted());
    QVERIFY(service.waitForReadyRead(5000));
    QCOMPARE(service.readLine().trimmed(), QByteArray("ready"));

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(TINYTEX_NOTIFICATION_QML_PATH)));
    QScopedPointer<QObject> notification(component.create());
    QVERIFY2(notification, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(notification.data(), "updateDownload",
                                     Q_ARG(QVariant, QStringLiteral("Resolving packages")),
                                     Q_ARG(QVariant, -1)));
    const QJsonObject banner = nextRecord(service);
    QCOMPARE(banner.value(QStringLiteral("preview")).toString(), QStringLiteral("Resolving packages"));
    QVERIFY(!banner.value(QStringLiteral("hasProgress")).toBool());
    const QJsonObject first = nextRecord(service);
    QCOMPARE(first.value(QStringLiteral("replaces")).toInt(-1), 0);
    QCOMPARE(first.value(QStringLiteral("preview")).toString(), QString());
    QVERIFY(first.value(QStringLiteral("hasProgress")).toBool());
    QCOMPARE(first.value(QStringLiteral("progress")).toDouble(), -1.0);

    QVERIFY(QMetaObject::invokeMethod(notification.data(), "updateDownload",
                                     Q_ARG(QVariant, QStringLiteral("Downloading package")),
                                     Q_ARG(QVariant, 25)));
    QVERIFY(QMetaObject::invokeMethod(notification.data(), "updateDownload",
                                     Q_ARG(QVariant, QStringLiteral("Downloading package")),
                                     Q_ARG(QVariant, 55)));
    QTest::qWait(1200);
    const QJsonObject progress = nextRecord(service);
    QVERIFY(progress.value(QStringLiteral("replaces")).toInt() > 0);
    QCOMPARE(progress.value(QStringLiteral("progress")).toDouble(), 0.55);
    QVERIFY(progress.value(QStringLiteral("body")).toString().contains(QStringLiteral("55%")));
    QCOMPARE(progress.value(QStringLiteral("preview")).toString(), QString());

    QVERIFY(QMetaObject::invokeMethod(notification.data(), "finishDownload",
                                     Q_ARG(QVariant, QStringLiteral("Finished"))));
    const QJsonObject finished = nextRecord(service);
    QCOMPARE(finished.value(QStringLiteral("replaces")).toInt(), progress.value(QStringLiteral("replaces")).toInt());
    QCOMPARE(finished.value(QStringLiteral("body")).toString(), QStringLiteral("Finished"));
    QVERIFY(!finished.value(QStringLiteral("hasProgress")).toBool());
    notification.reset();
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
}

void TinyTeXDownloadNotificationTests::tracksCompilerPackageProgress()
{
    QProcess service;
    service.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--service")});
    QVERIFY(service.waitForStarted());
    QVERIFY(service.waitForReadyRead(5000));
    QCOMPARE(service.readLine().trimmed(), QByteArray("ready"));

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(TINYTEX_NOTIFICATION_QML_PATH)));
    QScopedPointer<QObject> notification(component.create());
    QVERIFY2(notification, qPrintable(component.errorString()));
    FakeProgressSource source;
    notification->setProperty("source", QVariant::fromValue(static_cast<QObject *>(&source)));
    emit source.packageProgress(QStringLiteral("resolving"), QString(), QString(), 0, 0);
    QCOMPARE(nextRecord(service).value(QStringLiteral("preview")).toString(),
             QStringLiteral("Finding required TeX packages…"));
    QVERIFY(nextRecord(service).value(QStringLiteral("hasProgress")).toBool());
    emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("braket"),
                                QString(), 25, 100);
    QTest::qWait(1200);
    const QJsonObject download = nextRecord(service);
    QCOMPARE(download.value(QStringLiteral("progress")).toDouble(), 0.25);
    QVERIFY(download.value(QStringLiteral("body")).toString().contains(QStringLiteral("braket")));
    emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("braket"),
                                QString(), 50, 0);
    QTest::qWait(1200);
    QCOMPARE(nextRecord(service).value(QStringLiteral("progress")).toDouble(), -1.0);
    source.error = QStringLiteral("network unavailable");
    source.compiling = false;
    emit source.statusChanged();
    const QJsonObject finished = nextRecord(service);
    QVERIFY(!finished.value(QStringLiteral("hasProgress")).toBool());
    QVERIFY(finished.value(QStringLiteral("body")).toString().contains(source.error));
    QVERIFY(!notification->property("active").toBool());
    source.compiling = true;
    source.error.clear();
    emit source.packageProgress(QStringLiteral("error"), QString(), QStringLiteral("unavailable"), 0, 0);
    QVERIFY(nextRecord(service).value(QStringLiteral("preview")).toString().contains(QStringLiteral("unavailable")));
    const QJsonObject error = nextRecord(service);
    QVERIFY(!error.value(QStringLiteral("hasProgress")).toBool());
    QVERIFY(error.value(QStringLiteral("body")).toString().contains(QStringLiteral("unavailable")));
    notification.reset();
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
}

void TinyTeXDownloadNotificationTests::tracksTypstPackageProgress()
{
    QProcess service;
    service.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--service")});
    QVERIFY(service.waitForStarted());
    QVERIFY(service.waitForReadyRead(5000));
    QCOMPARE(service.readLine().trimmed(), QByteArray("ready"));
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(TINYTEX_NOTIFICATION_QML_PATH)));
    QScopedPointer<QObject> notification(component.create());
    QVERIFY2(notification, qPrintable(component.errorString()));
    FakeProgressSource source;
    notification->setProperty("source", QVariant::fromValue(static_cast<QObject *>(&source)));
    notification->setProperty("typstPackages", true);
    emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("example:1.0.0"), QString(), 0, 0);
    const QJsonObject banner = nextRecord(service);
    QVERIFY(banner.value(QStringLiteral("preview")).toString().contains(QStringLiteral("Typst")));
    QCOMPARE(nextRecord(service).value(QStringLiteral("progress")).toDouble(), -1.0);
    emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("example:1.0.0"), QString(), 25, 100);
    QTest::qWait(1200);
    QCOMPARE(nextRecord(service).value(QStringLiteral("progress")).toDouble(), 0.25);
    emit source.packageProgress(QStringLiteral("cached"), QStringLiteral("example:1.0.0"), QString(), 100, 100);
    QTest::qWait(1200);
    QVERIFY(nextRecord(service).value(QStringLiteral("body")).toString().contains(QStringLiteral("cached")));
    emit source.packageProgress(QStringLiteral("error"), QStringLiteral("example:1.0.0"),
                                QStringLiteral("network unavailable"), 0, 0);
    const QJsonObject error = nextRecord(service);
    QVERIFY(error.value(QStringLiteral("body")).toString().contains(QStringLiteral("network unavailable")));
    QVERIFY(!error.value(QStringLiteral("hasProgress")).toBool());
    notification.reset();
    service.terminate();
    QVERIFY(service.waitForFinished(5000));
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    if (argc == 2 && QByteArray(argv[1]) == "--service") {
        NotificationService service;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerService(QStringLiteral("org.freedesktop.Notifications"))
                || !bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &service,
                                       QDBusConnection::ExportAllSlots))
            return 1;
        std::puts("ready");
        std::fflush(stdout);
        return application.exec();
    }
    TinyTeXDownloadNotificationTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tinytexdownloadnotification_tests.moc"
