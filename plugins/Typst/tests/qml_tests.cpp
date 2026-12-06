#include <QQuickItem>
#include <QQuickView>
#include <QQmlContext>
#include <QTest>

class CacheControllerMock : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(qint64 cacheSize READ cacheSize NOTIFY cacheSizeChanged)
    Q_PROPERTY(bool sizeLoading READ sizeLoading NOTIFY cacheSizeChanged)
public:
    explicit CacheControllerMock(bool isBusy = false) : m_busy(isBusy) {}
    bool busy() const { return m_busy; }
    qint64 cacheSize() const { return 2048; }
    bool sizeLoading() const { return false; }
    Q_INVOKABLE void refreshSize() { ++refreshCalls; }
    void setBusy(bool isBusy) { m_busy = isBusy; emit busyChanged(); }
    Q_INVOKABLE void clear() { ++clearCalls; }
    void finishClear() { emit finished(true, QString(), 1234); }
    int clearCalls = 0;
    int refreshCalls = 0;

signals:
    void busyChanged();
    void cacheSizeChanged();
    void finished(bool ok, const QString &error, quint64 bytesFreed);

private:
    bool m_busy;
};

class QmlTests : public QObject
{
    Q_OBJECT
private slots:
    void layout_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("portrait") << QSize(540, 960);
        QTest::newRow("landscape") << QSize(960, 540);
    }
    void layout()
    {
        QFETCH(QSize, size);
        const QString qml = QString::fromLocal8Bit(qgetenv("ABEDUL_TYPST_QML"));
        QVERIFY(!qml.isEmpty());
        CacheControllerMock cacheController;
        QQuickView view;
        view.rootContext()->setContextProperty("runtimeReady", true);
        view.rootContext()->setContextProperty("runtimeVersion", "0.15.1");
        view.rootContext()->setContextProperty("runtimeReason", "");
        view.rootContext()->setContextProperty("cacheController", &cacheController);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(size);
        view.setSource(QUrl::fromLocalFile(qml));
        QCOMPARE(view.status(), QQuickView::Ready);
        QTest::qWait(250);
        QQuickItem *page = view.rootObject()->findChild<QQuickItem *>("infoPage");
        QQuickItem *scroll = view.rootObject()->findChild<QQuickItem *>("infoScroll");
        QVERIFY(page);
        QVERIFY(scroll);
        QVERIFY(page->width() > 0);
        QVERIFY(page->height() > 0);
        const qreal contentHeight = scroll->property("contentHeight").toReal();
        QVERIFY(contentHeight > 0);
        for (const char *name : {"description", "status", "instructions", "cacheDescription", "offline"}) {
            QQuickItem *label = page->findChild<QQuickItem *>(QString::fromLatin1(name));
            QVERIFY(label);
            QVERIFY(label->width() > 0);
            QVERIFY(label->height() > 0);
            QVERIFY(label->x() >= 0);
            QVERIFY(label->x() + label->width() <= scroll->width() + 1);
            QVERIFY(label->property("paintedWidth").toReal() <= label->width() + 1);
            QVERIFY2(label->y() + label->height() <= contentHeight + 1,
                     qPrintable(QString("%1: bottom=%2 contentHeight=%3")
                         .arg(QString::fromLatin1(name)).arg(label->y() + label->height()).arg(contentHeight)));
        }
        QObject *button = page->findChild<QObject *>("clearCacheMenuItem");
        QVERIFY(button);
        QVERIFY(button->property("enabled").toBool());
        QObject *sizeLabel = page->findChild<QObject *>("cacheSize");
        QVERIFY(sizeLabel);
        QVERIFY(sizeLabel->property("text").toString().contains("2"));
        QCOMPARE(cacheController.clearCalls, 0);
        QVERIFY(QMetaObject::invokeMethod(page, "openClearCacheDialog", Qt::DirectConnection));
        QTest::qWait(250);
        QQuickItem *dialog = view.rootObject()->findChild<QQuickItem *>("clearCacheDialog");
        QVERIFY(dialog);
        QQuickItem *dialogScroll = dialog->findChild<QQuickItem *>("cacheDialogScroll");
        QQuickItem *prompt = dialog->findChild<QQuickItem *>("clearCachePrompt");
        QVERIFY(dialogScroll);
        QVERIFY(prompt);
        QVERIFY(prompt->isVisible());
        QVERIFY(prompt->width() > 0);
        QVERIFY(prompt->x() >= 0);
        QVERIFY(prompt->x() + prompt->width() <= dialogScroll->width() + 1);
        const qreal promptBottom = prompt->y() + prompt->height();
        const qreal dialogContentHeight = dialogScroll->property("contentHeight").toReal();
        QVERIFY2(promptBottom <= dialogContentHeight + 1,
                 qPrintable(QString("promptBottom=%1 contentHeight=%2")
                     .arg(promptBottom).arg(dialogContentHeight)));
        QCOMPARE(cacheController.clearCalls, 0);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QCOMPARE(cacheController.clearCalls, 0);
        QTest::qWait(250);
        QVERIFY(QMetaObject::invokeMethod(page, "openClearCacheDialog", Qt::DirectConnection));
        QTest::qWait(250);
        dialog = view.rootObject()->findChild<QQuickItem *>("clearCacheDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_COMPARE(cacheController.clearCalls, 1);
        cacheController.finishClear();
        QQuickItem *message = page->findChild<QQuickItem *>("cacheMessage");
        QVERIFY(message);
        QVERIFY(message->isVisible());
        QVERIFY(message->property("text").toString().contains("1"));
    }
    void busyDisablesClear_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("portrait") << QSize(540, 960);
        QTest::newRow("landscape") << QSize(960, 540);
    }
    void busyDisablesClear()
    {
        QFETCH(QSize, size);
        const QString qml = QString::fromLocal8Bit(qgetenv("ABEDUL_TYPST_QML"));
        QVERIFY(!qml.isEmpty());
        CacheControllerMock cacheController(true);
        QQuickView view;
        view.rootContext()->setContextProperty("runtimeReady", true);
        view.rootContext()->setContextProperty("runtimeVersion", "0.15.1");
        view.rootContext()->setContextProperty("runtimeReason", "");
        view.rootContext()->setContextProperty("cacheController", &cacheController);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(size);
        view.setSource(QUrl::fromLocalFile(qml));
        QCOMPARE(view.status(), QQuickView::Ready);
        QTest::qWait(250);
        QQuickItem *page = view.rootObject()->findChild<QQuickItem *>("infoPage");
        QVERIFY(page);
        QObject *button = page->findChild<QObject *>("clearCacheMenuItem");
        QVERIFY(button);
        QVERIFY(!button->property("enabled").toBool());
    }
};
QTEST_MAIN(QmlTests)
#include "qml_tests.moc"
