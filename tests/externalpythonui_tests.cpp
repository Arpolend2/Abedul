#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJSEngine>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest>

class ExternalPythonUiTests : public QObject
{
    Q_OBJECT
private slots:
    void destinationPage_data();
    void destinationPage();
    void insertionScriptRunsInQt();
};

void ExternalPythonUiTests::insertionScriptRunsInQt()
{
    QDir directory = QFileInfo(QStringLiteral(EXTERNAL_PYTHON_QML_PATH)).dir();
    QVERIFY(directory.cdUp());
    QFile file(directory.filePath(QStringLiteral("PythonInsertion.js")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QString source = QString::fromUtf8(file.readAll());
    source.remove(0, source.indexOf(QLatin1Char('\n')) + 1);
    QJSEngine engine;
    QJSValue script = engine.evaluate(source);
    QVERIFY2(!script.isError(), qPrintable(script.toString()));
    QJSValue insert = engine.globalObject().property(QStringLiteral("insertBlock"));
    QVERIFY(insert.isCallable());
    QJSValue result = insert.call(QJSValueList() << QJSValue(QStringLiteral("text"))
                                  << QJSValue(2) << QJSValue(QStringLiteral("print(1)")));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
    QVERIFY(result.property(QStringLiteral("text")).toString().contains(QStringLiteral("print(1)")));
    QJSValue reference = engine.globalObject().property(QStringLiteral("insertListingReference"));
    QVERIFY(reference.isCallable());
    result = reference.call(QJSValueList() << QJSValue(QStringLiteral("text"))
                            << QJSValue(2) << QJSValue(QStringLiteral("script.py")));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
    QVERIFY(result.property(QStringLiteral("text")).toString().contains(
                QStringLiteral("\\lstinputlisting[language=Python]{\\detokenize{script.py}}")));
}

void ExternalPythonUiTests::destinationPage_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("editorAvailable");
    QTest::addColumn<bool>("localEditor");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool available : {false, true}) {
            for (bool local : {false, true}) {
                const QByteArray name = QByteArray::number(size.width()) + 'x'
                        + QByteArray::number(size.height())
                        + (available ? "-open" : "-no-editor")
                        + (local ? "-local" : "-cloud");
                QTest::newRow(name.constData()) << size << available << local;
            }
        }
    }
}

void ExternalPythonUiTests::destinationPage()
{
    QFETCH(QSize, size);
    QFETCH(bool, editorAvailable);
    QFETCH(bool, localEditor);
    QQmlEngine engine;
    QQmlComponent mocks(&engine);
    mocks.setData(R"QML(
import QtQuick 2.0
QtObject {
    property QtObject projects: QtObject {
        property string error: ""
        property var localFilesResult: [
            {path:"script.py"}, {path:"script (2).py"}
        ]
        property string importedName: ""
        function localFiles(projectId) { return localFilesResult }
        function importLocalFile(projectId, directory, url, name, overwrite) {
            importedName = name
            return true
        }
    }
    property QtObject client: QtObject { property bool offline: false }
}
)QML", QUrl());
    QScopedPointer<QObject> data(mocks.create());
    QVERIFY2(data, qPrintable(mocks.errorString()));
    QObject *projects = data->property("projects").value<QObject *>();
    QObject *client = data->property("client").value<QObject *>();
    QVERIFY(projects && client);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), projects);
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), client);

    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
import "../PythonInsertion.js" as PythonInsertion
ApplicationWindow {
    id: root
    property var destination
    property bool editorAvailable: false
    property bool localEditor: false
    property int releases: 0
    property string insertedBlock: ""
    property string insertedReference: ""
    property string editorText: "beforeAFTER"
    property int cursorPosition: 6
    property var editor
    initialPage: Component {
        Page {
            property bool localMode: root.localEditor
            property string projectId: "open-project"
            property string projectName: "Open project"
            property string currentFile: "main.tex"
            property string actionError: ""
            function canInsertPythonAtCursor() { return root.editorAvailable }
            function insertPythonBlock(source) {
                var result = PythonInsertion.insertBlock(root.editorText, root.cursorPosition, source)
                root.editorText = result.text
                root.cursorPosition = result.cursorPosition
                root.insertedBlock = source
                return true
            }
            function insertPythonListingReference(path) {
                var result = PythonInsertion.insertListingReference(root.editorText, root.cursorPosition, path)
                root.editorText = result.text
                root.cursorPosition = result.cursorPosition
                root.insertedReference = path
                return true
            }
        }
    }
    function releaseRequest() { releases += 1 }
    function openDestination() {
        editor = pageStack.currentPage
        destination = pageStack.push(Qt.resolvedUrl("ExternalPythonPage.qml"), {
            document: {
                url: "file:///script.py", name: "script.py", extension: "py",
                text: "print('hello')\n"
            },
            editorPage: editor, releaseRequest: root.releaseRequest
        }, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(EXTERNAL_PYTHON_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    object->setProperty("editorAvailable", editorAvailable);
    object->setProperty("localEditor", localEditor);
    QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openDestination"));
    QQuickItem *page = qobject_cast<QQuickItem *>(object->property("destination").value<QObject *>());
    QVERIFY(page);
    QTRY_COMPARE(page->width(), qreal(size.width()));
    QObject *editorPage = object->property("editor").value<QObject *>();
    QVERIFY(editorPage);
    renderControl.polishItems();

    const auto item = [page](const char *name) {
        return page->findChild<QQuickItem *>(QString::fromLatin1(name));
    };
    QQuickItem *scroll = item("externalPythonScroll");
    QQuickItem *content = item("externalPythonContent");
    QQuickItem *noEditor = item("externalPythonNoEditor");
    QVERIFY(scroll && content && noEditor);
    QCOMPARE(noEditor->isVisible(), !editorAvailable);
    QCOMPARE(scroll->property("contentHeight").toReal(), content->height());

    for (const char *name : {"externalPythonInsertBlock", "externalPythonAddFile"}) {
        QQuickItem *control = item(name);
        QVERIFY(control);
        QCOMPARE(control->property("enabled").toBool(), editorAvailable);
        QVERIFY(control->width() > 0);
        const QPointF position = control->mapToItem(content, QPointF());
        QVERIFY(position.x() >= 0 && position.x() + control->width() <= content->width());
        QVERIFY(position.y() >= 0 && position.y() + control->height() <= content->height());
    }

    if (editorAvailable && localEditor) {
        QQuickItem *button = item("externalPythonAddFile");
        const QPoint point = button->mapToScene(
                    QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), size).contains(point));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(projects->property("importedName").toString(), QStringLiteral("script (3).py"));
        QCOMPARE(object->property("insertedReference").toString(), QStringLiteral("script (3).py"));
        QVERIFY(object->property("editorText").toString().contains(QStringLiteral(
                    "before\n\\lstinputlisting[language=Python]{\\detokenize{script (3).py}}\nAFTER")));
        QCOMPARE(object->property("releases").toInt(), 1);
    } else if (editorAvailable) {
        QQuickItem *button = item("externalPythonInsertBlock");
        const QPoint point = button->mapToScene(
                    QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), size).contains(point));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(object->property("insertedBlock").toString(), QStringLiteral("print('hello')\n"));
        QVERIFY(object->property("editorText").toString().contains(QStringLiteral(
                    "before\n\\begin{lstlisting}[language=Python]\nprint('hello')\n\\end{lstlisting}\nAFTER")));
        QCOMPARE(object->property("releases").toInt(), 1);
    }
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    ExternalPythonUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "externalpythonui_tests.moc"
