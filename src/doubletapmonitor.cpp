#include "doubletapmonitor.h"
#include "waylandpointertracker.h"
#include "relativepointertracker.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QCursor>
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
#include <QSettings>
#include <QStringList>

#include <cmath>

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

MouseSelectionMonitor::MouseSelectionMonitor(QObject *parent)
    : QObject(parent), m_relativePointer(new RelativePointerTracker(this))
{
    connect(m_relativePointer, &RelativePointerTracker::motion,
            this, &MouseSelectionMonitor::processRelativeMotion);
    connect(m_relativePointer, &RelativePointerTracker::wheel,
            this, &MouseSelectionMonitor::processRawWheel);
    connect(m_relativePointer, &RelativePointerTracker::leftPressed, this, [this](qint64 timeMs) {
        m_rawPressTimeMs = qMax(m_rawPressTimeMs, timeMs);
    });
    connect(m_relativePointer, &RelativePointerTracker::inputDropped, this, [this]() {
        finishRelativeEstimate(QStringLiteral("input-dropped"));
        m_rawPressTimeMs = -1;
        m_pendingReports.clear();
        m_lastQtValid = false;
        m_pointerStallTimer.stop();
    });
    connect(m_relativePointer, &RelativePointerTracker::diagnostic,
            this, &MouseSelectionMonitor::recordDiagnostic);
    m_gainSaveTimer.setSingleShot(true);
    m_gainSaveTimer.setInterval(5000);
    connect(&m_gainSaveTimer, &QTimer::timeout, this, &MouseSelectionMonitor::saveRelativeGains);
    loadRelativeGains();
    m_pointerStallTimer.setSingleShot(true);
    m_pointerStallTimer.setInterval(60);
    connect(&m_pointerStallTimer, &QTimer::timeout, this, &MouseSelectionMonitor::resumeRelativeEstimate);
}

MouseSelectionMonitor::~MouseSelectionMonitor()
{
    saveRelativeGains();
}

QQuickItem *MouseSelectionMonitor::pointerFrame() const { return m_pointerFrame.data(); }

void MouseSelectionMonitor::setPointerFrame(QQuickItem *frame)
{
    if (m_pointerFrame == frame)
        return;
    finishRelativeEstimate(QStringLiteral("frame-changed"));
    m_pointerFrame = frame;
    m_pendingReports.clear();
    m_lastQtValid = false;
    updateRelativeTracking();
    emit pointerFrameChanged();
}
QQuickItem *MouseSelectionMonitor::target() const { return m_target.data(); }
QQuickItem *MouseSelectionMonitor::selectionArea() const { return m_selectionArea.data(); }
bool MouseSelectionMonitor::nativeMouse() const { return m_nativeMouse; }
bool MouseSelectionMonitor::contactActive() const { return m_contactActive; }
QString MouseSelectionMonitor::dragDirection() const { return m_dragDirection; }
QString MouseSelectionMonitor::touchDiagnostic() const { return m_touchDiagnostic; }
bool MouseSelectionMonitor::relativePointerEnabled() const { return m_relativePointerEnabled; }
bool MouseSelectionMonitor::relativePointerActive() const { return m_estimating; }
bool MouseSelectionMonitor::useTouchCoordinates() const { return m_touchActive && !m_touchFromMouse; }
QPointF MouseSelectionMonitor::touchPositionInEditor() const { return m_touchEditorPosition; }

void MouseSelectionMonitor::setRelativePointerEnabled(bool enabled)
{
    if (m_relativePointerEnabled == enabled)
        return;
    m_relativePointerEnabled = enabled;
    updateRelativeTracking();
    emit relativePointerEnabledChanged();
}

void MouseSelectionMonitor::stopRelativePointer()
{
    m_pointerStallTimer.stop();
    m_relativePressCandidate = false;
    m_lastQtValid = false;
    m_pendingReports.clear();
    finishRelativeEstimate(QStringLiteral("qml"));
}

void MouseSelectionMonitor::updateRelativeTracking()
{
    const bool windowActive = m_window && m_window->isActive();
    const bool trackRelative = windowActive && m_relativePointerEnabled && m_pointerFrame;
    const bool trackPress = windowActive && m_selectionArea
            && m_selectionArea->isEnabled() && m_selectionArea->isVisible();
    if (trackRelative || trackPress) {
        if (!m_relativePointer->isOpen())
            m_relativePointer->open();
    } else {
        m_relativePointer->close();
        m_rawPressTimeMs = -1;
    }
    if (trackRelative)
        return;
    m_relativePressCandidate = false;
    m_pointerStallTimer.stop();
    finishRelativeEstimate(QString());
    m_pendingReports.clear();
    m_lastReportTime.clear();
    m_lastQtValid = false;
}

bool MouseSelectionMonitor::takeRecentMousePress()
{
    // The compositor's touch timestamp can have a different origin from evdev.
    // Compare a button edge with delivery time and consume it only once.
    m_relativePointer->readPending();
    const qint64 pressTimeMs = m_rawPressTimeMs;
    m_rawPressTimeMs = -1;
    if (pressTimeMs < 0 || QElapsedTimer::clockType() != QElapsedTimer::MonotonicClock)
        return false;
    QElapsedTimer now;
    now.start();
    const qint64 ageMs = now.msecsSinceReference() - pressTimeMs;
    return ageMs >= 0 && ageMs <= 80;
}

void MouseSelectionMonitor::startRelativeEstimate(const QPointF &scenePosition)
{
    if (!m_relativePointerEnabled || !m_pointerFrame)
        return;
    // Rescanning on each press picks up mice that reconnected, e.g. after Bluetooth sleep.
    m_relativePointer->open();
    if (!m_relativePointer->isOpen())
        return;
    finishRelativeEstimate(QString());
    m_relativePointer->readPending();
    m_pendingReports.clear();
    m_pointerStallTimer.stop();
    m_lastQtValid = false;
    m_estimate = m_pointerFrame->mapFromScene(scenePosition);
    m_estimateReports = 0;
    m_estimating = true;
    if (!m_gainLogTimer.isValid() || m_gainLogTimer.elapsed() >= 10000) {
        m_gainLogTimer.start();
        QStringList gains;
        for (auto it = m_gains.constBegin(); it != m_gains.constEnd(); ++it)
            gains << it.key() + QLatin1Char('=') + it.value().describe();
        recordDiagnostic(QStringLiteral("relative-pointer gains %1")
                         .arg(gains.isEmpty() ? QStringLiteral("none") : gains.join(QLatin1Char(' '))));
    }
    emit relativePointerActiveChanged();
    emit relativePointerStarted(scenePosition.x(), scenePosition.y());
}

void MouseSelectionMonitor::resumeRelativeEstimate()
{
    m_pointerStallTimer.stop();
    if (m_estimating || !m_relativePointerEnabled || !m_pointerFrame || !m_window
            || !m_window->isActive() || m_contactActive || !m_lastQtValid || m_pendingReports.isEmpty())
        return;
    const QVector<RelativeReport> reports = m_pendingReports;
    m_pendingReports.clear();
    m_relativeQtAnchor = m_pointerFrame->mapToScene(m_lastQtFrame);
    m_estimate = m_lastQtFrame;
    m_estimateReports = 0;
    m_estimating = true;
    emit relativePointerActiveChanged();
    emit relativePointerStarted(m_relativeQtAnchor.x(), m_relativeQtAnchor.y());
    for (const RelativeReport &report : reports) {
        if (!m_estimating)
            break;
        advanceRelativeEstimate(report.device, report.dx, report.dy, report.speed);
    }
}

void MouseSelectionMonitor::advanceRelativeEstimate(const QString &device, qreal dx, qreal dy, qreal speed)
{
    m_estimate += QPointF(dx, dy) * m_gains.value(device).gain(speed);
    m_estimate.setX(qBound<qreal>(0, m_estimate.x(), qMax<qreal>(0, m_pointerFrame->width() - 1)));
    m_estimate.setY(qBound<qreal>(0, m_estimate.y(), qMax<qreal>(0, m_pointerFrame->height() - 1)));
    ++m_estimateReports;
    const QPointF scene = m_pointerFrame->mapToScene(m_estimate);
    emit relativePointerPositionChanged(scene.x(), scene.y());
}

void MouseSelectionMonitor::processRawWheel(const QString &device, int angleDelta)
{
    if (!angleDelta || !m_relativePointerEnabled || !m_window || !m_window->isActive())
        return;
    resumeRelativeEstimate();
    const QPoint cursor = m_window->mapFromGlobal(QCursor::pos());
    m_wheelHandled = false;
    emit rawWheelObserved(cursor.x(), cursor.y(), angleDelta, int(QGuiApplication::keyboardModifiers()));
    if (!m_rawWheelLogTimer.isValid() || m_rawWheelLogTimer.elapsed() >= 1000) {
        m_rawWheelLogTimer.start();
        recordDiagnostic(QStringLiteral("raw-wheel device=%1 delta=%2 handled=%3 relativeActive=%4")
                         .arg(device).arg(angleDelta).arg(m_wheelHandled).arg(m_estimating));
    }
}

void MouseSelectionMonitor::finishRelativeEstimate(const QString &reason, const QPointF *actualScene)
{
    if (!m_estimating)
        return;
    m_estimating = false;
    if (actualScene && m_pointerFrame) {
        const QPointF actual = m_pointerFrame->mapFromScene(*actualScene);
        recordDiagnostic(QStringLiteral("relative-pointer end=%1 reports=%2 estimate=%3,%4 actual=%5,%6")
                         .arg(reason).arg(m_estimateReports)
                         .arg(qRound(m_estimate.x())).arg(qRound(m_estimate.y()))
                         .arg(qRound(actual.x())).arg(qRound(actual.y())));
    } else if (!reason.isEmpty()) {
        recordDiagnostic(QStringLiteral("relative-pointer end=%1 reports=%2").arg(reason).arg(m_estimateReports));
    }
    emit relativePointerActiveChanged();
}

bool MouseSelectionMonitor::insideFrame(const QPointF &framePosition) const
{
    // Near the screen edge the compositor clamps the cursor, so movement no longer matches raw counts.
    const qreal margin = 3;
    return m_pointerFrame && framePosition.x() >= margin && framePosition.y() >= margin
            && framePosition.x() <= m_pointerFrame->width() - 1 - margin
            && framePosition.y() <= m_pointerFrame->height() - 1 - margin;
}

void MouseSelectionMonitor::processRelativeMotion(const QString &device, int dx, int dy, qint64 timeUs)
{
    if (!m_relativePointerEnabled)
        return;
    qint64 interval = 8000;
    const auto last = m_lastReportTime.constFind(device);
    if (last != m_lastReportTime.constEnd())
        interval = timeUs - last.value();
    m_lastReportTime.insert(device, timeUs);
    interval = qBound<qint64>(1000, interval, 100000);
    const qreal length = std::hypot(qreal(dx), qreal(dy));
    const qreal speed = length / (interval / 1000.0);
    if (m_estimating && m_pointerFrame) {
        advanceRelativeEstimate(device, dx, dy, speed);
        return;
    }
    if (m_pendingReports.size() >= 512) {
        m_pendingReports.clear();
        m_lastQtValid = false;
    }
    m_pendingReports.append(RelativeReport{device, qreal(dx), qreal(dy), speed});
    if (m_relativePointerEnabled && m_lastQtValid && !m_contactActive && !m_pointerStallTimer.isActive())
        m_pointerStallTimer.start();
}

void MouseSelectionMonitor::observeQtPointer(const QPointF &scenePosition)
{
    m_relativePointer->readPending();
    m_pointerStallTimer.stop();
    if (m_estimating) {
        finishRelativeEstimate(QStringLiteral("qt"), &scenePosition);
        m_pendingReports.clear();
    }
    if (!m_pointerFrame) {
        m_pendingReports.clear();
        m_lastQtValid = false;
        return;
    }
    const QPointF framePosition = m_pointerFrame->mapFromScene(scenePosition);
    if (m_lastQtValid && m_lastQtTimer.elapsed() < 250 && !m_pendingReports.isEmpty()
            && insideFrame(framePosition) && insideFrame(m_lastQtFrame)) {
        QPointF raw;
        qreal rawLength = 0;
        qreal weightedSpeed = 0;
        const QString device = m_pendingReports.first().device;
        bool singleDevice = true;
        for (const RelativeReport &report : m_pendingReports) {
            const qreal length = std::hypot(report.dx, report.dy);
            raw += QPointF(report.dx, report.dy);
            rawLength += length;
            weightedSpeed += report.speed * length;
            singleDevice = singleDevice && report.device == device;
        }
        const QPointF displacement = framePosition - m_lastQtFrame;
        const qreal rawNorm = std::hypot(raw.x(), raw.y());
        const qreal displacementNorm = std::hypot(displacement.x(), displacement.y());
        if (singleDevice && rawNorm >= 2 && displacementNorm >= 1
                && QPointF::dotProduct(raw, displacement) >= 0.8 * rawNorm * displacementNorm) {
            m_gains[device].addSample(weightedSpeed / rawLength, rawNorm, displacementNorm);
            m_gainsDirty = true;
            if (!m_gainSaveTimer.isActive())
                m_gainSaveTimer.start();
        }
    }
    m_pendingReports.clear();
    m_lastQtFrame = framePosition;
    m_lastQtValid = true;
    m_lastQtTimer.start();
}

void MouseSelectionMonitor::loadRelativeGains()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("relativePointerGain"));
    for (const QString &key : settings.childKeys())
        m_gains[key].fromVariant(settings.value(key).toList());
    settings.endGroup();
}

void MouseSelectionMonitor::saveRelativeGains()
{
    if (!m_gainsDirty)
        return;
    m_gainsDirty = false;
    QSettings settings;
    settings.beginGroup(QStringLiteral("relativePointerGain"));
    for (auto it = m_gains.constBegin(); it != m_gains.constEnd(); ++it)
        settings.setValue(it.key(), it.value().toVariant());
    settings.endGroup();
    settings.sync();
    if (settings.status() != QSettings::NoError)
        qWarning() << "Cannot save mouse movement calibration:" << settings.status();
}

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
    m_rawPressTimeMs = -1;
    setContactActive(false);
    setDragDirection(QString());
    if (m_selectionArea && m_window && m_window->mouseGrabberItem() == m_selectionArea)
        m_selectionArea->ungrabMouse();
}

void MouseSelectionMonitor::acceptWheel()
{
    m_wheelHandled = true;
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
    if (m_selectionArea) {
        disconnect(m_selectionArea, &QQuickItem::enabledChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
        disconnect(m_selectionArea, &QQuickItem::visibleChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
    }
    m_selectionArea = area;
    if (m_selectionArea) {
        connect(m_selectionArea, &QQuickItem::enabledChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
        connect(m_selectionArea, &QQuickItem::visibleChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
    }
    updateRelativeTracking();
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
    if (QFileInfo(path).size() + line.size() > limit) {
        const QString previous = path + QStringLiteral(".1");
        if (QFileInfo::exists(previous) && !QFile::remove(previous)) {
            qWarning() << "Cannot remove previous editor input diagnostic log:" << previous;
            return;
        }
        if (!QFile::rename(path, previous)) {
            qWarning() << "Cannot rotate editor input diagnostic log:" << path;
            return;
        }
    }
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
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
    m_relativePressCandidate = false;
    finishRelativeEstimate(QString());
    m_lastQtValid = false;
    if (m_window)
        disconnect(m_window, &QWindow::activeChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
    delete m_waylandPointer;
    m_waylandPointer = nullptr;
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    setNativeMouse(false);
    if (m_window) {
        m_window->installEventFilter(this);
        m_waylandPointer = new WaylandPointerTracker(m_window, this);
        connect(m_waylandPointer, &WaylandPointerTracker::positionChanged,
                this, &MouseSelectionMonitor::waylandPointerObserved);
        m_waylandPointer->start();
        connect(m_window, &QWindow::activeChanged, this, &MouseSelectionMonitor::updateRelativeTracking);
    }
    updateRelativeTracking();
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
    if (event->type() == QEvent::Wheel) {
        const QWheelEvent *wheel = static_cast<QWheelEvent *>(event);
        m_relativePointer->readPending();
        if (m_relativePointerEnabled && m_relativePointer->hasWheelDevices()
                && m_window->isActive() && wheel->pixelDelta().isNull()
                && wheel->angleDelta().y() != 0
                && wheel->source() != Qt::MouseEventSynthesizedByApplication) {
            event->accept();
            return true;
        }
        const QPoint cursor = m_window->mapFromGlobal(QCursor::pos());
        m_wheelHandled = false;
        emit wheelObserved(wheel->posF().x(), wheel->posF().y(),
                           cursor.x(), cursor.y(), wheel->angleDelta().y(), wheel->pixelDelta().y(),
                           int(wheel->modifiers()));
        if (m_wheelHandled) {
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::MouseMove) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (m_relativePressCandidate && !m_touchActive
                && mouse->source() == Qt::MouseEventNotSynthesized
                && (mouse->buttons() & Qt::LeftButton)
                && QLineF(mouse->localPos(), m_relativePressStart).length()
                   >= QGuiApplication::styleHints()->startDragDistance()) {
            m_relativePressCandidate = false;
            finishRelativeEstimate(QStringLiteral("drag"));
        }
        if (!m_touchActive && mouse->source() == Qt::MouseEventNotSynthesized
                && mouse->buttons() == Qt::NoButton) {
            if (m_estimating && mouse->localPos() == m_relativeQtAnchor)
                return false;
            observeQtPointer(mouse->localPos());
            emit pointerObserved(mouse->localPos().x(), mouse->localPos().y());
        }
    } else if (event->type() == QEvent::Leave && m_estimating) {
        // The window fills the screen; a leave while estimating comes from the frozen pointer path.
        recordDiagnostic(QStringLiteral("relative-pointer ignored=qt-leave"));
    } else if (event->type() == QEvent::Leave || event->type() == QEvent::WindowDeactivate
               || event->type() == QEvent::Hide) {
        m_relativePressCandidate = false;
        finishRelativeEstimate(QStringLiteral("window"));
        if (event->type() != QEvent::Leave || !m_relativePointerEnabled || !m_window->isActive()) {
            m_lastQtValid = false;
            m_pointerStallTimer.stop();
        }
        emit pointerLeftWindow();
    }
    if (event->type() == QEvent::TouchBegin) {
        const QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        if (!touch->touchPoints().isEmpty())
            m_touchEditorPosition = m_target->mapFromScene(touch->touchPoints().first().pos());
        finishRelativeEstimate(QString());
        m_lastQtValid = false;
        m_relativePressCandidate = m_relativePointerEnabled && m_window->isActive()
                && touch->touchPoints().size() == 1;
        if (m_relativePressCandidate) {
            m_relativePressStart = touch->touchPoints().first().pos();
            m_relativeQtAnchor = m_relativePressStart;
            startRelativeEstimate(m_relativeQtAnchor);
        }
        const bool recentMousePress = takeRecentMousePress();
        m_touchFromMouse = recentMousePress && touch->touchPoints().size() == 1;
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
            m_touchEditorPosition = m_target->mapFromScene(touch->touchPoints().first().pos());
        if (touch->touchPoints().size() != 1
                || QLineF(touch->touchPoints().first().pos(), m_relativePressStart).length()
                   >= QGuiApplication::styleHints()->startDragDistance()) {
            m_relativePressCandidate = false;
            finishRelativeEstimate(QStringLiteral("drag"));
        }
        if (touch->touchPoints().size() == 1)
            updateDragDirection(touch->touchPoints().first().pos());
        else
            setDragDirection(QStringLiteral("scroll"));
    } else if (event->type() == QEvent::TouchEnd) {
        const QTouchEvent *touch = static_cast<QTouchEvent *>(event);
        // Keep the position through the synthesized mouse release, which Qt Quick delivers next.
        if (touch->touchPoints().size() == 1)
            m_touchEditorPosition = m_target->mapFromScene(touch->touchPoints().first().pos());
        if (m_relativePressCandidate && touch->touchPoints().size() == 1
                && QLineF(touch->touchPoints().first().pos(), m_relativePressStart).length()
                   < QGuiApplication::styleHints()->startDragDistance()) {
            m_relativeQtAnchor = touch->touchPoints().first().pos();
            m_relativePointer->readPending();
        } else {
            finishRelativeEstimate(QStringLiteral("gesture"));
        }
        m_relativePressCandidate = false;
        m_touchActive = false;
        setContactActive(false);
        if (m_relativePointerEnabled && !m_estimating && touch->touchPoints().size() == 1) {
            const QPointF point = touch->touchPoints().first().pos();
            observeQtPointer(point);
            emit pointerObserved(point.x(), point.y());
        }
    } else if (event->type() == QEvent::TouchCancel || event->type() == QEvent::WindowDeactivate) {
        m_relativePressCandidate = false;
        finishRelativeEstimate(QStringLiteral("cancel"));
        cancelContact();
    } else if (!m_touchActive && (event->type() == QEvent::MouseButtonPress
                                 || event->type() == QEvent::MouseButtonDblClick)) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->source() == Qt::MouseEventNotSynthesized) {
            finishRelativeEstimate(QString());
            m_lastQtValid = false;
            m_relativePressCandidate = m_relativePointerEnabled && m_window->isActive()
                    && mouse->button() == Qt::LeftButton;
            m_relativePressStart = mouse->localPos();
            if (m_relativePressCandidate) {
                m_relativeQtAnchor = m_relativePressStart;
                startRelativeEstimate(m_relativeQtAnchor);
            }
            if (mouse->button() == Qt::LeftButton)
                takeRecentMousePress();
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
        if (mouse->source() == Qt::MouseEventNotSynthesized && mouse->buttons() == Qt::NoButton) {
            if (m_relativePressCandidate && mouse->button() == Qt::LeftButton
                    && QLineF(mouse->localPos(), m_relativePressStart).length()
                       < QGuiApplication::styleHints()->startDragDistance()) {
                m_relativeQtAnchor = mouse->localPos();
                m_relativePointer->readPending();
            } else {
                finishRelativeEstimate(QStringLiteral("gesture"));
            }
            m_relativePressCandidate = false;
            setContactActive(false);
            if (m_relativePointerEnabled && !m_estimating) {
                observeQtPointer(mouse->localPos());
                emit pointerObserved(mouse->localPos().x(), mouse->localPos().y());
            }
        }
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
