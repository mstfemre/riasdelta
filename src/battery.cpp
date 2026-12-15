#include "battery.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

namespace {
constexpr int ReportSize = 64;
constexpr int SlowPoll = 30 * 1000;
constexpr int FastPoll = 2 * 1000;
constexpr int BackgroundPoll = 3 * 1000;
constexpr int ConfirmDelay = 600;
constexpr int WriteAttempts = 3;
constexpr int RetryDelay = 2000;  // ms, then twice that
constexpr int AnswerWait = 1500;  // ms for a late answer to a failed write
}

Battery::Battery(const QString &sysClassHidraw, const QString &devDirectory, QObject *parent)
    : QObject(parent), m_sys(sysClassHidraw), m_dev(devDirectory) {
    // The receiver answers from what the headset last told it (in a couple of
    // ms, without using the radio link), so asking is cheap. Every 30 s keeps a
    // known level current; while there is no level yet (headset off, or on
    // but not reported yet) it asks every 2 s with the window open and every
    // 3 s in the background, because nothing arrives unasked when the headset
    // connects. Coming back to the window asks at once.
    m_poll.setInterval(SlowPoll);
    connect(&m_poll, &QTimer::timeout, this, &Battery::query);
    m_answerTimeout.setSingleShot(true);
    m_answerTimeout.setInterval(1500);
    connect(&m_answerTimeout, &QTimer::timeout, this, [this] {
        if (m_state == Waiting)
            setState(HeadsetOff);
    });
    // An answer that needs confirming is asked again soon.
    m_confirm.setSingleShot(true);
    m_confirm.setInterval(ConfirmDelay);
    connect(&m_confirm, &QTimer::timeout, this, &Battery::query);
    // A failed write is tried again before the receiver counts as hung.
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Battery::rescan);
    m_hungCheck.setSingleShot(true);
    connect(&m_hungCheck, &QTimer::timeout, this, &Battery::declareHung);
    // While the receiver is missing or hung, look for it again now and then:
    // only sysfs is read, so this costs nothing and never touches the device.
    m_watch.setInterval(3 * 1000);
    connect(&m_watch, &QTimer::timeout, this, &Battery::rescan);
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

QString Battery::hidDevice(const QString &sysClassHidraw, const QString &node) {
    return QFileInfo(QFileInfo(sysClassHidraw + "/" + node + "/device").canonicalFilePath()).fileName();
}

void Battery::rescan() {
    const QString node = findControlNode(m_sys);
    if (node.isEmpty()) {
        close();
        forgetFailures();
        m_device.clear();
        m_hungDevice.clear();
        setState(NoDongle);
        m_watch.start();
        return;
    }
    // A hung receiver makes every write block for the USB timeout (seconds,
    // on the UI thread) and then fail, so it is left alone until it is
    // enumerated again: unplugged and back, or reset.
    if (m_state == Unresponsive && !m_hungDevice.isEmpty() && hidDevice(m_sys, node) == m_hungDevice)
        return;
    m_watch.stop();
    m_hungDevice.clear();
    const QString path = m_dev + "/" + node;
    if (m_fd >= 0 && path == m_device) {
        // Same receiver: just ask again, so coming back to the window always
        // shows the level as of now.
        query();
        return;
    }
    close();
    // A receiver plugged in anew starts with a clean slate.
    if (m_writeFailures && hidDevice(m_sys, node) != m_failingDevice)
        forgetFailures();
    m_device = path;
    m_fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        forgetFailures();
        setState(errno == EACCES || errno == EPERM ? NoPermission : NoDongle);
        m_watch.start();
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
    m_confirm.stop();
    m_judge = {};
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
        const ssize_t written = writeForTests ? writeForTests(m_fd, report.constData(), report.size())
                                              : ::write(m_fd, report.constData(), report.size());
        if (written < 0) {
            // Never rescan from here: the node is usually still listed, so
            // rescan would query again and recurse until the stack runs out.
            writeFailed(errno);
            return;
        }
    }
    // An off headset stays shown as off while it is asked again; only the
    // answer moves it on.
    if (m_state != Known && m_state != HeadsetOff)
        setState(Waiting);
    m_answerTimeout.start();
    // A verdict on earlier failures waits for this answer too.
    if (m_hungCheck.isActive())
        m_hungCheck.start(AnswerWait);
}

void Battery::writeFailed(int error) {
    if (error == ENODEV) {
        // Unplugged under us; the watch picks it up when it is back.
        close();
        forgetFailures();
        m_device.clear();
        setState(NoDongle);
        m_watch.start();
        return;
    }
    if (m_writeFailures++ == 0) {
        m_onlyTimeouts = true;
        m_failingDevice = hidDevice(m_sys, QFileInfo(m_device).fileName());
    }
    m_onlyTimeouts = m_onlyTimeouts && error == ETIMEDOUT;
    // While the headset is off the receiver now and then fails a write with
    // EPROTO, yet takes it and answers: the node stays open so that answer
    // still arrives (and clears the count). A write that timed out has blocked
    // for seconds, so that node is opened afresh.
    if (error == ETIMEDOUT)
        close();
    if (m_writeFailures < WriteAttempts) {
        // One failure is not a hung receiver yet: ask again a little later.
        m_retry.start(RetryDelay * m_writeFailures);
        return;
    }
    // The last one may still be answered: judge once that had its chance.
    m_hungCheck.start(m_fd >= 0 ? AnswerWait : 0);
}

// The receiver is gone (or can't be opened): a streak of failed writes no
// longer says anything about it.
void Battery::forgetFailures() {
    m_writeFailures = 0;
    m_hungCheck.stop();
    m_retry.stop();
}

void Battery::declareHung() {
    if (m_writeFailures < WriteAttempts)
        return;  // answered in the meantime
    m_writeFailures = 0;
    m_retry.stop();
    close();
    // Only timeouts are the firmware hang that a replug alone cures, and every
    // further write would block for seconds, so that receiver is left alone;
    // after other errors the watch keeps trying and the app comes back by
    // itself once it answers.
    m_hungDevice = m_onlyTimeouts ? hidDevice(m_sys, QFileInfo(m_device).fileName()) : QString();
    setState(Unresponsive);
    m_watch.start();
}

void Battery::readReports() {
    char buffer[ReportSize + 1];
    for (;;) {
        const ssize_t n = ::read(m_fd, buffer, sizeof buffer);
        if (n <= 0) {
            // 0 is end of file: the node went away (a real hidraw node never
            // reads empty); reading on would spin forever.
            if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
                // Gone: say so now. Still listed: open it afresh a little
                // later, not straight away, or a node that keeps failing
                // reads would be reopened in a tight loop.
                close();
                if (findControlNode(m_sys).isEmpty())
                    rescan();
                else
                    m_retry.start(RetryDelay);
            }
            return;
        }
        const Reading reading = parseReport(QByteArray(buffer, int(n)));
        if (!reading.valid)
            continue;
        // Answered: whatever failed before was not a hang.
        m_writeFailures = 0;
        m_hungCheck.stop();
        m_retry.stop();
        m_answerTimeout.stop();
        if (m_judge.judge(m_state, m_level, reading) == Judge::AskAgain) {
            m_confirm.start();
            continue;
        }
        if (reading.headsetOff) {
            setState(HeadsetOff);
            continue;
        }
        const bool moved = reading.level != m_level;
        m_level = reading.level;
        if (moved || m_state != Known) {
            m_state = Known;
            updatePollRate();
            emit changed();
        }
    }
}

Battery::Judge::Verdict Battery::Judge::judge(State current, int knownLevel, const Reading &reading) {
    if (reading.headsetOff) {
        pendingDrop = -1;
        if (current == Known && ++offStreak < OffConfirmations)
            return AskAgain;
        offStreak = 0;
        return Accept;
    }
    offStreak = 0;
    if (current == Known && knownLevel >= 0 && reading.level < knownLevel - SuspiciousDrop) {
        // Believed when the next answer says (about) the same.
        if (pendingDrop >= 0 && std::abs(reading.level - pendingDrop) <= 2) {
            pendingDrop = -1;
            return Accept;
        }
        pendingDrop = reading.level;
        return AskAgain;
    }
    pendingDrop = -1;
    return Accept;
}

void Battery::setState(State state) {
    if (state == m_state)
        return;
    m_state = state;
    if (state != Known)
        m_level = -1;
    updatePollRate();
    emit changed();
}

void Battery::setEager(bool on) {
    if (on == m_eager) return;
    m_eager = on;
    updatePollRate();
    emit eagerChanged();
}

void Battery::updatePollRate() {
    const int interval = m_state == Known ? SlowPoll : m_eager ? FastPoll : BackgroundPoll;
    if (m_poll.interval() == interval)
        return;
    m_poll.setInterval(interval);
    // Restart only a running timer (an open receiver); a closed one stays off.
    if (m_poll.isActive())
        m_poll.start();
}

// ---- protocol ----------------------------------------------------------------
// The receiver speaks the ROG headset protocol of the Delta II and Pelta, minus
// their 0xCC report ID, so every byte sits one place earlier: "12 07" (get,
// status) is answered with "12 07 00 00 xx LL", LL the level in percent. 0xFE
// there means the headset has not reported yet (it is off or just woke). An
// answer of FF AA is the firmware saying it has nothing to answer with, which
// happens while the headset is off.
//
// Nothing says whether it is charging: on the cable (charge light on) the
// answer is byte for byte the same, 12 08 (charging, on the Delta II) goes
// unanswered, no other 12 xx is answered but 12 00 (firmware), and nothing
// arrives unasked. The level is not even updated while charging (it kept
// falling on the cable), so charging can't be inferred from it either.
// 0 is taken as "no level" too: see parseReport.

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
    // A running headset never reports 0 %: it switches itself off first. 0
    // is what a headset that is going away or not yet reporting says.
    if (level == 0 || level > 100)
        reading.headsetOff = true;
    else
        reading.level = level;
    return reading;
}
