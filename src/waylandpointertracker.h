#pragma once

#include <QObject>
#include <QPointer>
#include <QList>
#include <wayland-client.h>

class QQuickWindow;

class WaylandPointerTracker : public QObject
{
    Q_OBJECT
public:
    explicit WaylandPointerTracker(QQuickWindow *window, QObject *parent = nullptr);
    ~WaylandPointerTracker() override;
    void start();

signals:
    void positionChanged(qreal x, qreal y);

private:
    struct Seat;
    static void globalAdded(void *data, wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version);
    static void globalRemoved(void *data, wl_registry *registry, uint32_t name);
    static void capabilitiesChanged(void *data, wl_seat *seat, uint32_t capabilities);
    static void pointerEntered(void *data, wl_pointer *pointer, uint32_t serial,
                               wl_surface *surface, wl_fixed_t x, wl_fixed_t y);
    static void pointerLeft(void *data, wl_pointer *pointer, uint32_t serial, wl_surface *surface);
    static void pointerMoved(void *data, wl_pointer *pointer, uint32_t time, wl_fixed_t x, wl_fixed_t y);
    void updatePosition(Seat *seat, wl_fixed_t x, wl_fixed_t y);
    void removeSeat(Seat *seat);
    void dispatchPending();
    bool isWindowSurface(wl_surface *surface) const;

    QPointer<QQuickWindow> m_window;
    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    QList<Seat *> m_seats;
    bool m_dispatching = false;
};
