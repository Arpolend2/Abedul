#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScopedPointer>
#include <QtTest>
#include <functional>

class PythonResultUiTests : public QObject
{
    Q_OBJECT
private slots:
    void orientations()
    {
        QFile source(QString::fromLocal8Bit(qgetenv("EDITOR_QML_PATH")));
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(source.readAll());
        const int marker = text.indexOf(QStringLiteral("objectName: \"pythonResult\""));
        QVERIFY(marker >= 0);
        const int start = text.lastIndexOf(QStringLiteral("SilicaFlickable {"), marker);
        const int end = text.indexOf(QStringLiteral("VerticalScrollDecorator {}"), marker);
        QVERIFY(start >= 0 && end > start);
        const QString componentText = text.mid(start, end - start)
                + QStringLiteral("VerticalScrollDecorator {}\n}\n");
        const int fullscreenMarker = text.indexOf(QStringLiteral("objectName: \"pythonPlotFullscreen\""));
        const int fullscreenStart = text.lastIndexOf(QStringLiteral("Rectangle {"), fullscreenMarker);
        QVERIFY(fullscreenMarker >= 0 && fullscreenStart >= 0);
        const int fullscreenOpen = text.indexOf(QLatin1Char('{'), fullscreenStart);
        int depth = 1;
        int fullscreenEnd = fullscreenOpen + 1;
        while (fullscreenEnd < text.size() && depth > 0) {
            if (text.at(fullscreenEnd) == QLatin1Char('{'))
                ++depth;
            else if (text.at(fullscreenEnd) == QLatin1Char('}'))
                --depth;
            ++fullscreenEnd;
        }
        QCOMPARE(depth, 0);
        const QString fullscreenText = text.mid(fullscreenStart, fullscreenEnd - fullscreenStart);
        const QString wrapper = QStringLiteral(
            "import QtQuick 2.5\nimport Sailfish.Silica 1.0\n"
            "Item { id: page; property bool pythonResultVisible: true;"
            " property string pythonResultText: 'first line\\nsecond line';"
            " property var pythonResultPlots: [];"
            " property string pythonFullScreenSource: '';"
            " Item { id: pdfHeader; height: 0 }\n") + componentText + QStringLiteral("}\n");
        const QString fullWrapper = wrapper.left(wrapper.size() - 2) + fullscreenText
                + QStringLiteral("}\n");
        QQuickView view;
        QQmlComponent component(view.engine());
        component.setData(fullWrapper.toUtf8(), QUrl());
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QQuickItem *root = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(root);
        QQuickItem *result = root->findChild<QQuickItem *>(QStringLiteral("pythonResult"));
        QVERIFY(result);
        root->setProperty("pythonResultPlots", QVariantList{QStringLiteral(
            "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/YQAAAABJRU5ErkJggg==")});
        QCoreApplication::processEvents();
        std::function<QQuickItem *(QQuickItem *, const QString &)> findItem =
                [&findItem](QQuickItem *parent, const QString &name) -> QQuickItem * {
            if (parent->objectName() == name)
                return parent;
            for (QQuickItem *child : parent->childItems()) {
                if (QQuickItem *match = findItem(child, name))
                    return match;
            }
            return nullptr;
        };
        QQuickItem *plot = findItem(root, QStringLiteral("pythonResultPlot"));
        QVERIFY(plot);
        QQuickItem *fullscreen = findItem(root, QStringLiteral("pythonPlotFullscreen"));
        QVERIFY(fullscreen);
        for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
            view.resize(size);
            root->setSize(size);
            QCoreApplication::processEvents();
            QCOMPARE(result->width(), qreal(size.width()));
            QCOMPARE(result->height(), qreal(size.height()));
            QVERIFY(result->isVisible());
            QVERIFY(result->property("contentHeight").toReal() > 0);
            QVERIFY(plot->width() > 0);
            root->setProperty("pythonFullScreenSource",
                              QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/YQAAAABJRU5ErkJggg=="));
            QCoreApplication::processEvents();
            QVERIFY(fullscreen->isVisible());
            QCOMPARE(fullscreen->width(), qreal(size.width()));
            QCOMPARE(fullscreen->height(), qreal(size.height()));
            root->setProperty("pythonFullScreenSource", QString());
            QCoreApplication::processEvents();
            QVERIFY(!fullscreen->isVisible());
        }
        root->setProperty("pythonResultVisible", false);
        QVERIFY(!result->isVisible());
        root->setParentItem(nullptr);
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    PythonResultUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "pythonresult_ui_tests.moc"
