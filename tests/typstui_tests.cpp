#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QJSValue>
#include <QJSEngine>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QQuickRenderControl>
#include <QScopedPointer>
#include <QtTest>

class PackageProgressSource : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool compiling MEMBER compiling NOTIFY statusChanged)
    Q_PROPERTY(QString projectName MEMBER projectName NOTIFY statusChanged)
public:
    bool compiling = true;
    QString projectName = QStringLiteral("project");
signals:
    void statusChanged();
    void packageProgress(const QString &state, const QString &packageName, const QString &detail,
                         qulonglong downloaded, qulonglong total);
};

class TypstUiTests : public QObject
{
    Q_OBJECT
private slots:
    void projectSections();
    void typstCompletion();
    void createProjectMenu();
    void rootComponentLoads();
    void attachedEditorIsFound();
    void compileDiagnostics();
    void compileDownloads_data();
    void compileDownloads();
    void localProjectMenu_data();
    void localProjectMenu();
};

void TypstUiTests::compileDownloads_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("typst");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool typst : {false, true}) {
            const QByteArray name = QByteArray::number(size.width()) + (typst ? "-typst" : "-tinytex");
            QTest::newRow(name.constData()) << size << typst;
        }
    }
}

void TypstUiTests::compileDownloads()
{
    QFETCH(QSize, size);
    QFETCH(bool, typst);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.5
import Sailfish.Silica 1.0
ApplicationWindow {
    initialPage: Component { Page {
        Item {
            width: parent.width > parent.height ? parent.width / 2 : parent.width
            height: parent.height
            CompileProgress { objectName: "progress" }
        }
    } }
}
)QML", QUrl::fromLocalFile(QStringLiteral(EDITOR_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setSize(size);
    auto *progress = root->findChild<QQuickItem *>(QStringLiteral("progress"));
    QVERIFY(progress);
    PackageProgressSource source;
    progress->setProperty("source", QVariant::fromValue(static_cast<QObject *>(&source)));
    progress->setProperty("projectId", source.projectName);
    progress->setProperty("compiling", true);
    progress->setProperty("typstPackages", typst);
    auto *label = progress->findChild<QQuickItem *>(QStringLiteral("compileProgressLabel"));
    auto *bytes = progress->findChild<QQuickItem *>(QStringLiteral("compileDownloadSize"));
    auto *bar = progress->findChild<QQuickItem *>(QStringLiteral("compileDownloadBar"));
    auto *busy = progress->findChild<QQuickItem *>(QStringLiteral("compileBusyIndicator"));
    QVERIFY(label && bytes && bar && busy);
    QCOMPARE(progress->property("z").toDouble(), 3.0);
    QCOMPARE(label->property("text").toString(), QStringLiteral("Compiling…"));
    const QString name = typst ? QStringLiteral("@preview/cetz:0.3.4") : QStringLiteral("braket");
    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 25, 100);
    QVERIFY(label->property("text").toString().contains(name));
    const auto megabytes = [](qint64 value) { return QLocale().toString(value / 1000000.0, 'f', 2); };
    QCOMPARE(bytes->property("text").toString(),
             QStringLiteral("%1 / %2 MB").arg(megabytes(25), megabytes(100)));
    QVERIFY(bytes->isVisible() && bar->isVisible());
    QVERIFY(progress->isVisible());
    QVERIFY(!busy->isVisible());
    QCOMPARE(bar->property("value").toDouble() / bar->property("maximumValue").toDouble(), 0.25);
    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 3178496, 21110022);
    QCOMPARE(bytes->property("text").toString(),
             QStringLiteral("%1 / %2 MB").arg(megabytes(3178496), megabytes(21110022)));
    renderControl.polishItems();
    QVERIFY(QRectF(QPointF(0, 0), size).contains(progress->mapRectToScene(progress->boundingRect())));
    QVERIFY(progress->boundingRect().contains(label->mapRectToItem(progress, label->boundingRect())));
    QVERIFY(progress->boundingRect().contains(bytes->mapRectToItem(progress, bytes->boundingRect())));

    progress->setProperty("compiling", false);
    QVERIFY(progress->isVisible());
    QVERIFY(bytes->isVisible());
    progress->setProperty("compiling", true);

    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 2000000, 0);
    QCOMPARE(bytes->property("text").toString(), QStringLiteral("%1 MB").arg(megabytes(2000000)));
    QVERIFY(!bar->isVisible() && busy->isVisible());
    emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("second-package"), QString(), 0, 200);
    QVERIFY(label->property("text").toString().contains(QStringLiteral("second-package")));
    QCOMPARE(bytes->property("text").toString(),
             QStringLiteral("%1 / %2 MB").arg(megabytes(0), megabytes(200)));
    QCOMPARE(bar->property("value").toDouble(), 0.0);
    if (!typst) {
        emit source.packageProgress(QStringLiteral("downloading"), QStringLiteral("TeX Live catalog"),
                                    QStringLiteral("texlive.tlpdb"), 10, 100);
        QVERIFY(label->property("text").toString().contains(QStringLiteral("texlive.tlpdb")));
    }
    for (const QString &state : {QStringLiteral("installing"), QStringLiteral("retrying"),
                                QStringLiteral("cached"), QStringLiteral("error")}) {
        emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 25, 100);
        emit source.packageProgress(state, name, QString(), 0, 0);
        QCOMPARE(label->property("text").toString(), QStringLiteral("Compiling…"));
        QVERIFY(!bar->isVisible() && !bytes->isVisible());
    }
    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 25, 100);
    source.compiling = false;
    emit source.statusChanged();
    QCOMPARE(label->property("text").toString(), QStringLiteral("Compiling…"));
    QVERIFY(!bytes->isVisible());
    source.compiling = true;
    source.projectName = QStringLiteral("another-project");
    emit source.statusChanged();
    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 50, 100);
    QVERIFY(!bytes->isVisible());
    progress->setProperty("projectId", source.projectName);
    emit source.packageProgress(QStringLiteral("downloading"), name, QString(), 50, 100);
    QVERIFY(bytes->isVisible());
    progress->setProperty("source", QVariant::fromValue(static_cast<QObject *>(nullptr)));
    QVERIFY(!bytes->isVisible());
    progress->setProperty("compiling", false);
    progress->setProperty("saving", true);
    QCOMPARE(label->property("text").toString(), QStringLiteral("Saving…"));
    QVERIFY(!bytes->isVisible());
    progress->setProperty("saving", false);
    QVERIFY(!progress->isVisible());
}

void TypstUiTests::attachedEditorIsFound()
{
    QDir qmlDirectory = QFileInfo(QStringLiteral(LOCAL_PROJECTS_QML_PATH)).dir();
    QVERIFY(qmlDirectory.cdUp());
    QFile source(qmlDirectory.filePath(QStringLiteral("OverleafClient.qml")));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(source.readAll());
    const int start = qml.indexOf(QStringLiteral("function saveOpenDrafts()"));
    const int end = qml.indexOf(QStringLiteral("function processExternalRequest()"), start);
    QVERIFY(start >= 0 && end > start);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QString prefix = QString::fromUtf8(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    id: root
    initialPage: Component { Page {} }
    property bool foundEditor: false
    Component { id: editor; Page {
        property bool dirty: true
        function saveDraft() { dirty = false; root.foundEditor = true }
    } }
    function check() {
        pageStack.pushAttached(editor)
        saveOpenDrafts()
    }
)QML");
    component.setData((prefix + qml.mid(start, end - start) + QStringLiteral("}\n")).toUtf8(), QUrl());
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(object.data(), "check"));
    QVERIFY(object->property("foundEditor").toBool());
}

void TypstUiTests::rootComponentLoads()
{
    QDir qmlDirectory = QFileInfo(QStringLiteral(LOCAL_PROJECTS_QML_PATH)).dir();
    QVERIFY(qmlDirectory.cdUp());
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(qmlDirectory.filePath(QStringLiteral("OverleafClient.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
}

void TypstUiTests::typstCompletion()
{
    QFile file(QStringLiteral(EDITOR_QML_PATH));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(file.readAll());
    const int start = qml.indexOf(QStringLiteral("function typstSuggestion("));
    const int end = qml.indexOf(QStringLiteral("readonly property var latexSuggestion:"), start);
    QVERIFY(start >= 0 && end > start);
    QJSEngine engine;
    const QJSValue declaration = engine.evaluate(qml.mid(start, end - start));
    QVERIFY2(!declaration.isError(), qPrintable(declaration.toString()));
    QJSValue suggest = engine.globalObject().property(QStringLiteral("typstSuggestion"));
    QVERIFY(suggest.isCallable());
    const auto completion = [&suggest](const QString &text) {
        return suggest.call(QJSValueList() << QJSValue(text) << QJSValue(text.size()));
    };
    QCOMPARE(completion(QStringLiteral("#hea")).property(QStringLiteral("completion")).toString(),
             QStringLiteral("ding"));
    QCOMPARE(completion(QStringLiteral("#le")).property(QStringLiteral("completion")).toString(),
             QStringLiteral("t"));
    QCOMPARE(completion(QStringLiteral("#ali")).property(QStringLiteral("completion")).toString(),
             QStringLiteral("gn"));
    QVERIFY(completion(QStringLiteral("# let")).isNull());
    QVERIFY(completion(QStringLiteral("// #hea")).isNull());
    QVERIFY(completion(QStringLiteral("/* comment\n#hea")).isNull());
    QVERIFY(completion(QStringLiteral("`#hea")).isNull());
    QVERIFY(completion(QStringLiteral("\"#hea")).isNull());
    QVERIFY(completion(QStringLiteral("\\#hea")).isNull());
    QVERIFY(completion(QStringLiteral("#heading")).isNull());
}

void TypstUiTests::createProjectMenu()
{
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (int scenario = 0; scenario < 4; ++scenario) {
            QQmlEngine engine;
            QQmlComponent mocks(&engine);
            mocks.setData(R"QML(
import QtQuick 2.0
QtObject {
    property QtObject projects: QtObject {
        property bool pluginInstalled: true
        property bool tinyTeXInstalled: true
        property bool typstInstalled: true
        property string error: ""
        property var projects: []
        property string createdName: ""
        property string createdType: ""
        function refresh() {}
        function createTypedProject(name, type) { createdName = name; createdType = type; return true }
    }
    property QtObject client: QtObject { property bool coverShowsProjects: false }
}
)QML", QUrl());
            QScopedPointer<QObject> data(mocks.create());
            QVERIFY2(data, qPrintable(mocks.errorString()));
            QObject *projects = data->property("projects").value<QObject *>();
            QVERIFY(projects);
            projects->setProperty("tinyTeXInstalled", scenario != 3);
            projects->setProperty("typstInstalled", scenario != 2);
            engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), projects);
            engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"),
                                                      data->property("client").value<QObject *>());
            QQmlComponent component(&engine);
            component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var projectsPage
    property var activePage: pageStack.currentPage
    initialPage: Component { Page {} }
    function openProjects() {
        projectsPage = pageStack.push(Qt.resolvedUrl("LocalProjectsPage.qml"), {}, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(LOCAL_PROJECTS_QML_PATH)));
            QQuickRenderControl renderControl;
            QQuickWindow window(&renderControl);
            window.resize(size);
            window.contentItem()->setSize(size);
            QScopedPointer<QObject> object(component.create());
            QVERIFY2(object, qPrintable(component.errorString()));
            QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
            QVERIFY(root);
            root->setParentItem(window.contentItem());
            root->setSize(size);
            QVERIFY(QMetaObject::invokeMethod(object.data(), "openProjects"));
            QObject *page = object->property("projectsPage").value<QObject *>();
            QVERIFY(page);
            QQuickItem *button = page->findChild<QQuickItem *>(QStringLiteral("createLocalProject"));
            QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("localProjectTypePopup"));
            QVERIFY(button && popup);
            QCOMPARE(popup->property("headerText").toString(), QString());
            renderControl.polishItems();
            const QPoint buttonPoint = button->mapToScene(
                        QPointF(button->width() / 2, button->height() / 2)).toPoint();
            QVERIFY(QRect(QPoint(0, 0), size).contains(buttonPoint));
            QSignalSpy clicked(button, SIGNAL(clicked(QQuickMouseEvent*)));
            QSignalSpy popupOpened(popup, SIGNAL(aboutToShow()));
            QVERIFY(clicked.isValid() && popupOpened.isValid());
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, buttonPoint);
            QCOMPARE(clicked.count(), 1);
            if (scenario < 2) {
                QCOMPARE(popupOpened.count(), 1);
                QCOMPARE(object->property("activePage").value<QObject *>(), page);
                QQuickItem *choice = page->findChild<QQuickItem *>(scenario == 0
                        ? QStringLiteral("createTeXProject") : QStringLiteral("createTypstProject"));
                QVERIFY(choice);
                QTRY_VERIFY(choice->isVisible());
                QTest::qWait(300);
                renderControl.polishItems();
                const QPoint choicePoint = choice->mapToScene(
                            QPointF(choice->width() / 2, choice->height() / 2)).toPoint();
                QVERIFY(QRect(QPoint(0, 0), size).contains(choicePoint));
                QSignalSpy chosen(choice, SIGNAL(clicked()));
                QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, choicePoint);
                QCOMPARE(chosen.count(), 1);
            } else {
                QCOMPARE(popupOpened.count(), 0);
            }
            QObject *dialog = nullptr;
            QTRY_VERIFY((dialog = object->property("activePage").value<QObject *>()) != page);
            QCOMPARE(dialog->objectName(), QStringLiteral("createLocalProjectDialog"));
            const QString type = scenario == 0 || scenario == 2 ? QStringLiteral("tex")
                                                                 : QStringLiteral("typst");
            QCOMPARE(dialog->property("projectType").toString(), type);
            QObject *input = dialog->findChild<QObject *>(QStringLiteral("localProjectName"));
            QVERIFY(input);
            QVERIFY(input->setProperty("text", QStringLiteral("Test project")));
            QObject *stack = object->property("pageStack").value<QObject *>();
            QVERIFY(stack);
            QTRY_VERIFY(!stack->property("busy").toBool());
            QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
            QTRY_COMPARE(projects->property("createdType").toString(), type);
            QCOMPARE(projects->property("createdName").toString(), QStringLiteral("Test project"));
        }
    }
}

static QQuickItem *visualChild(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name)
        return parent;
    for (QQuickItem *child : parent->childItems()) {
        if (QQuickItem *found = visualChild(child, name))
            return found;
    }
    return nullptr;
}

void TypstUiTests::localProjectMenu_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("scenario");
    QTest::newRow("portrait-delete") << QSize(600, 800) << 0;
    QTest::newRow("landscape-delete") << QSize(800, 600) << 0;
    QTest::newRow("portrait-send") << QSize(600, 800) << 1;
    QTest::newRow("landscape-send") << QSize(800, 600) << 1;
    QTest::newRow("compiling") << QSize(600, 800) << 2;
    QTest::newRow("open-draft") << QSize(600, 800) << 3;
    QTest::newRow("draft-save-fails") << QSize(600, 800) << 4;
}

void TypstUiTests::localProjectMenu()
{
    QFETCH(QSize, size);
    QFETCH(int, scenario);
    const bool send = scenario == 1;
    QQmlEngine engine;
    QQmlComponent mocks(&engine);
    mocks.setData(R"QML(
import QtQuick 2.0
QtObject {
    property QtObject projects: QtObject {
        property bool tinyTeXInstalled: true
        property bool typstInstalled: false
        property string error: ""
        property var projects: [{name:"Paper", type:"tex"}]
        property string deleted: ""
        function refresh() {}
        function deleteProject(name) { deleted = name; projects = []; return true }
        function linkedServerProjectId(name, server, user) { return "one" }
        function hasServerCopy(server, user, id) { return true }
        function serverCopyFingerprint(server, user, id) { return "fingerprint" }
        function snapshotServerCopy(server, user, id, fingerprint) { return [{path:"main.tex"}] }
        function releaseUploadSnapshot() {}
    }
    property QtObject client: QtObject {
        property bool coverShowsProjects: false
        property bool authenticated: true
        property bool offline: false
        property bool busy: false
        property bool archiveBusy: false
        property bool localUploadBusy: false
        property string localUploadError: ""
        property string server: "https://example.test"
        property string userId: "user"
        property var projects: [{id:"one", name:"Server project", trashed:false}]
        property string uploaded: ""
        signal localUploadStatusChanged()
        function uploadLocalProject(id, entries) { uploaded = id; return true }
    }
    property QtObject compiler: QtObject {
        property bool ready: true
        property bool busy: false
        property bool compiling: false
        property string projectName: ""
        property string pdfPath: ""
        property string error: ""
        function probe() {}
    }
    property QtObject drafts: QtObject { property string error: "Could not save draft" }
}
)QML", QUrl());
    QScopedPointer<QObject> data(mocks.create());
    QVERIFY2(data, qPrintable(mocks.errorString()));
    QObject *projects = data->property("projects").value<QObject *>();
    QObject *client = data->property("client").value<QObject *>();
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), projects);
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), client);
    engine.rootContext()->setContextProperty(QStringLiteral("tinyTeX"),
                                              data->property("compiler").value<QObject *>());
    engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"),
                                              data->property("drafts").value<QObject *>());
    if (scenario == 2) {
        QObject *compiler = data->property("compiler").value<QObject *>();
        compiler->setProperty("compiling", true);
        compiler->setProperty("projectName", QStringLiteral("Paper"));
    }
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    id: root
    property var projectsPage
    property int draftSaves: 0
    property bool draftSaveFails: false
    initialPage: Component { Page {} }
    Component {
        id: editor
        Page {
            property bool localMode: true
            property string projectId: "Paper"
            property bool dirty: true
            function saveDraft() { ++root.draftSaves; if (!root.draftSaveFails) dirty = false }
        }
    }
    function openProjects() {
        projectsPage = pageStack.push(Qt.resolvedUrl("LocalProjectsPage.qml"), {}, PageStackAction.Immediate)
    }
    function attachEditor() { pageStack.pushAttached(editor) }
    function hasAttachedEditor() { return !!pageStack.nextPage(projectsPage) }
}
)QML", QUrl::fromLocalFile(QStringLiteral(LOCAL_PROJECTS_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openProjects"));
    QObject *page = root->property("projectsPage").value<QObject *>();
    QVERIFY(page);
    if (scenario == 3 || scenario == 4) {
        root->setProperty("draftSaveFails", scenario == 4);
        QVERIFY(QMetaObject::invokeMethod(root, "attachEditor"));
    }
    QQuickItem *row = nullptr;
    renderControl.polishItems();
    QTRY_VERIFY((row = visualChild(qobject_cast<QQuickItem *>(page), QStringLiteral("localProject-Paper"))));
    const QPoint rowPoint = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), size).contains(rowPoint));
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, rowPoint);
    QTest::qWait(1200);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, rowPoint);
    QQuickItem *item = nullptr;
    QTRY_VERIFY((item = visualChild(qobject_cast<QQuickItem *>(page), send
                       ? QStringLiteral("sendLocalProject") : QStringLiteral("deleteLocalProject"))));
    QTRY_VERIFY(item->isVisible());
    QTest::qWait(300);
    renderControl.polishItems();
    const QPoint itemPoint = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), size).contains(itemPoint));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, itemPoint);
    if (send) {
        QObject *stack = root->property("pageStack").value<QObject *>();
        QObject *dialog = nullptr;
        QTRY_VERIFY((dialog = stack->property("currentPage").value<QObject *>()) != page);
        QCOMPARE(dialog->property("fingerprint").toString(), QStringLiteral("fingerprint"));
        QTRY_VERIFY(!stack->property("busy").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_COMPARE(client->property("uploaded").toString(), QStringLiteral("one"));
    } else if (scenario == 2) {
        QTRY_VERIFY_WITH_TIMEOUT(page->property("navigationError").toString().contains(
                                     QStringLiteral("finish compiling")), 10000);
        QVERIFY(projects->property("deleted").toString().isEmpty());
    } else if (scenario == 4) {
        QTRY_COMPARE_WITH_TIMEOUT(page->property("navigationError").toString(),
                                  QStringLiteral("Could not save draft"), 10000);
        QCOMPARE(root->property("draftSaves").toInt(), 1);
        QVERIFY(projects->property("deleted").toString().isEmpty());
    } else {
        QTRY_COMPARE_WITH_TIMEOUT(projects->property("deleted").toString(), QStringLiteral("Paper"), 10000);
        if (scenario == 3) {
            QCOMPARE(root->property("draftSaves").toInt(), 1);
            const auto hasAttached = [root]() {
                QVariant result;
                return QMetaObject::invokeMethod(root, "hasAttachedEditor", Q_RETURN_ARG(QVariant, result))
                        && result.toBool();
            };
            QTRY_VERIFY(!hasAttached());
        }
    }
}

void TypstUiTests::compileDiagnostics()
{
    QFile file(QStringLiteral(EDITOR_QML_PATH));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(file.readAll());
    const int functionsStart = qml.indexOf(QStringLiteral("function openCompilationLog()"));
    const int functionsEnd = qml.indexOf(QStringLiteral("property var attachedPdfPage:"), functionsStart);
    const int componentStart = qml.lastIndexOf(QStringLiteral("    Component {"),
                                              qml.indexOf(QStringLiteral("id: compilationLogPage")));
    const int componentEnd = qml.indexOf(QStringLiteral("\n    AppBar {"), componentStart);
    QVERIFY(functionsStart >= 0 && functionsEnd > functionsStart);
    QVERIFY(componentStart >= 0 && componentEnd > componentStart);
    const QString prefix = QString::fromUtf8(R"QML(
import QtQuick 2.5
import Sailfish.Silica 1.0
import Aurora.Controls 1.0
ApplicationWindow {
    initialPage: Component { Page {
        id: page
        allowedOrientations: Orientation.All
        property bool typstProject: true
        property bool localCompilationLogAvailable: true
        property string currentFile: "main.typ"
        property QtObject localCompiler: QtObject {
            property string log: "main.typ:2:2: error: expected expression\n" + new Array(80).join("log output\n")
            property var diagnostics: [{path:"main.typ",line:2,column:2,
                                       message:"main.typ:2:2: error: expected expression"}]
        }
        property QtObject editor: QtObject {
            property string text: input.text
            property var _editor: input
        }
        function openProjectFile(path) { return false }
        Flickable {
            id: codePane
            anchors.fill: parent
            contentHeight: input.height
            TextEdit { id: input; objectName: "diagnosticSource"; text: "one\n# let x = 1\n"; width: parent.width }
        }
)QML");
    const QString declaration = prefix + qml.mid(functionsStart, functionsEnd - functionsStart)
            + qml.mid(componentStart, componentEnd - componentStart) + QStringLiteral("} }\n}\n");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(declaration.toUtf8(), QUrl::fromLocalFile(QStringLiteral(EDITOR_QML_PATH)));
        QQuickRenderControl renderControl;
        QQuickWindow window(&renderControl);
        window.resize(size);
        window.contentItem()->setSize(size);
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *root = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(root);
        root->setParentItem(window.contentItem());
        root->setSize(size);
        QObject *stack = object->property("pageStack").value<QObject *>();
        QVERIFY(stack);
        QObject *source = stack->property("currentPage").value<QObject *>();
        QVERIFY(source);
        QVariant navigated;
        const QVariant blockedDiagnostic = QVariantMap{{"path", "other.typ"}, {"line", 1}, {"column", 1}};
        QVERIFY(QMetaObject::invokeMethod(source, "openCompileDiagnostic", Q_RETURN_ARG(QVariant, navigated),
            Q_ARG(QVariant, blockedDiagnostic)));
        QVERIFY(!navigated.toBool());
        QVERIFY(QMetaObject::invokeMethod(source, "openCompilationLog"));
        QTRY_VERIFY(!stack->property("busy").toBool());
        auto *logPage = qobject_cast<QQuickItem *>(stack->property("currentPage").value<QObject *>());
        QVERIFY(logPage && logPage != source);
        QCOMPARE(logPage->objectName(), QStringLiteral("localCompilationLogPage"));
        auto *diagnostic = visualChild(logPage, QStringLiteral("typstDiagnostic"));
        QVERIFY(diagnostic);
        renderControl.polishItems();
        const QPoint point = diagnostic->mapToScene(
                    QPointF(diagnostic->width() / 2, diagnostic->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), size).contains(point));
        auto *flickable = logPage->findChild<QQuickItem *>(QStringLiteral("localLogFlickable"));
        QVERIFY(flickable);
        QVERIFY(flickable->property("contentHeight").toReal() > flickable->height());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
        QTRY_COMPARE(stack->property("currentPage").value<QObject *>(), source);
        QCOMPARE(source->findChild<QObject *>(QStringLiteral("diagnosticSource"))
                 ->property("cursorPosition").toInt(), 5);
        QTRY_VERIFY(!stack->property("busy").toBool());
    }
}

void TypstUiTests::projectSections()
{
    QQmlEngine engine;
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    engine.rootContext()->setContextProperty(
                QStringLiteral("localProjectsQml"),
                QUrl::fromLocalFile(QStringLiteral(LOCAL_PROJECTS_QML_PATH)));
    QQmlComponent component(&engine);
    const QByteArray qml = R"QML(
import QtQuick 2.5
Item {
    property QtObject localProjects: QtObject {
        property bool pluginInstalled: true
        property bool tinyTeXInstalled: true
        property bool typstInstalled: true
        property string error: ""
        property var projects: [{name:"Alpha", type:"tex"}, {name:"Beta", type:"typst"}]
        function refresh() {}
    }
    property QtObject overleafClient: QtObject { property bool coverShowsProjects: false }
    property QtObject tinyTeX: QtObject {
        property bool ready: true
        property bool busy: false
        property bool compiling: false
        property string error: ""
        property string pdfPath: ""
        property string projectName: ""
        function probe() {}
    }
    property QtObject typst: QtObject {
        property bool ready: true
        property bool busy: false
        property bool compiling: false
        property string error: ""
        property string pdfPath: ""
        property string projectName: ""
        function probe() {}
    }
    property QtObject pageStack: QtObject {}
    Loader { anchors.fill: parent; source: localProjectsQml }
}
)QML";
    component.setData(qml, QUrl());
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setVisible(true);
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        window.resize(size);
        window.contentItem()->setSize(size);
        root->setSize(size);
        renderControl.polishItems();
        QQuickItem *page = nullptr;
        QTRY_VERIFY((page = visualChild(root, QStringLiteral("localProjectsPage"))));
        page->setVisible(true);
        QQuickItem *list = visualChild(page, QStringLiteral("localProjectsList"));
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 4);
        const QVariantList grouped = page->property("groupedProjects").value<QJSValue>().toVariant().toList();
        QCOMPARE(grouped.size(), 4);
        QVERIFY(grouped.at(0).toMap().value(QStringLiteral("header")).toBool());
        QCOMPARE(grouped.at(0).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("tex"));
        QVERIFY(grouped.at(2).toMap().value(QStringLiteral("header")).toBool());
        QCOMPARE(grouped.at(2).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("typst"));
        QVERIFY(QMetaObject::invokeMethod(list, "forceLayout"));
        for (const QString &type : {QStringLiteral("tex"), QStringLiteral("typst")}) {
            const qreal bottom = qMax(qreal(0), list->property("contentHeight").toReal() - list->height());
            QVERIFY(list->setProperty("contentY", type == QStringLiteral("tex") ? 0 : bottom));
            QCoreApplication::processEvents();
            renderControl.polishItems();
            QVERIFY(QMetaObject::invokeMethod(list, "forceLayout"));
            QQuickItem *row = nullptr;
            QTRY_VERIFY((row = visualChild(list, QStringLiteral("localSectionRow-") + type)));
            QQuickItem *header = visualChild(row, QStringLiteral("localSection-") + type);
            QVERIFY(header);
            QVERIFY(header->isVisible());
            QVERIFY(header->height() > 0);
            QCOMPARE(row->width(), list->width());
            const QPointF topLeft = header->mapToItem(page, QPointF(0, 0));
            const QPointF bottomRight = header->mapToItem(page, QPointF(header->width(), header->height()));
            QVERIFY2(topLeft.x() >= 0, qPrintable(type));
            QVERIFY2(bottomRight.x() <= page->width(), qPrintable(type));
            QCOMPARE(header->property("text").toString(),
                     type == QStringLiteral("tex") ? QStringLiteral("TeX") : QStringLiteral("Typst"));
            const qreal textWidth = header->property("paintedWidth").toReal();
            QVERIFY(textWidth > 0);
            QVERIFY(textWidth <= header->width());
        }
        QVERIFY(qAbs(list->y() + list->height() - page->height()) < 1);
    }
    QObject *projects = object->property("localProjects").value<QObject *>();
    QVERIFY(projects);
    QVERIFY(projects->setProperty("projects", QVariantList()));
    QQuickItem *page = visualChild(root, QStringLiteral("localProjectsPage"));
    QQuickItem *list = visualChild(page, QStringLiteral("localProjectsList"));
    QTRY_COMPARE(list->property("count").toInt(), 2);
    const QVariantList emptyGroups = page->property("groupedProjects").value<QJSValue>().toVariant().toList();
    QCOMPARE(emptyGroups.at(0).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("tex"));
    QCOMPARE(emptyGroups.at(1).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("typst"));
}

QTEST_MAIN(TypstUiTests)
#include "typstui_tests.moc"
