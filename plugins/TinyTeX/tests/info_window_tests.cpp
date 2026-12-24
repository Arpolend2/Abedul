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
    void backgroundAndHeader_data();
    void backgroundAndHeader();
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
    for (const char *name : {"details", "instructions"}) {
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

void InfoWindowTests::backgroundAndHeader_data()
{
    layout_data();
}

void InfoWindowTests::backgroundAndHeader()
{
    QFETCH(QSize, size);
    QCoreApplication::setApplicationVersion(QStringLiteral("test-version-42"));
    const QString qml = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_INFO_QML"));
    QVERIFY2(!qml.isEmpty(), "ABEDUL_TEST_INFO_QML must point to TinyTeX.qml");
    QQuickView view;
    FakeCacheController controller;
    view.rootContext()->setContextProperty(QStringLiteral("cacheController"), &controller);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(size);
    view.setSource(QUrl::fromLocalFile(qml));
    QCOMPARE(view.status(), QQuickView::Ready);
    QQuickItem *page = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("infoPage"));
    QVERIFY(page);
    QQuickItem *logo = page->findChild<QQuickItem *>(QStringLiteral("backgroundLogo"));
    QObject *logoImage = page->findChild<QObject *>(QStringLiteral("backgroundLogoImage"));
    QVERIFY(logo);
    QVERIFY(logoImage);
    QTRY_COMPARE(logoImage->property("status").toInt(), 1);
    QCOMPARE(logo->width(), qMin(page->width(), page->height()) / 2);
    QCOMPARE(logo->height(), logo->width());
    QVERIFY(logo->x() < 0);
    QVERIFY(logo->y() < 0);
    QQuickItem *content = page->findChild<QQuickItem *>(QStringLiteral("infoContent"));
    QQuickItem *scroll = page->findChild<QQuickItem *>(QStringLiteral("infoScroll"));
    QQuickItem *headerLine = page->findChild<QQuickItem *>(QStringLiteral("headerLine"));
    QVERIFY(content);
    QVERIFY(scroll);
    QVERIFY(headerLine);
    QCOMPARE(content->parentItem(), logo->parentItem());
    QVERIFY(scroll->property("contentHeight").toReal() >= content->y() + content->height());
    QQuickItem *header = page->findChild<QQuickItem *>(QStringLiteral("infoHeader"));
    QVERIFY(header);
    QCOMPARE(header->parentItem(), content->parentItem());
    QCOMPARE(header->y(), qreal(0));
    const qreal spacing = content->property("spacing").toReal();
    const qreal headerEnd = header->y() + header->height() + spacing;
    const qreal previousOffset = qMax(qMax(4 * headerLine->implicitHeight(),
                                           logo->y() + logo->height() + spacing),
                                      headerEnd);
    QVERIFY(qAbs(content->y() - qMax(previousOffset / qreal(1.8), headerEnd)) < 0.1);
    QVERIFY(header->property("title").toString().contains(QStringLiteral("Abedul")));
    QQuickItem *details = page->findChild<QQuickItem *>(QStringLiteral("details"));
    QVERIFY(details);
    QVERIFY(details->property("text").toString().contains(QCoreApplication::applicationVersion()));
}

QTEST_MAIN(InfoWindowTests)
#include "info_window_tests.moc"
