#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest>

class OnboardingUiTests : public QObject
{
    Q_OBJECT
private slots:
    void coachMarks_data();
    void coachMarks();
};

void OnboardingUiTests::coachMarks_data()
{
    QTest::addColumn<QSize>("size");
    QTest::newRow("portrait") << QSize(600, 800);
    QTest::newRow("landscape") << QSize(800, 600);
}

void OnboardingUiTests::coachMarks()
{
    QFETCH(QSize, size);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
Item {
    id: harness
    width: 600; height: 800
    property alias guide: guide
    property alias scroll: scroll
    property QtObject host: QtObject { property int status: PageStatus.Active }
    property QtObject state: QtObject {
        property var seen: ({})
        property bool disabled: false
        property bool fail: false
        function onboardingSeen(key) { return !!seen[key] }
        function onboardingDisabled() { return disabled }
        function finishOnboarding(key) {
            if (fail) return false
            seen[key] = true
            return true
        }
        function disableOnboarding() {
            if (fail) return false
            disabled = true
            return true
        }
    }
    Flickable {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: height * 2
        Rectangle { id: address; objectName: "testAddress"; x: 30; y: 80; width: 100; height: 60 }
        Rectangle { id: signin; objectName: "testSignIn"; x: 160; y: scroll.height + 80; width: 100; height: 60 }
        Rectangle { id: device; x: 30; y: 250; width: 100; height: 60; visible: false }
    }
    PageOnboarding {
        id: guide
        hostPage: harness.host
        pageKey: "login"
        client: harness.state
        targets: ({
            address: { item: address, flickable: scroll },
            signIn: { item: signin, flickable: scroll },
            device: { item: device, flickable: scroll }
        })
    }
}
)QML", QUrl::fromLocalFile(QFileInfo(QStringLiteral(ONBOARDING_QML_PATH))
                           .dir().filePath(QStringLiteral("OnboardingTestHarness.qml"))));
    QQuickRenderControl renderControl;
    const bool gpuTest = qEnvironmentVariableIsSet("ABEDUL_GPU_TEST");
    QQuickWindow window(gpuTest ? nullptr : &renderControl);
    window.setColor(Qt::white);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setSize(size);
    if (gpuTest)
        window.show();
    auto *guide = root->findChild<QQuickItem *>(QStringLiteral("pageOnboarding"));
    QVERIFY(guide);
    auto *highlight = guide->findChild<QQuickItem *>(QStringLiteral("onboardingHighlight"));
    auto *callout = guide->findChild<QQuickItem *>(QStringLiteral("onboardingCallout"));
    auto *skip = guide->findChild<QQuickItem *>(QStringLiteral("onboardingSkip"));
    auto *next = guide->findChild<QQuickItem *>(QStringLiteral("onboardingDone"));
    auto *back = guide->findChild<QQuickItem *>(QStringLiteral("onboardingBack"));
    auto *disable = guide->findChild<QQuickItem *>(QStringLiteral("onboardingDisable"));
    auto *close = guide->findChild<QQuickItem *>(QStringLiteral("onboardingCloseWithoutSaving"));
    QVERIFY(highlight && callout && skip && next && back && disable && close);
    QObject *state = root->property("state").value<QObject *>();
    QObject *host = root->property("host").value<QObject *>();
    QObject *scroll = root->property("scroll").value<QObject *>();
    QVERIFY(state && host && scroll);

    QTRY_VERIFY(guide->isVisible());
    QCOMPARE(guide->property("stepIndex").toInt(), 0);
    QCOMPARE(highlight->x(), 30.0);
    QCOMPARE(highlight->y(), 80.0);
    if (gpuTest) {
        QTest::qWait(500);
        const QImage rendered = window.grabWindow();
        QVERIFY(!rendered.isNull());
        const QColor background = rendered.pixelColor(5, 5);
        const QColor target = rendered.pixelColor(45, 95);
        QVERIFY(background.red() < target.red());
        QVERIFY(target.red() > 200 && target.green() > 200 && target.blue() > 200);
    }
    QVERIFY(callout->x() >= 0 && callout->y() >= 0);
    QVERIFY(callout->x() + callout->width() <= size.width());
    QVERIFY(callout->y() + callout->height() <= size.height());
    QVariant tip;
    QVERIFY(QMetaObject::invokeMethod(guide, "arrowPoint", Q_RETURN_ARG(QVariant, tip)));
    const QVariantMap point = tip.toMap();
    QVERIFY(point.value(QStringLiteral("x")).toReal() >= highlight->x());
    QVERIFY(point.value(QStringLiteral("x")).toReal() <= highlight->x() + highlight->width());
    QVERIFY(point.value(QStringLiteral("y")).toReal() >= highlight->y());
    QVERIFY(point.value(QStringLiteral("y")).toReal() <= highlight->y() + highlight->height());
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(next, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(guide->property("stepIndex").toInt(), 1);
    QVERIFY(scroll->property("contentY").toReal() > 0);
    QVERIFY(highlight->y() >= 0 && highlight->y() + highlight->height() <= size.height());
    root->setSize(QSizeF(size.height(), size.width()));
    QVERIFY(QMetaObject::invokeMethod(guide, "refreshTarget"));
    QCOMPARE(guide->property("stepIndex").toInt(), 1);
    QVERIFY(highlight->y() >= 0 && highlight->y() + highlight->height() <= root->height());
    QVERIFY(callout->x() >= 0 && callout->x() + callout->width() <= root->width());
    QVERIFY(callout->y() >= 0 && callout->y() + callout->height() <= root->height());
    auto *signIn = root->findChild<QQuickItem *>(QStringLiteral("testSignIn"));
    QVERIFY(signIn);
    signIn->setVisible(false);
    QVERIFY(QMetaObject::invokeMethod(guide, "refreshTarget"));
    QCOMPARE(guide->property("stepIndex").toInt(), 0);
    signIn->setVisible(true);
    root->setSize(QSizeF(size));
    QVERIFY(QMetaObject::invokeMethod(next, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(guide->property("stepIndex").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(back, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(guide->property("stepIndex").toInt(), 0);
    auto *address = root->findChild<QQuickItem *>(QStringLiteral("testAddress"));
    QVERIFY(address);
    address->setVisible(false);
    signIn->setVisible(false);
    QVERIFY(QMetaObject::invokeMethod(guide, "refreshTarget"));
    QVERIFY(!guide->isVisible());
    address->setVisible(true);
    QVERIFY(QMetaObject::invokeMethod(guide, "refreshTarget"));
    QTRY_VERIFY(guide->isVisible());
    QCOMPARE(guide->property("stepIndex").toInt(), 0);
    signIn->setVisible(true);

    QVERIFY(state->setProperty("fail", true));
    QVERIFY(QMetaObject::invokeMethod(disable, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(guide->property("saveError").toBool());
    QVERIFY(close->isVisible());
    QVERIFY(QMetaObject::invokeMethod(close, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(!guide->isVisible());
    const QVariant active = host->property("status");
    QVERIFY(host->setProperty("status", -1));
    QVERIFY(host->setProperty("status", active));
    QTRY_VERIFY(guide->isVisible());
    QVERIFY(!guide->property("saveError").toBool());
    QVERIFY(state->setProperty("fail", false));
    QVERIFY(QMetaObject::invokeMethod(skip, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(!guide->isVisible());
    QVERIFY(QMetaObject::invokeMethod(guide, "updateGuide"));
    QVERIFY(!guide->isVisible());
    QVERIFY(guide->setProperty("targets", QVariantMap{
        {QStringLiteral("browser"), QVariantMap{{QStringLiteral("item"),
            QVariant::fromValue(static_cast<QObject *>(address))}}}}));
    QVERIFY(guide->setProperty("pageKey", QStringLiteral("web-login")));
    QTRY_VERIFY(guide->isVisible());
    QVERIFY(QMetaObject::invokeMethod(disable, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(state->property("disabled").toBool());
    QVERIFY(!guide->isVisible());
    QVERIFY(guide->setProperty("pageKey", QStringLiteral("login")));
    QVERIFY(QMetaObject::invokeMethod(guide, "updateGuide"));
    QVERIFY(!guide->isVisible());
}

QTEST_MAIN(OnboardingUiTests)
#include "onboardingui_tests.moc"
