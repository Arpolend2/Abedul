#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScopedPointer>
#include <QtTest>

class WindowTests : public QObject
{
    Q_OBJECT
private slots:
    void orientations()
    {
        QQuickView view;
        QQmlComponent component(view.engine(), QUrl::fromLocalFile(
                                    QString::fromLocal8Bit(qgetenv("PYTHON_QML_PATH"))));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(root);
        root->setParentItem(view.contentItem());
        root->setVisible(true);
        for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
            view.resize(size);
            root->setSize(size);
            QQuickItem *page = nullptr;
            QTRY_VERIFY((page = root->findChild<QQuickItem *>(QStringLiteral("pythonInfoPage"))));
            QQuickItem *content = page->findChild<QQuickItem *>(QStringLiteral("pythonInfoContent"));
            QQuickItem *scroll = page->findChild<QQuickItem *>(QStringLiteral("pythonInfoScroll"));
            QVERIFY(content);
            QVERIFY(scroll);
            QTRY_VERIFY(content->width() > 0);
            QVERIFY(content->width() <= page->width());
            QVERIFY(scroll->property("contentHeight").toReal() >= content->height());
            for (const char *name : {"description", "instructions"}) {
                QQuickItem *label = page->findChild<QQuickItem *>(QString::fromLatin1(name));
                QVERIFY(label);
                QVERIFY(label->width() > 0);
                QVERIFY(label->x() >= 0);
                QVERIFY(label->x() + label->width() <= page->width() + 1);
                QVERIFY(label->property("paintedWidth").toReal() <= label->width() + 1);
            }
        }
        root->setParentItem(nullptr);
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    WindowTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "window_tests.moc"
