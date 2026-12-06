#pragma once

#include <QObject>
#include <QPointer>
#include <QElapsedTimer>
#include <QPointF>

class QQuickItem;
class QQuickWindow;

class DoubleTapMonitor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(bool mouseEnabled READ mouseEnabled WRITE setMouseEnabled NOTIFY mouseEnabledChanged)
public:
    explicit DoubleTapMonitor(QObject *parent = nullptr);
    QQuickItem *target() const;
    void setTarget(QQuickItem *target);
    bool mouseEnabled() const;
    void setMouseEnabled(bool enabled);
signals:
    void targetChanged();
    void mouseEnabledChanged();
    void doubleTapped(qreal x, qreal y);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void updateWindow(QQuickWindow *window);
    void handlePoint(const QPointF &point);
    QPointer<QQuickItem> m_target;
    QPointer<QQuickWindow> m_window;
    QElapsedTimer m_touchTimer;
    QElapsedTimer m_pressTimer;
    QPointF m_lastTouch;
    QPointF m_touchStart;
    bool m_touchMoved = false;
    bool m_mouseEnabled = true;
};

class MouseSelectionMonitor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(QQuickItem *selectionArea READ selectionArea WRITE setSelectionArea NOTIFY selectionAreaChanged)
    Q_PROPERTY(bool nativeMouse READ nativeMouse NOTIFY nativeMouseChanged)
    Q_PROPERTY(bool contactActive READ contactActive NOTIFY contactActiveChanged)
    Q_PROPERTY(QString dragDirection READ dragDirection NOTIFY dragDirectionChanged)
    Q_PROPERTY(QString touchDiagnostic READ touchDiagnostic)
public:
    explicit MouseSelectionMonitor(QObject *parent = nullptr);
    QQuickItem *target() const;
    void setTarget(QQuickItem *target);
    QQuickItem *selectionArea() const;
    void setSelectionArea(QQuickItem *area);
    bool nativeMouse() const;
    bool contactActive() const;
    QString dragDirection() const;
    QString touchDiagnostic() const;
    Q_INVOKABLE void recordDiagnostic(const QString &message);
    Q_INVOKABLE void cancelContact();
signals:
    void targetChanged();
    void selectionAreaChanged();
    void nativeMouseChanged();
    void contactActiveChanged();
    void dragDirectionChanged();
    void inputObserved(const QString &kind, int source, int button, qreal x, qreal y);
    void pressDispatched(bool selectionGrabbed, const QString &grabberClass);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void updateWindow(QQuickWindow *window);
    void setNativeMouse(bool native);
    void setContactActive(bool active);
    bool containsPoint(const QPointF &point) const;
    void updateDragDirection(const QPointF &point);
    void setDragDirection(const QString &direction);
    QPointer<QQuickItem> m_target;
    QPointer<QQuickItem> m_selectionArea;
    QPointer<QQuickWindow> m_window;
    bool m_nativeMouse = false;
    bool m_contactActive = false;
    bool m_touchActive = false;
    QPointF m_contactStart;
    QString m_dragDirection;
    QString m_touchDiagnostic;
};
