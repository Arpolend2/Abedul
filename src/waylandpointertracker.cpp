#include "waylandpointertracker.h"

#include <QAbstractEventDispatcher>
#include <QDebug>
#include <QGuiApplication>
#include <QQuickWindow>
#include <qpa/qplatformnativeinterface.h>
#include <private/qhighdpiscaling_p.h>

#include <cstring>

struct WaylandPointerTracker::Seat
{
    Seat(WaylandPointerTracker *owner, uint32_t globalName, wl_seat *waylandSeat)
        : tracker(owner), name(globalName), seat(waylandSeat) {}

    WaylandPointerTracker *tracker;
    uint32_t name;
    wl_seat *seat;
    wl_pointer *pointer = nullptr;
    wl_surface *surface = nullptr;
};

WaylandPointerTracker::WaylandPointerTracker(QQuickWindow *window, QObject *parent)
    : QObject(parent), m_window(window)
{
}

WaylandPointerTracker::~WaylandPointerTracker()
{
    while (!m_seats.isEmpty())
        removeSeat(m_seats.last());
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_queue)
        wl_event_queue_destroy(m_queue);
}

void WaylandPointerTracker::start()
{
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        return;
    QPlatformNativeInterface *native = QGuiApplication::platformNativeInterface();
    m_display = native
            ? static_cast<wl_display *>(native->nativeResourceForIntegration(QByteArrayLiteral("display")))
            : nullptr;
    if (!m_display) {
        qWarning() << "Cannot access the Wayland display for pointer tracking";
        return;
    }
    QAbstractEventDispatcher *dispatcher = QAbstractEventDispatcher::instance();
    if (!dispatcher) {
        qWarning() << "Cannot access the event dispatcher for Wayland pointer tracking";
        return;
    }
    m_queue = wl_display_create_queue(m_display);
    if (!m_queue) {
        qWarning() << "Cannot create the Wayland pointer event queue";
        return;
    }
    m_registry = wl_display_get_registry(m_display);
    if (!m_registry) {
        qWarning() << "Cannot access the Wayland registry for pointer tracking";
        return;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_registry), m_queue);
    static const wl_registry_listener listener = { globalAdded, globalRemoved };
    if (wl_registry_add_listener(m_registry, &listener, this) != 0) {
        qWarning() << "Cannot subscribe to the Wayland registry for pointer tracking";
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
        return;
    }
    connect(dispatcher, &QAbstractEventDispatcher::awake, this, &WaylandPointerTracker::dispatchPending);
    connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock, this, &WaylandPointerTracker::dispatchPending);
}

void WaylandPointerTracker::dispatchPending()
{
    if (m_dispatching || !m_registry)
        return;
    m_dispatching = true;
    if (wl_display_dispatch_queue_pending(m_display, m_queue) < 0)
        qWarning() << "Cannot dispatch Wayland pointer events";
    m_dispatching = false;
}

void WaylandPointerTracker::globalAdded(void *data, wl_registry *registry, uint32_t name,
                                        const char *interface, uint32_t version)
{
    if (std::strcmp(interface, "wl_seat") != 0)
        return;
    WaylandPointerTracker *tracker = static_cast<WaylandPointerTracker *>(data);
    wl_seat *seat = static_cast<wl_seat *>(
                wl_registry_bind(registry, name, &wl_seat_interface, qMin(version, uint32_t(5))));
    if (!seat) {
        qWarning() << "Cannot bind the Wayland seat for pointer tracking";
        return;
    }
    Seat *entry = new Seat(tracker, name, seat);
    static const wl_seat_listener listener = {
        capabilitiesChanged,
        [](void *, wl_seat *, const char *) {}
    };
    if (wl_seat_add_listener(seat, &listener, entry) != 0) {
        qWarning() << "Cannot subscribe to the Wayland seat for pointer tracking";
        tracker->m_seats.append(entry);
        tracker->removeSeat(entry);
        return;
    }
    tracker->m_seats.append(entry);
}

void WaylandPointerTracker::globalRemoved(void *data, wl_registry *, uint32_t name)
{
    WaylandPointerTracker *tracker = static_cast<WaylandPointerTracker *>(data);
    for (Seat *seat : tracker->m_seats) {
        if (seat->name == name) {
            tracker->removeSeat(seat);
            return;
        }
    }
}

void WaylandPointerTracker::capabilitiesChanged(void *data, wl_seat *seat, uint32_t capabilities)
{
    Seat *entry = static_cast<Seat *>(data);
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !entry->pointer) {
        entry->pointer = wl_seat_get_pointer(seat);
        if (!entry->pointer) {
            qWarning() << "Cannot access the Wayland pointer";
            return;
        }
        static const wl_pointer_listener listener = {
            pointerEntered, pointerLeft, pointerMoved,
            [](void *, wl_pointer *, uint32_t, uint32_t, uint32_t, uint32_t) {},
            [](void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {},
            [](void *, wl_pointer *) {},
            [](void *, wl_pointer *, uint32_t) {},
            [](void *, wl_pointer *, uint32_t, uint32_t) {},
            [](void *, wl_pointer *, uint32_t, int32_t) {}
        };
        if (wl_pointer_add_listener(entry->pointer, &listener, entry) != 0) {
            qWarning() << "Cannot subscribe to the Wayland pointer";
            if (wl_proxy_get_version(reinterpret_cast<wl_proxy *>(entry->pointer)) >= 3)
                wl_pointer_release(entry->pointer);
            else
                wl_pointer_destroy(entry->pointer);
            entry->pointer = nullptr;
        }
    } else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && entry->pointer) {
        entry->surface = nullptr;
        if (wl_proxy_get_version(reinterpret_cast<wl_proxy *>(entry->pointer)) >= 3)
            wl_pointer_release(entry->pointer);
        else
            wl_pointer_destroy(entry->pointer);
        entry->pointer = nullptr;
    }
}

bool WaylandPointerTracker::isWindowSurface(wl_surface *surface) const
{
    if (!surface || !m_window || !m_window->handle())
        return false;
    QPlatformNativeInterface *native = QGuiApplication::platformNativeInterface();
    return native && native->nativeResourceForWindow(QByteArrayLiteral("surface"), m_window) == surface;
}

void WaylandPointerTracker::pointerEntered(void *data, wl_pointer *, uint32_t,
                                           wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
{
    Seat *seat = static_cast<Seat *>(data);
    seat->surface = surface;
    seat->tracker->updatePosition(seat, x, y);
}

void WaylandPointerTracker::pointerLeft(void *data, wl_pointer *, uint32_t, wl_surface *)
{
    Seat *seat = static_cast<Seat *>(data);
    seat->surface = nullptr;
}

void WaylandPointerTracker::pointerMoved(void *data, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y)
{
    Seat *seat = static_cast<Seat *>(data);
    seat->tracker->updatePosition(seat, x, y);
}

void WaylandPointerTracker::updatePosition(Seat *seat, wl_fixed_t x, wl_fixed_t y)
{
    if (!isWindowSurface(seat->surface))
        return;
    const QPointF surfacePosition(wl_fixed_to_double(x), wl_fixed_to_double(y));
    const QPointF logicalPosition = QHighDpi::fromNativeLocalPosition(surfacePosition, m_window.data());
    const QMargins margins = m_window->frameMargins();
    emit positionChanged(logicalPosition.x() - margins.left(), logicalPosition.y() - margins.top());
}

void WaylandPointerTracker::removeSeat(Seat *seat)
{
    if (seat->pointer) {
        if (wl_proxy_get_version(reinterpret_cast<wl_proxy *>(seat->pointer)) >= 3)
            wl_pointer_release(seat->pointer);
        else
            wl_pointer_destroy(seat->pointer);
    }
    if (wl_proxy_get_version(reinterpret_cast<wl_proxy *>(seat->seat)) >= 5)
        wl_seat_release(seat->seat);
    else
        wl_seat_destroy(seat->seat);
    m_seats.removeOne(seat);
    delete seat;
}
