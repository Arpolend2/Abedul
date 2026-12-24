#include "service.h"
#include "cachecontroller.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickView>
#include <QScopedPointer>
#include <auroraapp.h>

int main(int argc, char **argv)
{
    QScopedPointer<QGuiApplication> application(Aurora::Application::application(argc, argv));
    application->setOrganizationName(QStringLiteral("ru.abedul"));
    application->setApplicationName(QStringLiteral("typst"));
    application->setApplicationVersion(QStringLiteral(ABEDUL_TYPST_VERSION));
    application->setQuitOnLastWindowClosed(false);
    const bool serviceMode = application->arguments().contains(QStringLiteral("--service"));
    qDBusRegisterMetaType<QMap<QString, QByteArray>>();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical() << "Cannot connect to the session bus:" << bus.lastError().message();
        return 1;
    }
    const bool owner = bus.registerService(QStringLiteral("ru.abedul.typst"));
    if (!owner) {
        if (!bus.interface() || !bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.typst"))) {
            qCritical() << "Cannot register Typst service:" << bus.lastError().message();
            return 1;
        }
        if (serviceMode)
            return 0;
        QDBusMessage request = QDBusMessage::createMethodCall(QStringLiteral("ru.abedul.typst"),
            QStringLiteral("/ru/abedul/typst"), QStringLiteral("ru.abedul.typst"),
            QStringLiteral("ShowWindow"));
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request, 10000), application.data());
        QGuiApplication *app = application.data();
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, app,
                         [app](QDBusPendingCallWatcher *watcher) {
            const QDBusMessage reply = watcher->reply();
            const bool ok = reply.type() == QDBusMessage::ReplyMessage && reply.signature() == QStringLiteral("bs")
                && reply.arguments().size() == 2 && reply.arguments().at(0).toBool();
            if (!ok)
                qCritical() << "Cannot open Typst window:" << reply.errorMessage() << reply.arguments();
            watcher->deleteLater();
            app->exit(ok ? 0 : 1);
        });
        return application->exec();
    }
    QObject object;
    const QDir executables(QDir::cleanPath(QCoreApplication::applicationDirPath()
        + QStringLiteral("/../libexec/ru.abedul.typst")));
    auto *service = new TypstService(&object, bus,
        executables.filePath(QStringLiteral("ru.abedul.typst-launcher")),
        executables.filePath(QStringLiteral("runtime")));
    if (!bus.registerObject(QStringLiteral("/ru/abedul/typst"), &object, QDBusConnection::ExportAdaptors)) {
        qCritical() << "Cannot register Typst object:" << bus.lastError().message();
        return 1;
    }
    CacheController cacheController;
    QScopedPointer<QQuickView> view;
    const auto showWindow = [&view, service, &cacheController]() {
        if (!view) {
            view.reset(Aurora::Application::createView());
            const QJsonObject probe = QJsonDocument::fromJson(service->Probe().toUtf8()).object();
            view->rootContext()->setContextProperty(QStringLiteral("runtimeReady"), probe.value(QStringLiteral("ready")).toBool());
            view->rootContext()->setContextProperty(QStringLiteral("runtimeVersion"), probe.value(QStringLiteral("version")).toString());
            view->rootContext()->setContextProperty(QStringLiteral("runtimeReason"), probe.value(QStringLiteral("reason")).toString());
            view->rootContext()->setContextProperty(QStringLiteral("cacheController"), &cacheController);
            view->setSource(Aurora::Application::pathTo(QStringLiteral("qml/Typst.qml")));
            if (view->status() == QQuickView::Error) {
                qCritical() << "Cannot load Typst window:" << view->errors();
                view.reset();
                return false;
            }
        }
        view->show();
        view->raise();
        view->requestActivate();
        return true;
    };
    service->setWindowOpener(showWindow);
    if (!serviceMode && !showWindow())
        return 1;
    return application->exec();
}
