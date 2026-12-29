#include <QGuiApplication>
#include <QColor>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest>

class ProjectCreationUiTests : public QObject
{
    Q_OBJECT
private slots:
    void creation_data();
    void creation();
};

void ProjectCreationUiTests::creation_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("scenario");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (int scenario = 0; scenario < 11; ++scenario) {
            const QByteArray name = QByteArray::number(size.width()) + '-' + QByteArray::number(scenario);
            QTest::newRow(name.constData()) << size << scenario;
        }
    }
}

void ProjectCreationUiTests::creation()
{
    QFETCH(QSize, size);
    QFETCH(int, scenario);
    const bool cloud = scenario >= 4 && scenario != 7 && scenario != 9;
    const bool installed = scenario != 0;
    const bool folder = scenario == 3 || scenario == 5;
    const QString extension = scenario == 2 ? QStringLiteral(".typ") : QStringLiteral(".tex");
    QQmlEngine engine;
    QQmlComponent mocks(&engine);
    mocks.setData(R"QML(
import QtQuick 2.0
QtObject {
    property QtObject projects: QtObject {
        property bool typstInstalled: true
        property string error: ""
        property var created: []
        property var entries: []
        function localFileEntries(project, directory) { return entries }
        function localFiles(project) { return [] }
        function createLocalEntity(project, directory, name, type) {
            created = [project, directory, name, type]; return true
        }
    }
    property QtObject client: QtObject {
        property bool offline: false
        property bool sourceBusy: false
        property bool filesBusy: false
        property string sourceError: ""
        property string filesError: ""
        property string error: ""
        property string server: "https://example.test"
        property var projectFiles: []
        property string externalPath: ""
        property var created: []
        signal externalFileReady(url url)
        signal sourceSaved(string path, string text)
        signal projectFileOverwriteRequested(string path, string type, string entityId)
        signal projectFileOperationFinished(string action, string path, string type, string newPath)
        function loadProjectFiles(project) {}
        function loadProjectFileTree(project) {}
        function closeProjectFiles() {}
        function openProjectFileExternally(project, path) { externalPath = path }
        function createProjectEntity(project, directory, type, name) {
            created = [project, directory, name, type]
        }
    }
    property QtObject drafts: QtObject {
        property string error: ""
        property bool exists: false
        function loadFile(server, project, path) { return true }
    }
    property QtObject localClient: QtObject { property string sourceError: "" }
}
)QML", QUrl());
    QScopedPointer<QObject> data(mocks.create());
    QVERIFY2(data, qPrintable(mocks.errorString()));
    QObject *projects = data->property("projects").value<QObject *>();
    QObject *client = data->property("client").value<QObject *>();
    projects->setProperty("typstInstalled", installed);
    engine.rootContext()->setContextProperty("localProjects", projects);
    engine.rootContext()->setContextProperty("overleafClient", client);
    engine.rootContext()->setContextProperty("localProjectClient", data->property("localClient").value<QObject *>());
    engine.rootContext()->setContextProperty("localDraftStore", data->property("drafts").value<QObject *>());
    engine.rootContext()->setContextProperty("draftStore", data->property("drafts").value<QObject *>());
    const QString bibliographyPath = cloud ? QStringLiteral("/chapters/refs.BIB")
                                          : QStringLiteral("chapters/refs.BIB");
    if (scenario >= 6) {
        QVariantList entries{QVariantMap{{QStringLiteral("path"), bibliographyPath},
            {QStringLiteral("name"), QStringLiteral("refs.BIB")},
            {QStringLiteral("type"), cloud ? QStringLiteral("file") : QStringLiteral("doc")}}};
        if (scenario >= 9) {
            for (int index = 1; index < 40; ++index) {
                const QString name = QStringLiteral("file%1.tex").arg(index, 2, 10, QLatin1Char('0'));
                entries.append(QVariantMap{
                    {QStringLiteral("path"), (cloud ? QStringLiteral("/chapters/") : QStringLiteral("chapters/")) + name},
                    {QStringLiteral("name"), name}, {QStringLiteral("type"), QStringLiteral("doc")}});
            }
        }
        if (cloud)
            client->setProperty("projectFiles", entries);
        else
            projects->setProperty("entries", entries);
    }
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var filesPage
    property var editor: null
    initialPage: Component { Page {
        property string currentFile: "main.tex"
        property string opened: ""
        property bool allowOpen: true
        property bool dirty: false
        function saveDraft() {}
        function openProjectFile(path) { opened = path; return allowOpen }
        function fileOperationFinished(action, path, type, newPath) {}
    } }
    function openFiles(cloud) {
        editor = pageStack.currentPage
        filesPage = pageStack.push(Qt.resolvedUrl(cloud ? "ProjectFilesPage.qml" : "LocalProjectFilesPage.qml"),
            {projectId:"project",projectName:"Project",editorPage:editor,
             directory:cloud ? "/chapters" : "chapters"}, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(PROJECT_FILES_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openFiles", Q_ARG(QVariant, cloud)));
    QObject *filesPage = root->property("filesPage").value<QObject *>();
    QVERIFY(filesPage);
    auto *appBar = filesPage->findChild<QQuickItem *>(cloud ? QStringLiteral("projectFilesAppBar")
                                                           : QStringLiteral("localFilesAppBar"));
    QVERIFY(appBar);
    QCOMPARE(appBar->property("background").toBool(), false);
    auto *appBarBackground = filesPage->findChild<QQuickItem *>(QStringLiteral("filesAppBarBackground"));
    QVERIFY(appBarBackground);
    QCOMPARE(appBarBackground->opacity(), 1.0);
    QCOMPARE(appBarBackground->property("color").value<QColor>().alpha(), 255);
    QCOMPARE(appBar->property("headerText").toString(), QStringLiteral("Project"));
    const QString longName = QStringLiteral("A project with a long name that must leave the file actions accessible");
    QVERIFY(filesPage->setProperty("projectName", longName));
    QCOMPARE(appBar->property("headerText").toString(), longName);
    QObject *stack = root->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    if (scenario >= 6 && scenario <= 8) {
        QObject *editor = root->property("editor").value<QObject *>();
        QVERIFY(editor);
        if (scenario == 8)
            editor->setProperty("allowOpen", false);
        auto *list = filesPage->findChild<QQuickItem *>(cloud ? QStringLiteral("projectFileList")
                                                             : QStringLiteral("localFilesList"));
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 1);
        auto *row = qobject_cast<QQuickItem *>(list->property("currentItem").value<QObject *>());
        QVERIFY(row);
        renderControl.polishItems();
        const QPoint point = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), size).contains(point));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(editor->property("opened").toString(), bibliographyPath);
        QCOMPARE(client->property("externalPath").toString(), QString());
        if (scenario == 8)
            QCOMPARE(stack->property("currentPage").value<QObject *>(), filesPage);
        else
            QTRY_COMPARE(stack->property("currentPage").value<QObject *>(), editor);
        return;
    }
    auto *button = filesPage->findChild<QQuickItem *>(folder
            ? QStringLiteral("createProjectFolder") : QStringLiteral("createProjectFile"));
    QVERIFY(button);
    if (!folder)
        QCOMPARE(button->property("text").toString(), cloud || !installed
                 ? QStringLiteral("Create file .tex") : QStringLiteral("Create file"));
    auto *scroll = filesPage->findChild<QQuickItem *>(QStringLiteral("filesAppBarScroll"));
    QVERIFY(scroll);
    scroll->setProperty("contentX", qMax(qreal(0), button->x() + button->width() - scroll->width()));
    renderControl.polishItems();
    QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), size).contains(point));
    if (scenario >= 9) {
        auto *list = filesPage->findChild<QQuickItem *>(cloud ? QStringLiteral("projectFileList")
                                                             : QStringLiteral("localFilesList"));
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 40);
        auto *row = qobject_cast<QQuickItem *>(list->property("currentItem").value<QObject *>());
        QVERIFY(row);
        renderControl.polishItems();
        const qreal rowCenter = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).y();
        list->setProperty("contentY", list->property("contentY").toReal() + rowCenter - point.y());
        QCoreApplication::processEvents();
        renderControl.polishItems();
        QVERIFY(row->mapRectToScene(row->boundingRect()).contains(point));
    }
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
    if (!cloud && installed && !folder) {
        QCOMPARE(stack->property("currentPage").value<QObject *>(), filesPage);
        auto *choice = filesPage->findChild<QQuickItem *>(scenario == 2
                ? QStringLiteral("createTypstFile") : QStringLiteral("createTeXFile"));
        QVERIFY(choice);
        QTRY_VERIFY(choice->isVisible());
        QTest::qWait(300);
        renderControl.polishItems();
        point = choice->mapToScene(QPointF(choice->width() / 2, choice->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), size).contains(point));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
    }
    QTRY_VERIFY(stack->property("currentPage").value<QObject *>() != filesPage);
    QObject *dialog = stack->property("currentPage").value<QObject *>();
    QVERIFY(dialog);
    QCOMPARE(dialog->objectName(), QStringLiteral("projectEntityDialog"));
    QObject *name = dialog->findChild<QObject *>(QStringLiteral("newEntityName"));
    QVERIFY(name);
    QVERIFY(!dialog->property("canAccept").toBool());
    name->setProperty("text", QStringLiteral("../escape"));
    QVERIFY(!dialog->property("canAccept").toBool());
    name->setProperty("text", QStringLiteral("new"));
    QVERIFY(dialog->property("canAccept").toBool());
    QCOMPARE(dialog->property("entityName").toString(), folder ? QStringLiteral("new")
                                                             : QStringLiteral("new") + extension);
    QTRY_VERIFY(!stack->property("busy").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QObject *store = cloud ? client : projects;
    QTRY_COMPARE(store->property("created").toList().size(), 4);
    const QVariantList created = store->property("created").toList();
    QCOMPARE(created.at(0).toString(), QStringLiteral("project"));
    QCOMPARE(created.at(1).toString(), cloud ? QStringLiteral("/chapters") : QStringLiteral("chapters"));
    QCOMPARE(created.at(2).toString(), folder ? QStringLiteral("new") : QStringLiteral("new") + extension);
    QCOMPARE(created.at(3).toString(), folder ? QStringLiteral("folder") : QStringLiteral("doc"));
    QTRY_VERIFY(!stack->property("busy").toBool());
}

QTEST_MAIN(ProjectCreationUiTests)
#include "projectcreation_ui_tests.moc"
