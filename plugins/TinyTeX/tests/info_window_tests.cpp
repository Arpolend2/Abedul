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
    Q_PROPERTY(qint64 cacheSize READ cacheSize NOTIFY cacheSizeChanged)
    Q_PROPERTY(bool sizeLoading READ sizeLoading NOTIFY cacheSizeChanged)
public:
    bool busy() const { return false; }
    qint64 cacheSize() const { return 2048; }
    bool sizeLoading() const { return false; }
    Q_INVOKABLE void refreshSize() { ++refreshes; }
    Q_INVOKABLE void clear() { ++calls; emit finished(true, QString()); }
    int calls = 0;
    int refreshes = 0;
signals:
    void busyChanged();
    void cacheSizeChanged();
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
    QObject *menu = page->findChild<QObject *>(QStringLiteral("clearCacheMenuItem"));
    QQuickItem *sizeLabel = page->findChild<QQuickItem *>(QStringLiteral("cacheSize"));
    QVERIFY(menu);
    QVERIFY(sizeLabel);
    QVERIFY(sizeLabel->property("text").toString().contains(QStringLiteral("2")));
    QVERIFY(QMetaObject::invokeMethod(page, "openClearCacheDialog", Qt::DirectConnection));
    QTRY_VERIFY(view.rootObject()->findChild<QQuickItem *>(QStringLiteral("clearCacheDialog")));
    QQuickItem *dialog = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("clearCacheDialog"));
    QQuickItem *dialogScroll = dialog->findChild<QQuickItem *>(QStringLiteral("cacheDialogScroll"));
    QQuickItem *prompt = dialog->findChild<QQuickItem *>(QStringLiteral("clearCachePrompt"));
    QVERIFY(dialogScroll);
    QVERIFY(prompt);
    QVERIFY(prompt->width() > 0);
    QVERIFY(prompt->x() + prompt->width() <= dialogScroll->width() + 1);
    QVERIFY(dialogScroll->property("contentHeight").toReal() > prompt->height());
    QCOMPARE(controller.calls, 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QCOMPARE(controller.calls, 0);
    QTest::qWait(250);
    QVERIFY(QMetaObject::invokeMethod(page, "openClearCacheDialog", Qt::DirectConnection));
    QTest::qWait(250);
    dialog = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("clearCacheDialog"));
    QVERIFY(dialog);
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QTRY_COMPARE(controller.calls, 1);
    QVERIFY(!page->property("cacheMessage").toString().isEmpty());
}

QTEST_MAIN(InfoWindowTests)
#include "info_window_tests.moc"
