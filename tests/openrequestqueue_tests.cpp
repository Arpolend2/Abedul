#include "openrequestqueue.h"

#include <QSignalSpy>
#include <QtTest>

class OpenRequestQueueTests : public QObject
{
    Q_OBJECT
private slots:
    void preservesRequestOrder()
    {
        OpenRequestQueue queue;
        QSignalSpy changes(&queue, &OpenRequestQueue::pendingChanged);
        QVERIFY(!queue.pending());
        queue.enqueue(QStringLiteral("file:///first.tex"));
        queue.enqueue(QStringLiteral("file:///second.py"));
        QVERIFY(queue.pending());
        QCOMPARE(queue.take(), QStringLiteral("file:///first.tex"));
        QVERIFY(queue.pending());
        QCOMPARE(queue.take(), QStringLiteral("file:///second.py"));
        QVERIFY(!queue.pending());
        QCOMPARE(queue.take(), QString());
        QCOMPARE(changes.count(), 4);
    }
};

QTEST_APPLESS_MAIN(OpenRequestQueueTests)
#include "openrequestqueue_tests.moc"
