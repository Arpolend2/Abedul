#include "service.h"
#include <auroraapp.h>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QGuiApplication>
#include <QQuickView>
#include <QScopedPointer>
#include <QLocale>
#include <QTranslator>

#ifndef PYTHON_EXECUTABLE_PATH
#define PYTHON_EXECUTABLE_PATH "/usr/libexec/ru.abedul.python/python3.11"
#endif
#ifndef PYTHON_LAUNCHER_PATH
#define PYTHON_LAUNCHER_PATH "/usr/libexec/ru.abedul.python/python-launcher"
#endif

int main(int argc, char **argv)
{
    QScopedPointer<QGuiApplication> app(Aurora::Application::application(argc, argv));
    app->setOrganizationName(QStringLiteral("ru.abedul"));
    app->setApplicationName(QStringLiteral("python"));
    app->setApplicationVersion(QStringLiteral(ABEDUL_PYTHON_VERSION));
    QTranslator translator;
    if (QLocale::system().language() == QLocale::Russian) {
        const QString path = Aurora::Application::pathTo(QStringLiteral("translations")).toLocalFile();
        if (translator.load(QLocale::system(), QStringLiteral("AbedulPython"), QStringLiteral("_"), path))
            app->installTranslator(&translator);
        else
            qWarning("Could not load Russian Python plugin translations.");
    }
    const bool serviceMode = app->arguments().contains(QStringLiteral("--service"));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical("Cannot connect to the session bus.");
        return 1;
    }
    QObject object;
    const QString home = Aurora::Application::pathTo(QString()).toLocalFile();
    PythonService service(&object, bus, home, QStringLiteral(PYTHON_EXECUTABLE_PATH),
                          QStringLiteral(PYTHON_LAUNCHER_PATH));
    const bool ownsService = bus.registerService(QStringLiteral("ru.abedul.python"));
    if (!ownsService && (serviceMode || !bus.interface()
                         || !bus.interface()->isServiceRegistered(QStringLiteral("ru.abedul.python")))) {
        qCritical("Cannot register the Python D-Bus service.");
        return 1;
    }
    if (ownsService && !bus.registerObject(QStringLiteral("/ru/abedul/python"), &object,
                                           QDBusConnection::ExportAdaptors)) {
        qCritical("Cannot register the Python D-Bus object.");
        return 1;
    }
    app->setQuitOnLastWindowClosed(false);
    QScopedPointer<QQuickView> view;
    const auto showWindow = [&view]() {
        if (!view) {
            view.reset(Aurora::Application::createView());
            view->setSource(Aurora::Application::pathTo(QStringLiteral("qml/Python.qml")));
            if (view->status() == QQuickView::Error) {
                qCritical("Cannot load the Python plugin window.");
                view.reset();
                return false;
            }
        }
        view->show();
        view->raise();
        view->requestActivate();
        return true;
    };
    service.setWindowOpener(showWindow);
    if (!serviceMode && ownsService) {
        if (!showWindow())
            return 1;
    } else if (!serviceMode) {
        QDBusMessage request = QDBusMessage::createMethodCall(
            QStringLiteral("ru.abedul.python"), QStringLiteral("/ru/abedul/python"),
            QStringLiteral("ru.abedul.python"), QStringLiteral("ShowWindow"));
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request, 10000), app.data());
        QGuiApplication *application = app.data();
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, application,
                         [application](QDBusPendingCallWatcher *finished) {
            const QDBusMessage result = finished->reply();
            const bool ok = result.type() == QDBusMessage::ReplyMessage
                    && result.signature() == QStringLiteral("bs")
                    && result.arguments().size() == 2 && result.arguments().at(0).toBool();
            if (!ok)
                qCritical("Cannot open the Python plugin information window.");
            finished->deleteLater();
            application->exit(ok ? 0 : 1);
        });
    }
    return app->exec();
}
