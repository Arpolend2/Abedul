#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest>

class PluginInstallerUiTests : public QObject
{
    Q_OBJECT
    static QQuickItem *findItem(QQuickItem *parent, const QString &name)
    {
        if (parent->objectName() == name)
            return parent;
        for (QQuickItem *child : parent->childItems()) {
            if (QQuickItem *found = findItem(child, name))
                return found;
        }
        return nullptr;
    }
private slots:
    void adaptiveLayout()
    {
        const QString path = QString::fromLocal8Bit(qgetenv("PLUGIN_SETTINGS_QML"));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QByteArray text = source.readAll();
        text.replace("\r\n", "\n");
        const int start = text.indexOf("Grid {\n                id: pluginOptions");
        const int end = text.indexOf("\n            Label {\n                objectName: \"pluginDownloadStatus\"", start);
        QVERIFY(start >= 0 && end > start);
        const QByteArray qml = "import QtQuick 2.0\nimport PluginTest 1.0\n"
                "Item { id: page; width: 400; height: 800; property var installer: null; "
                "property string pluginOpenStatus: \"\"; "
                + text.mid(start, end - start) + " }";
        QQmlEngine engine;
        engine.addImportPath(QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("../../tests")));
        QQmlComponent component(&engine);
        component.setData(qml, QUrl::fromLocalFile(path));
        QQuickRenderControl renderControl;
        QQuickWindow layoutWindow(&renderControl);
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *page = qobject_cast<QQuickItem *>(object.data());
        auto *grid = object->findChild<QQuickItem *>(QStringLiteral("pluginOptions"));
        QVERIFY(page && grid);
        page->setParentItem(layoutWindow.contentItem());
        renderControl.polishItems();
        QTRY_COMPARE(grid->property("columns").toInt(), 1);
        auto *tiny = findItem(grid, QStringLiteral("pluginOption-tinytex"));
        auto *typst = findItem(grid, QStringLiteral("pluginOption-typst"));
        auto *python = findItem(grid, QStringLiteral("pluginOption-python"));
        QVERIFY(tiny && typst && python);
        for (QQuickItem *card : {tiny, typst, python}) {
            const QString id = card->objectName().mid(QStringLiteral("pluginOption-").size());
            QQuickItem *icon = findItem(card, QStringLiteral("pluginIcon-") + id);
            QVERIFY(icon);
            QTRY_COMPARE(icon->property("status").toInt(), 1);
            const qreal width = icon->property("paintedWidth").toReal();
            const qreal height = icon->property("paintedHeight").toReal();
            QVERIFY(width > 0 && height > 0);
            QVERIFY(card == tiny ? width < height : width > 2 * height);
        }
        QVERIFY(tiny->height() > 0 && typst->y() >= tiny->height() && python->y() > typst->y());
        page->setSize(QSizeF(920, 600));
        renderControl.polishItems();
        QTRY_COMPARE(grid->property("columns").toInt(), 3);
        QTRY_VERIFY(tiny->x() < typst->x() && typst->x() < python->x());
        QCOMPARE(tiny->y(), typst->y());
        QCOMPARE(typst->y(), python->y());
        QVERIFY(python->x() + python->width() <= grid->width());
        for (QQuickItem *card : {tiny, typst, python}) {
            const QString id = card->objectName().mid(QStringLiteral("pluginOption-").size());
            QQuickItem *icon = findItem(card, QStringLiteral("pluginIcon-") + id);
            const QRectF area = icon->mapRectToItem(card, icon->boundingRect());
            QVERIFY(area.left() >= 0 && area.right() <= card->width());
            QVERIFY(icon->property("paintedWidth").toReal() <= area.width());
        }
        if (qEnvironmentVariableIsSet("ABEDUL_GPU_TEST")) {
            page->setWidth(400);
            QQuickWindow window;
            window.setColor(Qt::magenta);
            window.resize(400, 800);
            page->setParentItem(window.contentItem());
            window.show();
            QTest::qWait(1000);
            const QImage rendered = window.grabWindow();
            QVERIFY(!rendered.isNull());
            auto *icon = findItem(grid, QStringLiteral("pluginIcon-tinytex"));
            const QPoint position = icon->mapToScene(QPointF(0, 0)).toPoint();
            QVERIFY(rendered.rect().contains(position));
            const QColor corner = rendered.pixelColor(position + QPoint(1, 1));
            const QColor center = rendered.pixelColor(position + QPoint(int(icon->width() / 2),
                                                                          int(icon->height() / 2)));
            QCOMPARE(corner, QColor(Qt::magenta));
            QVERIFY(center != corner);
        }
    }
};

QTEST_MAIN(PluginInstallerUiTests)
#include "plugininstallerui_tests.moc"
