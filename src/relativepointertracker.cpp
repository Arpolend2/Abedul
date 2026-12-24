#include "relativepointertracker.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <QStringList>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace {
const int BitsPerLong = sizeof(unsigned long) * 8;
const int HighResolutionWheel = 0x0b;
const qreal FirstBinSpeed = 0.25;
const qreal TrustedRawCounts = 40;
const qreal MaximumRawCounts = 3000;

bool hasBit(const unsigned long *bits, int bit)
{
    return (bits[bit / BitsPerLong] & (1UL << (bit % BitsPerLong))) != 0;
}

// Avoids opening keyboards just to find out that they cannot move a pointer.
bool sysfsAllowsRelativeMouse(const QString &entry)
{
    QFile file(QStringLiteral("/sys/class/input/%1/device/capabilities/rel").arg(entry));
    if (!file.open(QIODevice::ReadOnly))
        return true;
    const QList<QByteArray> words = file.readAll().trimmed().split(' ');
    bool ok = false;
    const qulonglong lowest = words.isEmpty() ? 0 : words.last().toULongLong(&ok, 16);
    return ok && (lowest & 0x3) == 0x3;
}

bool isRelativeMouse(int fd, QString &error, bool &hasWheel)
{
    unsigned long eventBits[(EV_MAX + BitsPerLong) / BitsPerLong] = {};
    unsigned long relativeBits[(REL_MAX + BitsPerLong) / BitsPerLong] = {};
    unsigned long keyBits[(KEY_MAX + BitsPerLong) / BitsPerLong] = {};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(eventBits)), eventBits) < 0
            || ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relativeBits)), relativeBits) < 0
            || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) < 0) {
        error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    if (!hasBit(eventBits, EV_REL) || !hasBit(eventBits, EV_KEY)
            || !hasBit(relativeBits, REL_X) || !hasBit(relativeBits, REL_Y)
            || !hasBit(keyBits, BTN_LEFT))
        return false;
    for (int key = 0; key < BTN_MISC; ++key) {
        if (hasBit(keyBits, key))
            return false;
    }
    hasWheel = hasBit(relativeBits, REL_WHEEL) || hasBit(relativeBits, HighResolutionWheel);
    return true;
}

qreal binCenter(int bin)
{
    return FirstBinSpeed * std::pow(2.0, bin - 0.5);
}
}

void RelativeWheelDelta::add(int code, int value)
{
    if (code == REL_WHEEL)
        m_coarse += value;
    else if (code == HighResolutionWheel) {
        m_highResolution += value;
        m_hasHighResolution = true;
    }
}

int RelativeWheelDelta::take()
{
    const int delta = m_hasHighResolution ? m_highResolution : m_coarse * 120;
    m_coarse = 0;
    m_highResolution = 0;
    m_hasHighResolution = false;
    return delta;
}

int RelativePointerGain::binFor(qreal speed)
{
    if (!(speed >= FirstBinSpeed))
        return 0;
    const int bin = int(std::floor(std::log2(speed / FirstBinSpeed))) + 1;
    return qBound(0, bin, BinCount - 1);
}

bool RelativePointerGain::trusted(int bin) const
{
    return m_raw[bin] >= TrustedRawCounts;
}

qreal RelativePointerGain::ratio(int bin) const
{
    return qBound<qreal>(0.1, m_displacement[bin] / m_raw[bin], 20);
}

void RelativePointerGain::addSample(qreal speed, qreal rawLength, qreal displacement)
{
    if (!(rawLength > 0) || !(displacement >= 0))
        return;
    const int bin = binFor(speed);
    m_raw[bin] += rawLength;
    m_displacement[bin] += displacement;
    if (m_raw[bin] > MaximumRawCounts) {
        m_raw[bin] /= 2;
        m_displacement[bin] /= 2;
    }
}

qreal RelativePointerGain::gain(qreal speed) const
{
    const int bin = binFor(speed);
    if (trusted(bin))
        return ratio(bin);
    int lower = bin - 1;
    while (lower >= 0 && !trusted(lower))
        --lower;
    int upper = bin + 1;
    while (upper < BinCount && !trusted(upper))
        ++upper;
    if (lower >= 0 && upper < BinCount) {
        const qreal position = (std::log(qMax(speed, qreal(1e-3))) - std::log(binCenter(lower)))
                / (std::log(binCenter(upper)) - std::log(binCenter(lower)));
        const qreal t = qBound<qreal>(0, position, 1);
        return ratio(lower) + (ratio(upper) - ratio(lower)) * t;
    }
    if (lower >= 0)
        return ratio(lower);
    if (upper < BinCount)
        return ratio(upper);
    return 1;
}

QVariantList RelativePointerGain::toVariant() const
{
    QVariantList values;
    for (int bin = 0; bin < BinCount; ++bin)
        values << m_raw[bin] << m_displacement[bin];
    return values;
}

void RelativePointerGain::fromVariant(const QVariantList &values)
{
    if (values.size() != 2 * BinCount)
        return;
    for (int bin = 0; bin < BinCount; ++bin) {
        const qreal raw = values.at(2 * bin).toReal();
        const qreal displacement = values.at(2 * bin + 1).toReal();
        if (raw >= 0 && raw <= MaximumRawCounts && displacement >= 0) {
            m_raw[bin] = raw;
            m_displacement[bin] = displacement;
        }
    }
}

QString RelativePointerGain::describe() const
{
    QStringList bins;
    for (int bin = 0; bin < BinCount; ++bin)
        bins << (trusted(bin) ? QString::number(ratio(bin), 'f', 2) : QStringLiteral("-"));
    return bins.join(QLatin1Char(','));
}

struct RelativePointerTracker::Device
{
    int fd;
    dev_t node;
    QString key;
    QSocketNotifier *notifier;
    int dx;
    int dy;
    RelativeWheelDelta wheel;
    bool hasWheel;
    bool monotonicClock;
    qint64 leftPressTimeMs = -1;
    bool dropping;
};

RelativePointerTracker::RelativePointerTracker(QObject *parent)
    : QObject(parent)
{
    connect(&m_deviceWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        if (!m_deviceWatcher.directories().isEmpty()) {
            readPending();
            if (!m_deviceWatcher.directories().isEmpty())
                open();
        }
    });
}

RelativePointerTracker::~RelativePointerTracker()
{
    close();
}

bool RelativePointerTracker::isOpen() const
{
    return !m_devices.isEmpty();
}

bool RelativePointerTracker::hasWheelDevices() const
{
    for (const Device *device : m_devices) {
        if (device->hasWheel)
            return true;
    }
    return false;
}

void RelativePointerTracker::open()
{
    const QDir directory(QStringLiteral("/dev/input"));
    if (directory.exists() && m_deviceWatcher.directories().isEmpty()
            && !m_deviceWatcher.addPath(directory.absolutePath())) {
        qWarning() << "Cannot watch mouse device connections:" << directory.absolutePath();
        emit diagnostic(QStringLiteral("relative-pointer watch-error path=%1").arg(directory.absolutePath()));
    }
    const QStringList entries = directory.entryList(QStringList() << QStringLiteral("event*"),
                                                     QDir::Files | QDir::System | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        if (!sysfsAllowsRelativeMouse(entry))
            continue;
        const QByteArray path = QFile::encodeName(directory.filePath(entry));
        struct stat status;
        if (stat(path.constData(), &status) != 0 || !S_ISCHR(status.st_mode))
            continue;
        bool known = false;
        for (const Device *device : m_devices)
            known = known || device->node == status.st_rdev;
        if (known)
            continue;
        const int fd = ::open(path.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            if (!m_reportedUnavailable) {
                const QString error = QString::fromLocal8Bit(strerror(errno));
                qWarning() << "Cannot open mouse input device:" << entry << error;
                emit diagnostic(QStringLiteral("relative-pointer open-error=%1 error=%2").arg(entry, error));
            }
            continue;
        }
        QString error;
        bool hasWheel = false;
        if (!isRelativeMouse(fd, error, hasWheel)) {
            if (!error.isEmpty() && !m_reportedUnavailable) {
                qWarning() << "Cannot inspect input capabilities:" << entry << error;
                emit diagnostic(QStringLiteral("relative-pointer probe-error=%1 error=%2").arg(entry, error));
            }
            ::close(fd);
            continue;
        }
        struct input_id id;
        memset(&id, 0, sizeof(id));
        ioctl(fd, EVIOCGID, &id);
        Device *device = new Device;
        device->fd = fd;
        device->node = status.st_rdev;
        device->key = QStringLiteral("%1-%2-%3").arg(id.bustype, 4, 16, QLatin1Char('0'))
                .arg(id.vendor, 4, 16, QLatin1Char('0')).arg(id.product, 4, 16, QLatin1Char('0'));
        device->dx = 0;
        device->dy = 0;
        device->hasWheel = hasWheel;
        const int clockId = CLOCK_MONOTONIC;
        device->monotonicClock = ioctl(fd, EVIOCSCLOCKID, &clockId) == 0;
        if (!device->monotonicClock)
            emit diagnostic(QStringLiteral("relative-pointer clock-error device=%1 error=%2")
                            .arg(device->key, QString::fromLocal8Bit(strerror(errno))));
        device->dropping = false;
        device->notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(device->notifier, &QSocketNotifier::activated, this, [this, device](int) {
            readDevice(device);
        });
        m_devices.append(device);
        emit diagnostic(QStringLiteral("relative-pointer opened=%1 device=%2").arg(entry, device->key));
    }
    if (m_devices.isEmpty()) {
        if (!m_reportedUnavailable) {
            qWarning() << "No accessible dedicated relative mouse input device";
            emit diagnostic(QStringLiteral("relative-pointer unavailable"));
        }
        m_reportedUnavailable = true;
    } else {
        m_reportedUnavailable = false;
    }
}

void RelativePointerTracker::close()
{
    if (!m_deviceWatcher.directories().isEmpty())
        m_deviceWatcher.removePaths(m_deviceWatcher.directories());
    while (!m_devices.isEmpty())
        removeDevice(m_devices.first());
}

void RelativePointerTracker::removeDevice(Device *device)
{
    if (!m_devices.removeOne(device))
        return;
    device->notifier->setEnabled(false);
    device->notifier->deleteLater();
    ::close(device->fd);
    delete device;
}

void RelativePointerTracker::readPending()
{
    const QList<Device *> devices = m_devices;
    for (Device *device : devices) {
        if (m_devices.contains(device))
            readDevice(device);
    }
}

void RelativePointerTracker::readDevice(Device *device)
{
    struct input_event events[32];
    for (;;) {
        const ssize_t count = read(device->fd, events, sizeof(events));
        if (count < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;
            if (errno == EINTR)
                continue;
            const QString error = QString::fromLocal8Bit(strerror(errno));
            emit diagnostic(QStringLiteral("relative-pointer closed device=%1 error=%2").arg(device->key, error));
            removeDevice(device);
            emit inputDropped();
            return;
        }
        if (count == 0 || count % sizeof(input_event) != 0) {
            emit diagnostic(QStringLiteral("relative-pointer closed device=%1 incomplete").arg(device->key));
            removeDevice(device);
            emit inputDropped();
            return;
        }
        const int eventCount = int(count / sizeof(input_event));
        for (int i = 0; i < eventCount; ++i) {
            const input_event &event = events[i];
            if (event.type == EV_SYN && event.code == SYN_DROPPED) {
                device->dropping = true;
                device->dx = 0;
                device->dy = 0;
                device->wheel.take();
                device->leftPressTimeMs = -1;
                emit diagnostic(QStringLiteral("relative-pointer overflow device=%1").arg(device->key));
                emit inputDropped();
                if (!m_devices.contains(device))
                    return;
            } else if (event.type == EV_REL && event.code == REL_X) {
                device->dx += event.value;
            } else if (event.type == EV_REL && event.code == REL_Y) {
                device->dy += event.value;
            } else if (event.type == EV_REL
                       && (event.code == REL_WHEEL || event.code == HighResolutionWheel)) {
                device->wheel.add(event.code, event.value);
            } else if (!device->dropping && device->monotonicClock
                       && event.type == EV_KEY && event.code == BTN_LEFT && event.value == 1) {
                device->leftPressTimeMs = qint64(event.time.tv_sec) * 1000 + event.time.tv_usec / 1000;
            } else if (event.type == EV_SYN && event.code == SYN_REPORT) {
                const int dx = device->dx;
                const int dy = device->dy;
                const int wheelDelta = device->wheel.take();
                const qint64 leftPressTimeMs = device->leftPressTimeMs;
                const bool dropping = device->dropping;
                device->dx = 0;
                device->dy = 0;
                device->leftPressTimeMs = -1;
                device->dropping = false;
                if (leftPressTimeMs >= 0) {
                    emit leftPressed(leftPressTimeMs);
                    if (!m_devices.contains(device))
                        return;
                }
                if (!dropping && (dx || dy)) {
                    const qint64 timeUs = qint64(event.time.tv_sec) * 1000000 + event.time.tv_usec;
                    emit motion(device->key, dx, dy, timeUs);
                    if (!m_devices.contains(device))
                        return;
                }
                if (!dropping && wheelDelta) {
                    emit wheel(device->key, wheelDelta);
                    if (!m_devices.contains(device))
                        return;
                }
            }
        }
    }
}