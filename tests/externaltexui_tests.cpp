#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest>

class ExternalTexUiTests : public QObject
{
    Q_OBJECT
private slots:
    void destinationPage_data();
    void destinationPage();
};

void ExternalTexUiTests::destinationPage_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("installed");
    QTest::addColumn<bool>("localEditor");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool installed : {false, true}) {
            for (bool local : {false, true}) {
                const QByteArray name = QByteArray::number(size.width()) + 'x'
                        + QByteArray::number(size.height()) + (installed ? "-installed" : "-missing")
                        + (local ? "-local" : "-cloud");
                QTest::newRow(name.constData()) << size << installed << local;
            }
        }
    }
}

void ExternalTexUiTests::destinationPage()
{
    QFETCH(QSize, size);
    QFETCH(bool, installed);
    QFETCH(bool, localEditor);
    QQmlEngine engine;
    QQmlComponent mocks(&engine);
    mocks.setData(R"QML(
import QtQuick 2.0
QtObject {
    property QtObject projects: QtObject {
        property bool tinyTeXInstalled: false
        property string error: ""
    }
    property QtObject client: QtObject {
        property bool authenticated: true
        property bool offline: false
        property string server: "https://first.example"
        property string userId: "first"
        property bool externalTexProjectImportBusy: false
        property string externalTexProjectImportError: ""
        property var cachedAccounts: [
            {server:"https://second.example",userId:"second",label:"Second"},
            {server:"https://first.example",userId:"first",label:"First"}
        ]
        property string importedServer: ""
        property string importedUser: ""
        property string importedUrl: ""
        signal externalTexProjectImportConflict(string path, string type)
        signal externalTexProjectImportFinished(bool success, string projectId, string message)
        function createProjectFromExternalTex(server,user,name,url) {
            importedServer = server; importedUser = user; importedUrl = url
            return true
        }
        function resolveExternalTexProjectConflict(replace) {}
    }
}
)QML", QUrl());
    QScopedPointer<QObject> data(mocks.create());
    QVERIFY2(data, qPrintable(mocks.errorString()));
    QObject *projects = data->property("projects").value<QObject *>();
    QObject *client = data->property("client").value<QObject *>();
    QVERIFY(projects && client);
    projects->setProperty("tinyTeXInstalled", installed);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), projects);
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), client);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    id: root
    property var destination
    property bool localEditor: false
    property int releases: 0
    property QtObject editor: QtObject {
        property bool localMode: root.localEditor
        property string projectId: "open-project"
        property string projectName: "Open project"
    }
    initialPage: Component { Page {} }
    function releaseRequest() { releases += 1 }
    function openDestination() {
        destination = pageStack.push(Qt.resolvedUrl("ExternalTexPage.qml"), {
            document: {url:"file:///selected.tex", name:"selected.tex", baseName:"selected"},
            editorPage: editor, releaseRequest: root.releaseRequest
        }, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(EXTERNAL_TEX_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    object->setProperty("localEditor", localEditor);
    QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openDestination"));
    QQuickItem *page = qobject_cast<QQuickItem *>(object->property("destination").value<QObject *>());
    QVERIFY(page);
    QTRY_COMPARE(page->width(), qreal(size.width()));
    renderControl.polishItems();
    QCOMPARE(page->property("selectedAccountIndex").toInt(), 1);

    const auto item = [page](const char *name) {
        return page->findChild<QQuickItem *>(QString::fromLatin1(name));
    };
    QQuickItem *cloud = item("externalTexCloudOptions");
    QQuickItem *device = item("externalTexDeviceOptions");
    QQuickItem *scroll = item("externalTexScroll");
    QQuickItem *content = item("externalTexContent");
    QVERIFY(cloud && device && scroll && content);
    QVERIFY(cloud->width() > 0 && device->width() > 0);
    const QPointF cloudPosition = cloud->mapToItem(content, QPointF());
    const QPointF devicePosition = device->mapToItem(content, QPointF());
    QVERIFY(cloudPosition.x() >= 0 && cloudPosition.x() + cloud->width() <= content->width());
    QVERIFY(devicePosition.x() >= 0 && devicePosition.x() + device->width() <= content->width());
    if (size.width() > size.height()) {
        QCOMPARE(cloudPosition.y(), devicePosition.y());
        QVERIFY(devicePosition.x() >= cloudPosition.x() + cloud->width());
    } else {
        QCOMPARE(cloudPosition.x(), devicePosition.x());
        QVERIFY(devicePosition.y() >= cloudPosition.y() + cloud->height());
    }
    QCOMPARE(scroll->property("contentHeight").toReal(), content->height());
    for (const char *name : {"externalTexCreateCloud", "externalTexAddCloud",
                             "externalTexCreateDevice", "externalTexAddDevice",
                             "externalTexPluginInfo"}) {
        QQuickItem *control = item(name);
        QVERIFY(control);
        const bool visible = QByteArray(name) == "externalTexAddCloud" ? !localEditor
                : QByteArray(name) == "externalTexCreateDevice" ? installed
                : QByteArray(name) == "externalTexAddDevice" ? installed && localEditor
                : QByteArray(name) == "externalTexPluginInfo" ? !installed : true;
        QCOMPARE(control->isVisible(), visible);
        if (visible) {
            QVERIFY(control->width() > 0);
            const QPointF position = control->mapToItem(content, QPointF());
            QVERIFY(position.x() >= 0 && position.x() + control->width() <= content->width());
            QVERIFY(position.y() >= 0 && position.y() + control->height() <= content->height());
        }
    }
    page->setProperty("selectedAccountIndex", 0);
    QVERIFY(QMetaObject::invokeMethod(page, "createCloudProject"));
    QCOMPARE(client->property("importedServer").toString(), QStringLiteral("https://second.example"));
    QCOMPARE(client->property("importedUser").toString(), QStringLiteral("second"));
    QCOMPARE(client->property("importedUrl").toString(), QStringLiteral("file:///selected.tex"));
    QCOMPARE(client->property("server").toString(), QStringLiteral("https://first.example"));
    QVERIFY(QMetaObject::invokeMethod(page, "releaseExternalRequest"));
    QVERIFY(QMetaObject::invokeMethod(page, "releaseExternalRequest"));
    QCOMPARE(object->property("releases").toInt(), 1);
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    ExternalTexUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "externaltexui_tests.moc"
