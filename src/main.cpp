#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QtQml>
#include <QScopedPointer>
#include <QLocale>
#include <QTranslator>
#include <QJsonObject>
#include <QDebug>
#include <QSysInfo>
#include <RuntimeManager/RuntimeDispatcher>
#include <auroraapp.h>
#include <webenginecontext.h>

#include "overleafclient.h"
#include "draftstore.h"
#include "latexhighlighter.h"
#include "pdfgeometry.h"
#include "doubletapmonitor.h"
#include "completionkeyfilter.h"
#include "openrouterclient.h"
#include "wolframalphaclient.h"
#include "reversoclient.h"
#include "doiclient.h"
#include "localprojects.h"
#include "localprojectclient.h"
#include "tinytexclient.h"
#include "typstclient.h"
#include "pythonclient.h"
#include "openrequestqueue.h"
#include "plugininstaller.h"

int main(int argc, char **argv)
{
    QGuiApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QScopedPointer<QGuiApplication> application(Aurora::Application::application(argc, argv));
    application->setOrganizationName(QStringLiteral("ru.abedul"));
    application->setApplicationName(QStringLiteral("abedul"));
    application->setApplicationDisplayName(QStringLiteral("Abedul"));
    application->setApplicationVersion(QStringLiteral(ABEDUL_VERSION));
    QTranslator translator;
    const QLocale locale = QLocale::system();
    if (locale.language() == QLocale::Russian) {
        const QString translations = Aurora::Application::pathTo(QStringLiteral("translations")).toLocalFile();
        if (translator.load(locale, QStringLiteral("Abedul"), QStringLiteral("_"), translations))
            application->installTranslator(&translator);
        else
            qWarning("Could not load Russian application translations");
    }
    qmlRegisterType<LatexHighlighter>("Abedul", 1, 0, "LatexHighlighter");
    qmlRegisterType<PdfGeometry>("Abedul", 1, 0, "PdfGeometry");
    qmlRegisterType<DoubleTapMonitor>("Abedul", 1, 0, "DoubleTapMonitor");
    qmlRegisterType<MouseSelectionMonitor>("Abedul", 1, 0, "MouseSelectionMonitor");
    qmlRegisterType<CompletionKeyFilter>("Abedul", 1, 0, "CompletionKeyFilter");
    qmlRegisterType<OpenRouterClient>("Abedul", 1, 0, "OpenRouterClient");
    qmlRegisterType<WolframAlphaClient>("Abedul", 1, 0, "WolframAlphaClient");
    qmlRegisterType<ReversoClient>("Abedul", 1, 0, "ReversoClient");
    qmlRegisterType<DoiClient>("Abedul", 1, 0, "DoiClient");

    OverleafClient client;
    LocalProjects localProjects(Aurora::Application::organizationPathTo(
                                    QStringLiteral("tinytex/manifest.json")).toLocalFile());
    TinyTeXClient tinyTeX(&localProjects);
    TypstClient typst(&localProjects);
    PythonClient python(Aurora::Application::organizationPathTo(
                            QStringLiteral("python/manifest.json")).toLocalFile());
    const QString cpu = QSysInfo::buildCpuArchitecture();
    const QString packageArch = cpu == QStringLiteral("arm64") || cpu == QStringLiteral("aarch64")
            ? QStringLiteral("aarch64")
            : cpu == QStringLiteral("arm") || cpu == QStringLiteral("armv7l")
              ? QStringLiteral("armv7hl") : QString();
    PluginInstaller pluginInstaller(QStringLiteral(ABEDUL_VERSION),
                                    QStringLiteral(ABEDUL_PACKAGE_RELEASE), packageArch);
    LocalProjectClient localProjectClient(&localProjects, &tinyTeX);
    localProjectClient.setTypstClient(&typst);
    OpenRequestQueue openRequests;
    auto *dispatcher = RuntimeManager::RuntimeDispatcher::instance();
    dispatcher->registerIntent(QStringLiteral("OpenURI"),
                               [&openRequests](const QJsonObject &params,
                                               const RuntimeManager::RuntimeDispatcher::HandlerCb &reply) {
        openRequests.enqueue(params.value(QStringLiteral("uri")).toString());
        reply(QJsonObject());
    });
    const RuntimeManager::Error serviceError = dispatcher->startService();
    if (serviceError) {
        qWarning() << "Could not start OpenURI service:" << serviceError.message();
        openRequests.setServiceError(serviceError.message());
    }
    const QStringList arguments = application->arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        if (!arguments.at(i).startsWith(QLatin1Char('-')))
            openRequests.enqueue(arguments.at(i));
    }
    QObject::connect(&client, &OverleafClient::localArchiveDownloaded, &localProjects,
                     [&localProjects](const QString &server, const QString &userId,
                                      const QString &projectId, const QString &name,
                                      const QString &path, bool overwrite) {
        localProjects.importServerArchive(server, userId, projectId, name, path, overwrite);
    });
    DraftStore drafts;
    DraftStore localDrafts;
    localDrafts.setAccount(QStringLiteral("abedul-local"), QStringLiteral("device"));
    drafts.setAccount(QString(), QString());
    QObject::connect(&client, &OverleafClient::accountChanged, &drafts, [&]() {
        drafts.setAccount(client.server(), client.userId());
    });
    QScopedPointer<QQuickView> view(Aurora::Application::createView());
    view->engine()->addImportPath(Aurora::Application::pathTo(QString()).toLocalFile());
    Aurora::WebView::WebEngineContext::InitBrowser(argc, argv, {"--default-encoding=UTF-8"});
    view->rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    view->rootContext()->setContextProperty(QStringLiteral("localProjects"), &localProjects);
    view->rootContext()->setContextProperty(QStringLiteral("openRequests"), &openRequests);
    view->rootContext()->setContextProperty(QStringLiteral("tinyTeX"), &tinyTeX);
    view->rootContext()->setContextProperty(QStringLiteral("typst"), &typst);
    view->rootContext()->setContextProperty(QStringLiteral("pythonClient"), &python);
    view->rootContext()->setContextProperty(QStringLiteral("pluginInstaller"), &pluginInstaller);
    view->rootContext()->setContextProperty(QStringLiteral("localProjectClient"), &localProjectClient);
    view->rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &localDrafts);
    view->rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    view->rootContext()->setContextProperty(QStringLiteral("appVersion"), application->applicationVersion());
    view->setSource(Aurora::Application::pathTo(QStringLiteral("qml/OverleafClient.qml")));
    view->show();
    return application->exec();
}
