#include "service.h"
#include "cachecontroller.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QQmlError>
#include <QQmlContext>
#include <QQuickView>
#include <QScopedPointer>
#include <QStandardPaths>
#include <QUrl>
#include <auroraapp.h>

int main(int argc, char **argv)
{
    QScopedPointer<QGuiApplication> application(Aurora::Application::application(argc, argv));
    application->setOrganizationName(QStringLiteral("ru.abedul"));
    application->setApplicationName(QStringLiteral("tinytex"));
    application->setApplicationVersion(QStringLiteral(ABEDUL_TINYTEX_VERSION));
    const bool serviceMode = application->arguments().contains(QStringLiteral("--service"));

    qDBusRegisterMetaType<QMap<QString, QByteArray>>();
    QObject object;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical() << "Cannot connect to the session bus:" << bus.lastError().message();
        return 1;
    }
    const QString texRoot = Aurora::Application::pathTo(QStringLiteral("tinytex")).toLocalFile();
    const QString runtimeRoot = QStringLiteral(ABEDUL_TINYTEX_RUNTIME_DIR);
    auto *service = new TinyTeXService(&object, bus,
                       QDir(runtimeRoot).filePath(QStringLiteral("ru.abedul.tinytex-launcher")),
                       runtimeRoot, texRoot, QDir(runtimeRoot).filePath(QStringLiteral("pdflatex")),
                       QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                           .filePath(QStringLiteral("tex-packages")),
                       QDir(runtimeRoot).filePath(QStringLiteral("abedul-gpgv")));
    const bool ownsService = bus.registerService(QStringLiteral("ru.abedul.tinytex"));
    if (!ownsService) {
        if (serviceMode || !bus.interface()
                || !bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.tinytex"))) {
            qCritical() << "Cannot register TinyTeX D-Bus service:" << bus.lastError().message();
            return 1;
        }
    } else if (!bus.registerObject(QStringLiteral("/ru/abedul/tinytex"), &object,
                                  QDBusConnection::ExportAdaptors)) {
        qCritical() << "Cannot register TinyTeX D-Bus object:" << bus.lastError().message();
        return 1;
    }
    application->setQuitOnLastWindowClosed(false);
    QScopedPointer<CacheController> cacheController;
    QScopedPointer<QQuickView> view;
    const auto showWindow = [&cacheController, &view]() {
        if (!view) {
            cacheController.reset(new CacheController);
            view.reset(Aurora::Application::createView());
            view->rootContext()->setContextProperty(QStringLiteral("cacheController"), cacheController.data());
            view->setSource(Aurora::Application::pathTo(QStringLiteral("qml/TinyTeX.qml")));
            if (view->status() == QQuickView::Error) {
                qCritical() << "Cannot load TinyTeX information window:" << view->errors();
                view.reset();
                cacheController.reset();
                return false;
            }
        }
        view->show();
        view->raise();
        view->requestActivate();
        return true;
    };
    service->setWindowOpener(showWindow);
    if (!serviceMode && ownsService) {
        if (!showWindow())
            return 1;
    } else if (!serviceMode) {
        QDBusMessage request = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.tinytex"), QStringLiteral("/ru/abedul/tinytex"),
            QStringLiteral("ru.abedul.tinytex"), QStringLiteral("ShowWindow"));
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request, 10000), application.data());
        QGuiApplication *app = application.data();
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, app,
                         [app](QDBusPendingCallWatcher *finished) {
            const QDBusMessage result = finished->reply();
            const bool ok = result.type() == QDBusMessage::ReplyMessage
                    && result.signature() == QStringLiteral("bs")
                    && result.arguments().size() == 2 && result.arguments().at(0).toBool();
            if (!ok)
                qCritical() << "Cannot open the TinyTeX information window:" << result.errorMessage()
                            << result.arguments();
            finished->deleteLater();
            app->exit(ok ? 0 : 1);
        });
    }
    return application->exec();
}
