#include <QQuickItem>
#include <QQuickView>
#include <QQmlContext>
#include <QUrl>
#include <QtTest>

class QQuickMouseEvent;

class FakeCacheController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    bool busy() const { return false; }
    Q_INVOKABLE void clear() { ++calls; emit finished(true, QString()); }
    int calls = 0;
signals:
    void busyChanged();
    void finished(bool ok, const QString &error);
};

class InfoWindowTests : public QObject
{
    Q_OBJECT

private slots:
    void layout_data();
    void layout();
};

void InfoWindowTests::layout_data()
{
    QTest::addColumn<QSize>("size");
    QTest::newRow("portrait") << QSize(540, 960);
    QTest::newRow("landscape") << QSize(960, 540);
}

void InfoWindowTests::layout()
{
    QFETCH(QSize, size);
    const QString qml = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_INFO_QML"));
    QVERIFY2(!qml.isEmpty(), "ABEDUL_TEST_INFO_QML must point to TinyTeX.qml");
    QQuickView view;
    FakeCacheController controller;
    view.rootContext()->setContextProperty(QStringLiteral("cacheController"), &controller);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(size);
    view.setSource(QUrl::fromLocalFile(qml));
    QCOMPARE(view.status(), QQuickView::Ready);
    QTest::qWait(250);

    QQuickItem *page = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("infoPage"));
    QQuickItem *scroll = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("infoScroll"));
    QObject *content = view.rootObject()->findChild<QObject *>(QStringLiteral("infoContent"));
    QVERIFY(page);
    QVERIFY(scroll);
    QVERIFY(content);
    QVERIFY(page->width() > 0);
    QVERIFY(page->height() > 0);
    QVERIFY(scroll->property("contentHeight").toReal() > 0);
    for (const char *name : {"description", "details", "instructions"}) {
        QQuickItem *label = page->findChild<QQuickItem *>(QString::fromLatin1(name));
        QVERIFY(label);
        QVERIFY(label->width() > 0);
        QVERIFY(label->height() > 0);
        QVERIFY(label->x() >= 0);
        QVERIFY(label->x() + label->width() <= scroll->width());
        QVERIFY(label->property("paintedWidth").toReal() <= label->width() + 1);
        QVERIFY(label->y() + label->height() <= scroll->property("contentHeight").toReal() + 1);
    }
    QQuickItem *controls = page->findChild<QQuickItem *>(QStringLiteral("cacheControls"));
    QObject *clearButton = page->findChild<QObject *>(QStringLiteral("clearCacheButton"));
    QObject *confirmButton = page->findChild<QObject *>(QStringLiteral("confirmClearButton"));
    QVERIFY(controls);
    QVERIFY(clearButton);
    QVERIFY(confirmButton);
    QVERIFY(controls->x() >= 0);
    QVERIFY(controls->x() + controls->width() <= scroll->width());
    QVERIFY(controls->y() + controls->height() <= scroll->property("contentHeight").toReal() + 1);
    QVERIFY(QMetaObject::invokeMethod(clearButton, "clicked",
                                     Q_ARG(QQuickMouseEvent *, static_cast<QQuickMouseEvent *>(nullptr))));
    QVERIFY(page->property("confirmingClear").toBool());
    QCoreApplication::processEvents();
    QVERIFY(controls->y() + controls->height() <= scroll->property("contentHeight").toReal() + 1);
    QVERIFY(QMetaObject::invokeMethod(confirmButton, "clicked",
                                     Q_ARG(QQuickMouseEvent *, static_cast<QQuickMouseEvent *>(nullptr))));
    QCOMPARE(controller.calls, 1);
    QVERIFY(!page->property("confirmingClear").toBool());
    QVERIFY(!page->property("cacheMessage").toString().isEmpty());
}

QTEST_MAIN(InfoWindowTests)
#include "info_window_tests.moc"
