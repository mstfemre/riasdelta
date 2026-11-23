#include "battery.h"

#include <QDir>
#include <QFile>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {
constexpr int ReportSize = 64;
}

Battery::Battery(const QString &sysClassHidraw, const QString &devDirectory, QObject *parent)
    : QObject(parent), m_sys(sysClassHidraw), m_dev(devDirectory) {
    // The headset reports its level slowly and it changes slowly; once a
    // minute is plenty and keeps the radio link quiet.
    m_poll.setInterval(60 * 1000);
    connect(&m_poll, &QTimer::timeout, this, &Battery::query);
    m_answerTimeout.setSingleShot(true);
    m_answerTimeout.setInterval(1500);
    connect(&m_answerTimeout, &QTimer::timeout, this, [this] {
        if (m_state == Waiting)
            setState(HeadsetOff);
    });
    rescan();
}

Battery::~Battery() { close(); }

// The receiver has two HID interfaces: media keys (consumer page) and a
// vendor-defined one (usage page FF00) that carries the headset's status. The
// vendor one is told apart by its report descriptor, which starts with
// "Usage Page (Vendor FF00)" = 06 00 FF.
QString Battery::findControlNode(const QString &sysClassHidraw) {
    const auto entries = QDir(sysClassHidraw).entryList({"hidraw*"}, QDir::Dirs | QDir::System, QDir::Name);
    for (const auto &entry : entries) {
        QFile uevent(sysClassHidraw + "/" + entry + "/device/uevent");
        if (!uevent.open(QIODevice::ReadOnly) || !uevent.readAll().toUpper().contains("HID_ID=0003:00000B05:00001A31"))
            continue;
        QFile descriptor(sysClassHidraw + "/" + entry + "/device/report_descriptor");
        if (descriptor.open(QIODevice::ReadOnly) && descriptor.read(3) == QByteArray("\x06\x00\xff", 3))
            return entry;
    }
    return {};
}

void Battery::rescan() {
    const QString node = findControlNode(m_sys);
    if (node.isEmpty()) {
        close();
        m_device.clear();
        setState(NoDongle);
        return;
    }
    const QString path = m_dev + "/" + node;
    if (m_fd >= 0 && path == m_device)
        return;
    close();
    m_device = path;
    m_fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        setState(errno == EACCES || errno == EPERM ? NoPermission : NoDongle);
        return;
    }
    m_notifier = std::make_unique<QSocketNotifier>(m_fd, QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, &Battery::readReports);
    m_poll.start();
    query();
}

void Battery::close() {
    m_poll.stop();
    m_answerTimeout.stop();
    m_notifier.reset();
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = -1;
}

void Battery::query() {
    if (m_fd < 0)
        return;
    for (const QByteArray &payload : queries()) {
        // The interface has no report IDs, so hidraw wants a leading 0.
        QByteArray report(ReportSize + 1, '\0');
        report.replace(1, payload.size(), payload);
        if (::write(m_fd, report.constData(), report.size()) < 0) {
            // The receiver went away under us.
            rescan();
            return;
        }
    }
    if (m_state != Known)
        setState(Waiting);
    m_answerTimeout.start();
}

void Battery::readReports() {
    char buffer[ReportSize + 1];
    for (;;) {
        const ssize_t n = ::read(m_fd, buffer, sizeof buffer);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                rescan();
            return;
        }
        const Reading reading = parseReport(QByteArray(buffer, int(n)));
        if (!reading.valid)
            continue;
        m_answerTimeout.stop();
        if (reading.headsetOff) {
            setState(HeadsetOff);
            continue;
        }
        const bool charging = inferCharging(m_level, reading.level, m_charging);
        const bool moved = reading.level != m_level || charging != m_charging;
        m_level = reading.level;
        m_charging = charging;
        if (moved || m_state != Known) {
            m_state = Known;
            emit changed();
        }
    }
}

void Battery::setState(State state) {
    if (state == m_state)
        return;
    m_state = state;
    if (state != Known) {
        m_level = -1;
        m_charging = false;
    }
    emit changed();
}

// ---- protocol ----------------------------------------------------------------
// The receiver speaks the ROG headset protocol of the Delta II and Pelta, minus
// their 0xCC report ID, so every byte sits one place earlier: "12 07" (get,
// status) is answered with "12 07 00 00 xx LL", LL the level in percent. 0xFE
// there means the headset has not reported yet (it is off or just woke). An
// answer of FF AA is the firmware saying it has nothing to answer with, which
// happens while the headset is off.
//
// Nothing says whether it is charging: on the cable the answer is byte for
// byte the same, 12 08 (charging, on the Delta II) goes unanswered, and no
// other 12 xx is answered but 12 00 (firmware). So charging is inferred from
// the level rising (inferCharging).

QList<QByteArray> Battery::queries() {
    return {QByteArray("\x12\x07", 2)};
}

Battery::Reading Battery::parseReport(const QByteArray &report) {
    Reading reading;
    if (report.size() >= 2 && quint8(report[0]) == 0xFF && quint8(report[1]) == 0xAA) {
        reading.valid = true;
        reading.headsetOff = true;
        return reading;
    }
    if (report.size() < 6 || quint8(report[0]) != 0x12 || quint8(report[1]) != 0x07)
        return reading;
    reading.valid = true;
    const int level = quint8(report[5]);
    if (level > 100)
        reading.headsetOff = true;
    else
        reading.level = level;
    return reading;
}

bool Battery::inferCharging(int previousLevel, int level, bool wasCharging) {
    if (previousLevel < 0 || level < 0)
        return wasCharging && level >= 0;
    if (level > previousLevel)
        return true;
    if (level < previousLevel)
        return false;
    return wasCharging;
}
