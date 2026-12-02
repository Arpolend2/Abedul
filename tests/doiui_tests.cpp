#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QJSEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QRegularExpression>
#include <QtTest>
#include "completionkeyfilter.h"
#include "doiclient.h"
#include "doi_testnetwork.h"

static DoiTestNetwork *testNetwork = nullptr;
class InjectedDoiClient : public DoiClient
{
public:
    explicit InjectedDoiClient(QObject *parent = nullptr) : DoiClient(parent, testNetwork) {}
};

static QString block(const QString &source, const QString &marker)
{
    const int start = source.indexOf(marker);
    if (start < 0)
        return QString();
    int depth = 0;
    QChar quote;
    for (int i = source.indexOf(QLatin1Char('{'), start); i < source.size(); ++i) {
        const QChar c = source.at(i);
        if (!quote.isNull()) {
            if (c == QLatin1Char('\\'))
                ++i;
            else if (c == quote)
                quote = QChar();
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            quote = c;
        } else if (c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char('}') && --depth == 0) {
            return source.mid(start, i - start + 1);
        }
    }
    return QString();
}

static QString harness()
{
    QFile file(QStringLiteral(DOI_QML_DIR "/EditorPage.qml"));
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QString source = QString::fromUtf8(file.readAll());
    const int suggestions = source.indexOf(QStringLiteral("readonly property var latexSuggestion:"));
    const int suggestionsEnd = source.indexOf(QStringLiteral("property bool completionTabHintActive:"), suggestions);
    const int hintBinding = source.indexOf(QStringLiteral("onCompletionAvailableChanged: completionHintUpdate.restart()"));
    const int moreStart = source.indexOf(QStringLiteral("AppBarButton {\n            id: moreAction"));
    const int moreEnd = source.indexOf(QStringLiteral("            PopupMenu {"), moreStart);
    if (suggestions < 0 || suggestionsEnd < 0 || hintBinding < 0 || moreStart < 0 || moreEnd < 0)
        return QString();
    QString result = QString::fromUtf8(R"QML(
import QtQuick 2.5
import Sailfish.Silica 1.0
import Aurora.Controls 1.0
import Abedul 1.0
ApplicationWindow {
    id: root
    property var testPage
    property var activePage: pageStack.currentPage
    initialPage: Component { Page {} }
    QtObject {
        id: overleafClient
        objectName: "doiUiOverleafClient"
        property var hiddenEditorActions: []
        property var editorActionPriority: []
        property int completionHintCount: 0
        function recordCompletionHintShown() { completionHintCount += 1 }
    }
    function configureDoi(hidden, overflow) {
        overleafClient.hiddenEditorActions = hidden ? ["editorDoi"] : []
        testPage.toolbarOverflow = overflow ? ["editorDoi"] : []
    }
    @@TOGGLE@@
    function openEditor() { testPage = pageStack.push(editorPage, {}, PageStackAction.Immediate) }
    Component {
        id: editorPage
        Page {
            id: page
            allowedOrientations: Orientation.All
            property string currentFile: "references.bib"
            readonly property bool bibliographyFile: /\.bib$/i.test(currentFile)
            property bool localMode: false
            property bool initialized: true
            property bool offline: false
            property bool dirty: false
            property string doiNotice: ""
            property string actionError: ""
            property string aiSuggestion: ""
            property string aiCompletionOriginal: ""
            property string aiCompletionError: ""
            property bool wolframVisible: false
            property bool completionTabHintActive: false
            property bool completionWasAvailable: false
            property bool compactToolbarLabels: false
            property var toolbarOverflow: []
            property var editorToolbarLayout: ({
                hasHidden: overleafClient.hiddenEditorActions.length > 0, overflow: toolbarOverflow
            })
            function focusEditor() { editor._editor.forceActiveFocus() }
            @@SUGGESTIONS@@
            @@HINTBINDING@@
            @@DOI@@
            @@ACCEPT@@
            @@OPEN@@
            @@ACTIONSHOWN@@
            @@ACTIONTOOLBAR@@
            @@ACTIONMORE@@
            AppBar {
                id: editorAppBar
                width: parent.width
                @@DOIBUTTON@@
                @@MORE@@
                    PopupMenu {
                        id: moreActionsPopup
                        objectName: "editorMorePopup"
                        preferredWidth: Math.min(page.width - 2 * Theme.horizontalPageMargin, Theme.dp(420))
                        @@MENU@@
                    }
                }
            }
            Item {
                id: codePane
                y: editorAppBar.height
                width: parent.width
                height: parent.height - y
                property real contentY: 0
                TextArea {
                id: editor
                objectName: "draftEditor"
                width: parent.width
                enabled: page.initialized
                Binding { target: editor._editor; property: "readOnly"; value: page.offline }
                font.family: "monospace"
                onTextChanged: page.dirty = true
                @@HINT@@
                @@POPUP@@
                @@KEYS@@
                }
                Button {
                    objectName: "toggleDoiSetting"
                    y: parent.height - height
                    text: "Toggle DOI"
                    onClicked: root.toggleEditorAction("editorDoi")
                }
            }
            @@HINTTIMER@@
        }
    }
}
)QML");
    const QMap<QString, QString> parts{
        {QStringLiteral("@@SUGGESTIONS@@"), source.mid(suggestions, suggestionsEnd - suggestions)},
        {QStringLiteral("@@HINTBINDING@@"),
            source.mid(hintBinding, QStringLiteral("onCompletionAvailableChanged: completionHintUpdate.restart()").size())},
        {QStringLiteral("@@HINTTIMER@@"),
            block(source, QStringLiteral("Timer {\n        id: completionHintUpdate"))},
        {QStringLiteral("@@DOI@@"), block(source, QStringLiteral("DoiCompletion {"))},
        {QStringLiteral("@@ACCEPT@@"), block(source, QStringLiteral("function acceptDoiCompletion()"))},
        {QStringLiteral("@@OPEN@@"), block(source, QStringLiteral("function openDoiDialog()"))},
        {QStringLiteral("@@MORE@@"), source.mid(moreStart, moreEnd - moreStart)},
        {QStringLiteral("@@MENU@@"), block(source, QStringLiteral("PopupMenuItem {\n                    objectName: \"moreInsertDoi\""))},
        {QStringLiteral("@@HINT@@"), block(source, QStringLiteral("Text {\n                            id: completionHint"))},
        {QStringLiteral("@@POPUP@@"), block(source, QStringLiteral("Rectangle {\n                            id: completionPopup"))},
        {QStringLiteral("@@KEYS@@"), block(source, QStringLiteral("CompletionKeyFilter {"))},
        {QStringLiteral("@@DOIBUTTON@@"), block(source, QStringLiteral("AppBarButton {\n            id: doiAction"))},
        {QStringLiteral("@@ACTIONSHOWN@@"), block(source, QStringLiteral("function editorActionShown("))},
        {QStringLiteral("@@ACTIONTOOLBAR@@"), block(source, QStringLiteral("function editorActionOnToolbar("))},
        {QStringLiteral("@@ACTIONMORE@@"), block(source, QStringLiteral("function editorActionInMore("))}
    };
    for (auto it = parts.constBegin(); it != parts.constEnd(); ++it) {
        if (it.value().isEmpty())
            return QString();
        result.replace(it.key(), it.value());
    }
    QFile settings(QStringLiteral(DOI_QML_DIR "/SettingsPage.qml"));
    if (!settings.open(QIODevice::ReadOnly))
        return QString();
    const QString toggle = block(QString::fromUtf8(settings.readAll()), QStringLiteral("function toggleEditorAction("));
    if (toggle.isEmpty())
        return QString();
    result.replace(QStringLiteral("@@TOGGLE@@"), toggle);
    return result;
}

static void typeText(QQuickWindow *window, const QString &text)
{
    for (const QChar c : text) {
        const int key = c == QLatin1Char('\n') ? Qt::Key_Return : Qt::Key_unknown;
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(c));
        QCoreApplication::sendEvent(window, &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, QString(c));
        QCoreApplication::sendEvent(window, &release);
    }
}

static void click(QQuickWindow *window, QQuickRenderControl *render, QQuickItem *item)
{
    render->polishItems();
    QVERIFY(item && item->isVisible() && item->isEnabled());
    const QPoint point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    QVERIFY2(QRect(QPoint(), window->size()).contains(point), qPrintable(item->objectName()));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
}

class DoiUiTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void completion_data();
    void completion();
    void staleAndNonDoi_data();
    void staleAndNonDoi();
    void menuAndDialog_data();
    void menuAndDialog();
    void toolbarReservesMore();
    void toolbarAction_data();
    void toolbarAction();
};

void DoiUiTests::initTestCase()
{
    qmlRegisterType<InjectedDoiClient>("Abedul", 1, 0, "DoiClient");
    qmlRegisterType<CompletionKeyFilter>("Abedul", 1, 0, "CompletionKeyFilter");
    QVERIFY(!harness().isEmpty());
}

void DoiUiTests::toolbarReservesMore()
{
    QFile file(QStringLiteral(DOI_QML_DIR "/EditorPage.qml"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString declaration = block(QString::fromUtf8(file.readAll()),
                                      QStringLiteral("readonly property var editorToolbarLayout:"));
    QVERIFY(!declaration.isEmpty());
    QString setup = QStringLiteral("var page={localMode:false,offline:false,aiEnabled:true,"
        "bibliographyFile:false,editorToolbarMargins:0};"
        "var overleafClient={hiddenEditorActions:[],editorActionPriority:[]};"
        "var filesAction={implicitWidth:72};var moreAction={implicitWidth:72};");
    const QRegularExpression names(QStringLiteral("item: ([a-zA-Z]+)"));
    auto matches = names.globalMatch(declaration);
    int actions = 0;
    while (matches.hasNext()) {
        const QString name = matches.next().captured(1);
        setup += QStringLiteral("var %1={objectName:'%1',implicitWidth:72};").arg(name);
        ++actions;
    }
    // The local-only compilation log is unavailable in this online-project fixture.
    setup += QStringLiteral("var editorAppBarScroller={width:%1};").arg((actions - 1) * 72);
    const int opening = declaration.indexOf(QLatin1Char('{'));
    const QString body = declaration.mid(opening + 1, declaration.size() - opening - 2);
    QJSEngine engine;
    const QJSValue loaded = engine.evaluate(setup + QStringLiteral("function layout(){") + body + QLatin1Char('}'));
    QVERIFY2(!loaded.isError(), qPrintable(loaded.toString()));
    QCOMPARE(engine.evaluate(QStringLiteral("layout().overflow.length")).toInt(), 0);
    QCOMPARE(engine.evaluate(QStringLiteral("page.bibliographyFile=true;layout().overflow.length")).toInt(), 2);
    QCOMPARE(engine.evaluate(QStringLiteral("overleafClient.editorActionPriority=['doiAction'];"
        "layout().overflow.indexOf('doiAction')")).toInt(), -1);
    QCOMPARE(engine.evaluate(QStringLiteral("overleafClient.hiddenEditorActions=['doiAction'];"
        "layout().hasHidden")).toBool(), true);
}

void DoiUiTests::toolbarAction_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("scenario");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (int scenario = 0; scenario < 6; ++scenario) {
            const auto name = QByteArray::number(size.width()) + '-' + QByteArray::number(scenario);
            QTest::newRow(name.constData()) << size << scenario;
        }
    }
}

void DoiUiTests::toolbarAction()
{
    QFETCH(QSize, size);
    QFETCH(int, scenario);
    DoiTestNetwork network;
    testNetwork = &network;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(harness().toUtf8(), QUrl::fromLocalFile(QStringLiteral(DOI_QML_DIR "/EditorPage.qml")));
    QQuickRenderControl render;
    QQuickWindow window(&render);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openEditor"));
    QObject *page = root->property("testPage").value<QObject *>();
    auto button = page->findChild<QQuickItem *>(QStringLiteral("editorDoi"));
    auto icon = page->findChild<QQuickItem *>(QStringLiteral("editorDoiIcon"));
    auto more = page->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
    auto menu = page->findChild<QQuickItem *>(QStringLiteral("moreInsertDoi"));
    QVERIFY(button && icon && more && menu);
    button->setProperty("color", QColor(Qt::white));
    button->setProperty("highlightColor", QColor(Qt::cyan));
    QVERIFY(icon->width() <= button->width() && icon->height() <= button->height());
    if (scenario == 1) {
        auto toggle = page->findChild<QQuickItem *>(QStringLiteral("toggleDoiSetting"));
        click(&window, &render, toggle);
    } else if (scenario == 2) {
        QVERIFY(QMetaObject::invokeMethod(root, "configureDoi", Q_ARG(QVariant, false), Q_ARG(QVariant, true)));
    } else if (scenario == 3) {
        page->setProperty("currentFile", QStringLiteral("main.tex"));
    } else if (scenario == 4) {
        page->setProperty("offline", true);
    } else if (scenario == 5) {
        QVERIFY(page->setProperty("initialized", false));
        QCOMPARE(page->property("initialized").toBool(), false);
    }
    if (scenario == 1 || scenario == 2) {
        QVERIFY(!button->isVisible());
        click(&window, &render, more);
        QTRY_VERIFY(menu->isVisible());
        QTest::qWait(300);
        click(&window, &render, menu);
    } else if (scenario == 3) {
        QVERIFY(!button->isVisible());
        return;
    } else if (scenario == 5) {
        QVERIFY(!button->property("enabled").toBool());
        QVERIFY(icon->opacity() < 1);
        return;
    } else {
        QVERIFY(button->isVisible());
        render.polishItems();
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(), size).contains(point));
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(icon->property("color"), button->property("highlightColor"));
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, point);
    }
    QObject *dialog = nullptr;
    QTRY_VERIFY((dialog = root->property("activePage").value<QObject *>()) != page);
    QCOMPARE(dialog->objectName(), QStringLiteral("doiInsertDialog"));
    if (scenario == 4)
        QVERIFY(!dialog->property("editable").toBool());
}

void DoiUiTests::completion_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("local");
    QTest::addColumn<int>("hintCount");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool local : {false, true}) {
            for (int hintCount : {0, 5}) {
                const auto name = QByteArray::number(size.width()) + (local ? "-local" : "-cloud")
                        + "-hint-" + QByteArray::number(hintCount);
                QTest::newRow(name.constData()) << size << local << hintCount;
            }
        }
    }
}

void DoiUiTests::completion()
{
    QFETCH(QSize, size);
    QFETCH(bool, local);
    QFETCH(int, hintCount);
    DoiTestNetwork network;
    testNetwork = &network;
    DoiTestResponse response;
    response.body = QByteArray("@article{Doe2024,title={A {nested} title ")
                    + QByteArray(180, 'x')
                    + QByteArray("},author={Doe, Jane},year={2024}}");
    network.responses << response;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(harness().toUtf8(), QUrl::fromLocalFile(QStringLiteral(DOI_QML_DIR "/EditorPage.qml")));
    QQuickRenderControl render;
    QQuickWindow window(&render);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QObject *overleaf = root->findChild<QObject *>(QStringLiteral("doiUiOverleafClient"));
    QVERIFY(overleaf);
    QVERIFY(overleaf->setProperty("completionHintCount", hintCount));
    QVERIFY(QMetaObject::invokeMethod(root, "openEditor"));
    QObject *page = root->property("testPage").value<QObject *>();
    QVERIFY(page);
    page->setProperty("localMode", local);
    QVERIFY(QMetaObject::invokeMethod(page, "focusEditor"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *completion = page->findChild<QObject *>(QStringLiteral("editorDoiCompletion"));
    QObject *keys = page->findChild<QObject *>(QStringLiteral("latexCompletionKeyFilter"));
    QQuickItem *hint = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionHint"));
    QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionPopup"));
    QVERIFY(editor && completion && keys && hint && popup);
    const QString doi = QStringLiteral("10.4321/ui-%1-%2-%3").arg(size.width()).arg(local).arg(hintCount);
    const QString source = QStringLiteral("@book{Doe2024,title={Existing}}\n\n") + doi + QStringLiteral("  ");
    typeText(&window, source);
    QCOMPARE(editor->property("text").toString(), source);
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    QVERIFY(input->setProperty("cursorPosition", source.length() - 2));
    QTRY_VERIFY(keys->property("enabled").toBool());
    QTRY_VERIFY(hint->isVisible());
    QVERIFY(!popup->isVisible());
    QVERIFY(hint->property("text").toString().contains(QStringLiteral("Doe, Jane")));
    QVERIFY(hint->property("text").toString().contains(QStringLiteral("2024")));
    QVERIFY(hint->property("text").toString().contains(QStringLiteral("nested")));
    QTRY_COMPARE(page->property("completionTabHintActive").toBool(), hintCount < 5);
    if (hintCount < 5)
        QVERIFY(hint->property("text").toString().contains(QStringLiteral("Press Tab to accept")));
    else
        QVERIFY(!hint->property("text").toString().contains(QStringLiteral("Press Tab to accept")));
    QVERIFY(hint->property("contentWidth").toDouble() > hint->width());
    QCOMPARE(overleaf->property("completionHintCount").toInt(), qMin(hintCount + 1, 5));
    QCOMPARE(network.requests.size(), 1);
    QSignalSpy accepted(keys, SIGNAL(accepted()));
    QTest::keyClick(&window, Qt::Key_Tab);
    QCOMPARE(accepted.count(), 1);
    const QString inserted = editor->property("text").toString();
    QVERIFY(inserted.contains(QStringLiteral("@article{Doe2024_2,\n  title")));
    QVERIFY(!inserted.contains(doi));
    QVERIFY(page->property("dirty").toBool());
    QVERIFY(page->property("doiNotice").toString().contains(QStringLiteral("Doe2024_2")));
    QTest::keyClick(&window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(editor->property("text").toString(), source);
}

void DoiUiTests::staleAndNonDoi_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("scenario");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (int scenario = 0; scenario < 5; ++scenario) {
            const auto name = QByteArray::number(size.width()) + '-' + QByteArray::number(scenario);
            QTest::newRow(name.constData()) << size << scenario;
        }
    }
}

void DoiUiTests::staleAndNonDoi()
{
    QFETCH(QSize, size);
    QFETCH(int, scenario);
    DoiTestNetwork network;
    testNetwork = &network;
    DoiTestResponse response;
    response.delay = scenario == 0 ? -1 : 0;
    if (scenario == 3)
        response.status = 404;
    network.responses << response;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(harness().toUtf8(), QUrl::fromLocalFile(QStringLiteral(DOI_QML_DIR "/EditorPage.qml")));
    QQuickRenderControl render;
    QQuickWindow window(&render);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openEditor"));
    QObject *page = root->property("testPage").value<QObject *>();
    QVERIFY(QMetaObject::invokeMethod(page, "focusEditor"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *keys = page->findChild<QObject *>(QStringLiteral("latexCompletionKeyFilter"));
    const QString doi = QStringLiteral("10.4321/stale-%1-%2").arg(size.width()).arg(scenario);
    QString source = doi;
    if (scenario == 1) source = QStringLiteral("@article{x,\n  doi = {") + doi;
    if (scenario == 2 || scenario == 4) page->setProperty("currentFile", QStringLiteral("main.tex"));
    if (scenario == 4) source = QStringLiteral("\\eqn");
    typeText(&window, source);
    QCOMPARE(editor->property("text").toString(), source);
    if (scenario == 0 || scenario == 3)
        QTRY_COMPARE(network.requests.size(), 1);
    else
        QTest::qWait(650);
    if (scenario == 4) {
        QVERIFY(keys->property("enabled").toBool());
        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(editor->property("text").toString(),
                 QStringLiteral("\\begin{eqnarray}\n    \n\\end{eqnarray}"));
        QCOMPARE(network.requests.size(), 0);
        return;
    }
    QVERIFY(!keys->property("enabled").toBool());
    if (scenario == 0) {
        QObject *completion = page->findChild<QObject *>(QStringLiteral("editorDoiCompletion"));
        QVERIFY(completion->property("display").toString().isEmpty());
        typeText(&window, QStringLiteral("x"));
        QCOMPARE(network.aborted, 1);
        source += QLatin1Char('x');
        page->setProperty("currentFile", QStringLiteral("other.bib"));
    }
    if (scenario == 3) {
        QObject *completion = page->findChild<QObject *>(QStringLiteral("editorDoiCompletion"));
        QObject *client = completion->property("client").value<QObject *>();
        QVERIFY(client);
        QTRY_VERIFY(!client->property("busy").toBool());
        QVERIFY(!client->property("error").toString().isEmpty());
        QVERIFY(completion->property("display").toString().isEmpty());
        QVERIFY(!page->findChild<QQuickItem *>(QStringLiteral("latexCompletionHint"))->isVisible());
        QVERIFY(!page->findChild<QQuickItem *>(QStringLiteral("latexCompletionPopup"))->isVisible());
    }
    QSignalSpy accepted(keys, SIGNAL(accepted()));
    QTest::keyClick(&window, Qt::Key_Tab);
    QCOMPARE(accepted.count(), 0);
    QVERIFY(!editor->property("text").toString().contains(QStringLiteral("@article{Doe2024")));
    if (scenario == 1 || scenario == 2)
        QCOMPARE(network.requests.size(), 0);
}

void DoiUiTests::menuAndDialog_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("local");
    QTest::addColumn<bool>("changed");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool local : {false, true}) {
            for (bool changed : {false, true}) {
                const auto name = QByteArray::number(size.width()) + (local ? "-local" : "-cloud")
                        + (changed ? "-changed" : "-stable");
                QTest::newRow(name.constData()) << size << local << changed;
            }
        }
    }
}

void DoiUiTests::menuAndDialog()
{
    QFETCH(QSize, size);
    QFETCH(bool, local);
    QFETCH(bool, changed);
    DoiTestNetwork network;
    testNetwork = &network;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(harness().toUtf8(), QUrl::fromLocalFile(QStringLiteral(DOI_QML_DIR "/EditorPage.qml")));
    QQuickRenderControl render;
    QQuickWindow window(&render);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto root = qobject_cast<QQuickItem *>(object.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root, "openEditor"));
    QObject *page = root->property("testPage").value<QObject *>();
    page->setProperty("localMode", local);
    QVERIFY(QMetaObject::invokeMethod(page, "focusEditor"));
    const QString original = QStringLiteral("@book{Doe2024,title={Existing}}\n");
    typeText(&window, original);
    QQuickItem *more = page->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
    QQuickItem *menu = page->findChild<QQuickItem *>(QStringLiteral("moreInsertDoi"));
    QVERIFY(more && menu);
    QVERIFY(QMetaObject::invokeMethod(root, "configureDoi", Q_ARG(QVariant, true), Q_ARG(QVariant, false)));
    click(&window, &render, more);
    QTRY_VERIFY(menu->isVisible());
    QTest::qWait(300);
    click(&window, &render, menu);
    QObject *dialog = nullptr;
    QTRY_VERIFY((dialog = root->property("activePage").value<QObject *>()) != page);
    QCOMPARE(dialog->objectName(), QStringLiteral("doiInsertDialog"));
    QObject *stack = root->property("pageStack").value<QObject *>();
    QTRY_VERIFY(!stack->property("busy").toBool());
    QQuickItem *field = dialog->findChild<QQuickItem *>(QStringLiteral("doiInput"));
    QQuickItem *lookup = dialog->findChild<QQuickItem *>(QStringLiteral("doiLookup"));
    QVERIFY(field && lookup);
    click(&window, &render, field);
    typeText(&window, QStringLiteral("https://dx.doi.org/10.4321/dialog-%1-%2-%3")
             .arg(size.width()).arg(local).arg(changed));
    click(&window, &render, lookup);
    QTRY_VERIFY(dialog->property("canAccept").toBool());
    QCOMPARE(network.requests.size(), 1);
    QQuickItem *notice = dialog->findChild<QQuickItem *>(QStringLiteral("doiKeyNotice"));
    QVERIFY(notice && notice->isVisible());
    QVERIFY(notice->property("text").toString().contains(QStringLiteral("Doe2024_2")));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    if (changed)
        QVERIFY(editor->setProperty("text", original + QStringLiteral("External change")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    if (changed) {
        QCOMPARE(editor->property("text").toString(), original + QStringLiteral("External change"));
        QVERIFY(page->property("actionError").toString().contains(QStringLiteral("document changed")));
    } else {
        QTRY_VERIFY(editor->property("text").toString().contains(QStringLiteral("@article{Doe2024_2,")));
    }
    QTRY_VERIFY(!stack->property("busy").toBool());
    page->setProperty("currentFile", QStringLiteral("main.tex"));
    QVERIFY(!page->findChild<QQuickItem *>(QStringLiteral("editorDoi"))->isVisible());
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    DoiUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "doiui_tests.moc"
