#pragma once

#include <QObject>
#include <QList>
#include <QFileSystemWatcher>
#include <QString>
#include <QVariantList>

#include <sys/types.h>

class QSocketNotifier;

class RelativeWheelDelta
{
public:
    void add(int code, int value);
    int take();

private:
    int m_coarse = 0;
    int m_highResolution = 0;
    bool m_hasHighResolution = false;
};

// Learns how far the compositor moves the cursor per raw mouse count at a given speed.
class RelativePointerGain
{
public:
    static const int BinCount = 8;

    void addSample(qreal speed, qreal rawLength, qreal displacement);
    qreal gain(qreal speed) const;
    QVariantList toVariant() const;
    void fromVariant(const QVariantList &values);
    QString describe() const;

private:
    static int binFor(qreal speed);
    bool trusted(int bin) const;
    qreal ratio(int bin) const;
    qreal m_raw[BinCount] = {};
    qreal m_displacement[BinCount] = {};
};

class RelativePointerTracker : public QObject
{
    Q_OBJECT
public:
    explicit RelativePointerTracker(QObject *parent = nullptr);
    ~RelativePointerTracker() override;

    bool isOpen() const;
    bool hasWheelDevices() const;
    void open();
    void close();
    void readPending();

signals:
    void motion(const QString &device, int dx, int dy, qint64 timeUs);
    void wheel(const QString &device, int angleDelta);
    void leftPressed(qint64 monotonicTimeMs);
    void inputDropped();
    void diagnostic(const QString &message);

private:
    struct Device;
    void readDevice(Device *device);
    void removeDevice(Device *device);
    QList<Device *> m_devices;
    QFileSystemWatcher m_deviceWatcher;
    bool m_reportedUnavailable = false;
};
