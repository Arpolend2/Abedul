#include "doubletapmonitor.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QLineF>
#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QTouchDevice>
#include <QDebug>
#include <QGuiApplication>
#include <QStyleHints>

DoubleTapMonitor::DoubleTapMonitor(QObject *parent) : QObject(parent) {}
QQuickItem *DoubleTapMonitor::target() const { return m_target.data(); }
bool DoubleTapMonitor::mouseEnabled() const { return m_mouseEnabled; }

void DoubleTapMonitor::setMouseEnabled(bool enabled)
{
    if (m_mouseEnabled == enabled)
        return;
    m_mouseEnabled = enabled;
    emit mouseEnabledChanged();
}

void DoubleTapMonitor::setTarget(QQuickItem *target)
{
    if (m_target == target)
        return;
    if (m_target)
        disconnect(m_target, nullptr, this, nullptr);
    m_target = target;
    if (target)
        connect(target, &QQuickItem::windowChanged, this, &DoubleTapMonitor::updateWindow);
    updateWindow(target ? target->window() : nullptr);
    emit targetChanged();
}

void DoubleTapMonitor::updateWindow(QQuickWindow *window)
{
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    if (m_window)
        m_window->installEventFilter(this);
}

void DoubleTapMonitor::handlePoint(const QPointF &point)
{
    if (!m_target || !m_target->isVisible() || !m_target->isEnabled())
        return;
    const QPointF local = m_target->mapFromScene(point);
    if (!m_target->contains(local))
        return;
    for (QQuickItem *item = m_target->parentItem(); item; item = item->parentItem()) {
        if (item->clip() && !item->contains(item->mapFromScene(point)))
            return;
    }
    emit doubleTapped(local.x(), local.y());
}

bool DoubleTapMonitor::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window)
        return false;
    if (event->type() == QEvent::MouseButtonDblClick) {
        QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (m_mouseEnabled && mouse->button() == Qt::LeftButton
                && mouse->source() == Qt::MouseEventNotSynthesized)
            handlePoint(mouse->localPos());
    } else if (event->type() == QEvent::TouchBegin || event->type() == QEvent::TouchUpdate
               || event->type() == QEvent::TouchEnd) {
        QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        if (touch->touchPoints().size() != 1) {
            m_touchMoved = true;
            m_touchTimer.invalidate();
        } else if (event->type() == QEvent::TouchBegin) {
            m_touchStart = touch->touchPoints().first().pos();
            m_touchMoved = false;
            m_pressTimer.restart();
        } else if (event->type() == QEvent::TouchUpdate) {
            if (QLineF(touch->touchPoints().first().pos(), m_touchStart).length() >= 25)
                m_touchMoved = true;
        } else if (!m_touchMoved && m_pressTimer.isValid() && m_pressTimer.elapsed() < 350
                   && QLineF(touch->touchPoints().first().pos(), m_touchStart).length() < 25) {
            const QPointF point = touch->touchPoints().first().pos();
            if (m_touchTimer.isValid() && m_touchTimer.elapsed() < 350
                    && QLineF(point, m_lastTouch).length() < 25) {
                m_touchTimer.invalidate();
                handlePoint(point);
            } else {
                m_lastTouch = point;
                m_touchTimer.restart();
            }
        } else {
            m_touchTimer.invalidate();
        }
    } else if (event->type() == QEvent::TouchCancel) {
        m_touchTimer.invalidate();
        m_touchMoved = true;
    }
    return false;
}

MouseSelectionMonitor::MouseSelectionMonitor(QObject *parent) : QObject(parent) {}
QQuickItem *MouseSelectionMonitor::target() const { return m_target.data(); }
QQuickItem *MouseSelectionMonitor::selectionArea() const { return m_selectionArea.data(); }
bool MouseSelectionMonitor::nativeMouse() const { return m_nativeMouse; }
bool MouseSelectionMonitor::contactActive() const { return m_contactActive; }
QString MouseSelectionMonitor::dragDirection() const { return m_dragDirection; }
QString MouseSelectionMonitor::touchDiagnostic() const { return m_touchDiagnostic; }

void MouseSelectionMonitor::setContactActive(bool active)
{
    if (m_contactActive == active)
        return;
    m_contactActive = active;
    if (!active) {
        // Qt Quick can deliver the final compressed touch movement during release.
        QTimer::singleShot(0, this, [this]() {
            if (!m_contactActive)
                setDragDirection(QString());
        });
    }
    emit contactActiveChanged();
}

void MouseSelectionMonitor::setDragDirection(const QString &direction)
{
    if (m_dragDirection == direction)
        return;
    m_dragDirection = direction;
    emit dragDirectionChanged();
}

void MouseSelectionMonitor::updateDragDirection(const QPointF &point)
{
    if (!m_contactActive || m_dragDirection != QLatin1String("pending"))
        return;
    const QPointF sceneDelta = point - m_contactStart;
    if (qMax(qAbs(sceneDelta.x()), qAbs(sceneDelta.y()))
            < QGuiApplication::styleHints()->startDragDistance())
        return;
    // Window coordinates are not rotated with Silica pages; classify in the editor's visual axes.
    const QPointF delta = m_target
            ? m_target->mapFromScene(point) - m_target->mapFromScene(m_contactStart)
            : sceneDelta;
    setDragDirection(qAbs(delta.x()) > qAbs(delta.y())
                     ? QStringLiteral("select") : QStringLiteral("scroll"));
    recordDiagnostic(QStringLiteral("gesture=%1 sceneDelta=%2,%3 localDelta=%4,%5")
                     .arg(m_dragDirection)
                     .arg(qRound(sceneDelta.x())).arg(qRound(sceneDelta.y()))
                     .arg(qRound(delta.x())).arg(qRound(delta.y())));
}

void MouseSelectionMonitor::cancelContact()
{
    m_touchActive = false;
    setContactActive(false);
    setDragDirection(QString());
    if (m_selectionArea && m_window && m_window->mouseGrabberItem() == m_selectionArea)
        m_selectionArea->ungrabMouse();
}

bool MouseSelectionMonitor::containsPoint(const QPointF &point) const
{
    if (!m_target || !m_selectionArea || !m_selectionArea->isVisible()
            || !m_selectionArea->isEnabled() || !m_target->isVisible()
            || !m_target->isEnabled() || !m_target->contains(m_target->mapFromScene(point)))
        return false;
    for (QQuickItem *item = m_target->parentItem(); item; item = item->parentItem()) {
        if (item->clip() && !item->contains(item->mapFromScene(point)))
            return false;
    }
    return true;
}

void MouseSelectionMonitor::setSelectionArea(QQuickItem *area)
{
    if (m_selectionArea == area)
        return;
    m_selectionArea = area;
    emit selectionAreaChanged();
}

void MouseSelectionMonitor::recordDiagnostic(const QString &message)
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        qWarning() << "Cannot prepare editor input diagnostic directory:" << directory;
        return;
    }
    const QString path = QDir(directory).filePath(QStringLiteral("editor-input-diagnostic.log"));
    const QByteArray line = (QDateTime::currentDateTimeUtc().toString(Qt::ISODate)
                             + QLatin1Char(' ') + message.left(1024) + QLatin1Char('\n')).toUtf8();
    const qint64 limit = 64 * 1024;
    QFile file(path);
    const QIODevice::OpenMode mode = QIODevice::WriteOnly
            | (QFileInfo(path).size() + line.size() > limit ? QIODevice::Truncate : QIODevice::Append);
    if (!file.open(mode)) {
        qWarning() << "Cannot open editor input diagnostic log:" << file.errorString();
        return;
    }
    if (file.write(line) != line.size() || !file.flush())
        qWarning() << "Cannot write editor input diagnostic log:" << file.errorString();
}

void MouseSelectionMonitor::setTarget(QQuickItem *target)
{
    if (m_target == target)
        return;
    if (m_target)
        disconnect(m_target, nullptr, this, nullptr);
    m_target = target;
    if (target)
        connect(target, &QQuickItem::windowChanged, this, &MouseSelectionMonitor::updateWindow);
    updateWindow(target ? target->window() : nullptr);
    emit targetChanged();
}

void MouseSelectionMonitor::updateWindow(QQuickWindow *window)
{
    cancelContact();
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    setNativeMouse(false);
    if (m_window)
        m_window->installEventFilter(this);
}

void MouseSelectionMonitor::setNativeMouse(bool native)
{
    if (m_nativeMouse == native)
        return;
    m_nativeMouse = native;
    emit nativeMouseChanged();
}

bool MouseSelectionMonitor::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window || !m_target)
        return false;
    if (event->type() == QEvent::TouchBegin) {
        const QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        m_touchActive = true;
        setContactActive(!touch->touchPoints().isEmpty()
                         && containsPoint(touch->touchPoints().first().pos()));
        if (m_contactActive) {
            m_contactStart = touch->touchPoints().first().pos();
            setDragDirection(touch->touchPoints().size() == 1
                             ? QStringLiteral("pending") : QStringLiteral("scroll"));
        }
    } else if (event->type() == QEvent::TouchUpdate && m_touchActive) {
        const QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        if (touch->touchPoints().size() == 1)
            updateDragDirection(touch->touchPoints().first().pos());
        else
            setDragDirection(QStringLiteral("scroll"));
    } else if (event->type() == QEvent::TouchEnd) {
        m_touchActive = false;
        setContactActive(false);
    } else if (event->type() == QEvent::TouchCancel || event->type() == QEvent::WindowDeactivate) {
        cancelContact();
    } else if (!m_touchActive && (event->type() == QEvent::MouseButtonPress
                                 || event->type() == QEvent::MouseButtonDblClick)) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->source() == Qt::MouseEventNotSynthesized) {
            setContactActive(containsPoint(mouse->localPos()));
            if (m_contactActive) {
                m_contactStart = mouse->localPos();
                setDragDirection(mouse->button() == Qt::LeftButton ? QStringLiteral("pending") : QString());
            }
        }
    } else if (!m_touchActive && event->type() == QEvent::MouseMove) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->source() == Qt::MouseEventNotSynthesized && mouse->buttons() & Qt::LeftButton)
            updateDragDirection(mouse->localPos());
    } else if (!m_touchActive && event->type() == QEvent::MouseButtonRelease) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->source() == Qt::MouseEventNotSynthesized && mouse->buttons() == Qt::NoButton)
            setContactActive(false);
    }
    if (event->type() == QEvent::TouchBegin || event->type() == QEvent::WindowDeactivate)
        setNativeMouse(false);
    else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)
        setNativeMouse(static_cast<QMouseEvent *>(event)->source() == Qt::MouseEventNotSynthesized);
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick
            || event->type() == QEvent::MouseButtonRelease) {
        QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        const QString kind = event->type() == QEvent::MouseButtonRelease ? QStringLiteral("mouse-release")
                             : event->type() == QEvent::MouseButtonDblClick ? QStringLiteral("mouse-double")
                             : QStringLiteral("mouse-press");
        emit inputObserved(kind, int(mouse->source()), int(mouse->button()),
                           mouse->localPos().x(), mouse->localPos().y());
    } else if (event->type() == QEvent::TouchBegin || event->type() == QEvent::TouchEnd) {
        QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        if (!touch->touchPoints().isEmpty()) {
            const QTouchEvent::TouchPoint &touchPoint = touch->touchPoints().first();
            const QPointF point = touchPoint.pos();
            const QTouchDevice *device = touch->device();
            const QString name = device ? device->name() : QString();
            const QByteArray nameHash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256)
                    .toHex().left(16);
            m_touchDiagnostic = QStringLiteral(
                        "deviceNameEmpty=%1 deviceNameHash=%2 deviceType=%3 capabilities=%4 maxPoints=%5"
                        " pointCount=%6 pointId=%7 pointFlags=%8 pressure=%9 area=%10x%11 rawCount=%12 spontaneous=%13")
                    .arg(name.isEmpty()).arg(QString::fromLatin1(nameHash))
                    .arg(device ? int(device->type()) : -1)
                    .arg(device ? int(device->capabilities()) : -1)
                    .arg(device ? device->maximumTouchPoints() : -1)
                    .arg(touch->touchPoints().size()).arg(touchPoint.id()).arg(int(touchPoint.flags()))
                    .arg(touchPoint.pressure()).arg(touchPoint.rect().width()).arg(touchPoint.rect().height())
                    .arg(touchPoint.rawScreenPositions().size()).arg(touch->spontaneous());
            emit inputObserved(event->type() == QEvent::TouchBegin ? QStringLiteral("touch-begin")
                                                                   : QStringLiteral("touch-end"),
                               -1, 0, point.x(), point.y());
        }
    }
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick
            || event->type() == QEvent::TouchBegin) {
        QTimer::singleShot(0, this, [this]() {
            QQuickItem *grabber = m_window ? m_window->mouseGrabberItem() : nullptr;
            emit pressDispatched(grabber && grabber == m_selectionArea,
                                 grabber ? QString::fromLatin1(grabber->metaObject()->className())
                                         : QStringLiteral("none"));
        });
    }
    return false;
}
