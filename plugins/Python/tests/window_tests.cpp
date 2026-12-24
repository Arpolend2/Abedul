#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScopedPointer>
#include <QTranslator>
#include <QtTest>

class WindowTests : public QObject
{
    Q_OBJECT
private slots:
    void orientations()
    {
        QCoreApplication::setApplicationVersion(QStringLiteral("test-version-42"));
        QQuickView view;
        QQmlComponent component(view.engine(), QUrl::fromLocalFile(
                                    QString::fromLocal8Bit(qgetenv("PYTHON_QML_PATH"))));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(root);
        root->setParentItem(view.contentItem());
        root->setVisible(true);
        for (const QSize &size : {QSize(540, 960), QSize(960, 540), QSize(320, 480), QSize(480, 320)}) {
            view.resize(size);
            root->setSize(size);
            QQuickItem *page = nullptr;
            QTRY_VERIFY((page = root->findChild<QQuickItem *>(QStringLiteral("pythonInfoPage"))));
            QQuickItem *content = page->findChild<QQuickItem *>(QStringLiteral("pythonInfoContent"));
            QQuickItem *scroll = page->findChild<QQuickItem *>(QStringLiteral("pythonInfoScroll"));
            QQuickItem *logo = page->findChild<QQuickItem *>(QStringLiteral("backgroundLogo"));
            QObject *image = page->findChild<QObject *>(QStringLiteral("backgroundLogoImage"));
            QQuickItem *header = page->findChild<QQuickItem *>(QStringLiteral("infoHeader"));
            QQuickItem *line = page->findChild<QQuickItem *>(QStringLiteral("headerLine"));
            QVERIFY(content);
            QVERIFY(scroll);
            QVERIFY(logo);
            QVERIFY(image);
            QVERIFY(header);
            QVERIFY(line);
            QTRY_VERIFY(content->width() > 0);
            QTRY_COMPARE(image->property("status").toInt(), 1);
            QCOMPARE(logo->width(), qMin(page->width(), page->height()) / 2);
            QCOMPARE(logo->height(), logo->width());
            QVERIFY(logo->x() < 0);
            QVERIFY(logo->y() < 0);
            QCOMPARE(header->y(), qreal(0));
            QCOMPARE(header->parentItem(), content->parentItem());
            const bool russian = !qgetenv("PYTHON_TEST_TRANSLATION").isEmpty();
            QCOMPARE(header->property("title").toString(),
                     russian ? QString::fromUtf8("Выполнение блоков Python в Abedul")
                             : QStringLiteral("Run Python blocks in Abedul"));
            QObject *about = page->findChild<QObject *>(QStringLiteral("aboutSection"));
            QVERIFY(about);
            QCOMPARE(about->property("text").toString(),
                     russian ? QString::fromUtf8("О плагине") : QStringLiteral("About the plugin"));
            QVERIFY(!page->findChild<QObject *>(QStringLiteral("description")));
            const qreal spacing = content->property("spacing").toReal();
            const qreal headerEnd = header->y() + header->height() + spacing;
            const qreal previousOffset = qMax(qMax(4 * line->implicitHeight(),
                                                   logo->y() + logo->height() + spacing),
                                              headerEnd);
            QVERIFY(qAbs(content->y() - qMax(previousOffset / qreal(1.8), headerEnd)) < 0.1);
            QVERIFY(content->width() <= page->width());
            QVERIFY(scroll->property("contentHeight").toReal() >= content->y() + content->height());
            for (const char *name : {"version", "instructions"}) {
                QQuickItem *label = page->findChild<QQuickItem *>(QString::fromLatin1(name));
                QVERIFY(label);
                QVERIFY(label->width() > 0);
                QVERIFY(label->x() >= 0);
                QVERIFY(label->x() + label->width() <= page->width() + 1);
                QVERIFY(label->property("paintedWidth").toReal() <= label->width() + 1);
                QVERIFY(label->height() > 0);
            }
            QObject *version = page->findChild<QObject *>(QStringLiteral("version"));
            QVERIFY(version->property("text").toString().contains(QStringLiteral("test-version-42")));
            const qreal scrollEnd = qMax(qreal(0), scroll->property("contentHeight").toReal() - scroll->height());
            scroll->setProperty("contentY", scrollEnd);
            QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - scrollEnd) < 1);
            scroll->setProperty("contentY", 0);
        }
        root->setParentItem(nullptr);
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QTranslator translator;
    const QByteArray translation = qgetenv("PYTHON_TEST_TRANSLATION");
    if (!translation.isEmpty()) {
        if (!translator.load(QString::fromLocal8Bit(translation)))
            qFatal("Could not load test translation.");
        application.installTranslator(&translator);
    }
    WindowTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "window_tests.moc"
