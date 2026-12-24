#pragma once

#include <QObject>
#include <QPointer>
#include <QElapsedTimer>
#include <QPointF>
#include <QHash>
#include <QTimer>
#include <QVector>

#include "relativepointertracker.h"

class QQuickItem;
class QQuickWindow;
class WaylandPointerTracker;
class RelativePointerTracker;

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
    Q_PROPERTY(bool relativePointerEnabled READ relativePointerEnabled WRITE setRelativePointerEnabled NOTIFY relativePointerEnabledChanged)
    Q_PROPERTY(bool relativePointerActive READ relativePointerActive NOTIFY relativePointerActiveChanged)
    Q_PROPERTY(QQuickItem *pointerFrame READ pointerFrame WRITE setPointerFrame NOTIFY pointerFrameChanged)
public:
    explicit MouseSelectionMonitor(QObject *parent = nullptr);
    ~MouseSelectionMonitor() override;
    QQuickItem *pointerFrame() const;
    void setPointerFrame(QQuickItem *frame);
    QQuickItem *target() const;
    void setTarget(QQuickItem *target);
    QQuickItem *selectionArea() const;
    void setSelectionArea(QQuickItem *area);
    bool nativeMouse() const;
    bool contactActive() const;
    QString dragDirection() const;
    QString touchDiagnostic() const;
    bool relativePointerEnabled() const;
    void setRelativePointerEnabled(bool enabled);
    bool relativePointerActive() const;
    Q_INVOKABLE bool useTouchCoordinates() const;
    Q_INVOKABLE QPointF touchPositionInEditor() const;
    Q_INVOKABLE void recordDiagnostic(const QString &message);
    Q_INVOKABLE void cancelContact();
    Q_INVOKABLE void acceptWheel();
    Q_INVOKABLE void stopRelativePointer();
signals:
    void targetChanged();
    void selectionAreaChanged();
    void nativeMouseChanged();
    void contactActiveChanged();
    void dragDirectionChanged();
    void relativePointerEnabledChanged();
    void relativePointerActiveChanged();
    void pointerFrameChanged();
    void inputObserved(const QString &kind, int source, int button, qreal x, qreal y);
    void pressDispatched(bool selectionGrabbed, const QString &grabberClass);
    void pointerObserved(qreal x, qreal y);
    void waylandPointerObserved(qreal x, qreal y);
    void relativePointerStarted(qreal x, qreal y);
    void relativePointerPositionChanged(qreal x, qreal y);
    void pointerLeftWindow();
    void wheelObserved(qreal x, qreal y, qreal cursorX, qreal cursorY, int angleDelta, int pixelDelta,
                       int modifiers);
    void rawWheelObserved(qreal cursorX, qreal cursorY, int angleDelta, int modifiers);
public slots:
    void processRelativeMotion(const QString &device, int dx, int dy, qint64 timeUs);
    void processRawWheel(const QString &device, int angleDelta);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    struct RelativeReport
    {
        QString device;
        qreal dx;
        qreal dy;
        qreal speed;
    };
    void updateWindow(QQuickWindow *window);
    void updateRelativeTracking();
    bool takeRecentMousePress();
    void startRelativeEstimate(const QPointF &scenePosition);
    void resumeRelativeEstimate();
    void advanceRelativeEstimate(const QString &device, qreal dx, qreal dy, qreal speed);
    void finishRelativeEstimate(const QString &reason, const QPointF *actualScene = nullptr);
    void observeQtPointer(const QPointF &scenePosition);
    bool insideFrame(const QPointF &framePosition) const;
    void loadRelativeGains();
    void saveRelativeGains();
    void setNativeMouse(bool native);
    void setContactActive(bool active);
    bool containsPoint(const QPointF &point) const;
    void updateDragDirection(const QPointF &point);
    void setDragDirection(const QString &direction);
    QPointer<QQuickItem> m_target;
    QPointer<QQuickItem> m_selectionArea;
    QPointer<QQuickWindow> m_window;
    WaylandPointerTracker *m_waylandPointer = nullptr;
    RelativePointerTracker *m_relativePointer;
    bool m_relativePointerEnabled = false;
    bool m_relativePressCandidate = false;
    QPointF m_relativePressStart;
    QPointF m_relativeQtAnchor;
    QPointer<QQuickItem> m_pointerFrame;
    bool m_estimating = false;
    QPointF m_estimate;
    int m_estimateReports = 0;
    QVector<RelativeReport> m_pendingReports;
    QHash<QString, qint64> m_lastReportTime;
    QHash<QString, RelativePointerGain> m_gains;
    bool m_lastQtValid = false;
    QPointF m_lastQtFrame;
    QElapsedTimer m_lastQtTimer;
    QElapsedTimer m_gainLogTimer;
    QElapsedTimer m_rawWheelLogTimer;
    QTimer m_pointerStallTimer;
    QTimer m_gainSaveTimer;
    bool m_gainsDirty = false;
    bool m_nativeMouse = false;
    bool m_contactActive = false;
    bool m_touchActive = false;
    bool m_touchFromMouse = false;
    QPointF m_touchEditorPosition;
    qint64 m_rawPressTimeMs = -1;
    bool m_wheelHandled = false;
    QPointF m_contactStart;
    QString m_dragDirection;
    QString m_touchDiagnostic;
};
