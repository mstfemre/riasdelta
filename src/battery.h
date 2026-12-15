#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <memory>
#include <sys/types.h>

// Battery level of the headset, read from the dongle's vendor HID interface
// (usage page FF00, 64-byte reports, interface 4 of 0B05:1A31). Reading needs
// access to its /dev/hidraw node, which the package's udev rule grants to the
// logged-in user.
class Battery : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(int level READ level NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    // Ask every 2 s while there is no level (window open) instead of every 5 s.
    Q_PROPERTY(bool eager READ eager WRITE setEager NOTIFY eagerChanged)

public:
    enum State {
        NoDongle,      // the receiver is not plugged in
        NoPermission,  // found, but /dev/hidrawN is root-only (udev rule missing)
        Waiting,       // asked, no answer yet
        HeadsetOff,    // the receiver answered that the headset is not connected
        Known,         // level is valid
        Unresponsive,  // the receiver is there but does not take requests (hung firmware)
    };
    Q_ENUM(State)

    struct Reading {
        bool valid = false;
        bool headsetOff = false;
        int level = -1;
    };

    // Whether an answer can be believed, without timers, so tests can drive
    // it. A headset that is on now and then gets a "no level" or an odd low
    // level back for a moment (radio hiccup, the headset busy); taken at face
    // value that announced "disconnected" or "battery almost empty" while it
    // was on. So, while the level is known, "off" has to be answered
    // OffConfirmations times in a row, and a sudden drop twice, before they
    // count; the app asks again quickly in between.
    struct Judge {
        enum Verdict { Accept, AskAgain };
        static constexpr int OffConfirmations = 3;
        static constexpr int SuspiciousDrop = 10;  // percent at once
        int offStreak = 0;
        int pendingDrop = -1;
        Verdict judge(State current, int knownLevel, const Reading &reading);
    };

    explicit Battery(const QString &sysClassHidraw = "/sys/class/hidraw", const QString &devDirectory = "/dev",
                     QObject *parent = nullptr);
    ~Battery() override;

    State state() const { return m_state; }
    int level() const { return m_level; }
    QString device() const { return m_device; }
    bool eager() const { return m_eager; }
    void setEager(bool on);

    // Look for the receiver again (it was plugged in, or permissions changed).
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void query();

    // Pure parts, for tests.
    static QString findControlNode(const QString &sysClassHidraw);
    // Name of the HID device behind a hidraw node ("0003:0B05:1A31.0004"); its
    // sequence number changes whenever the receiver is enumerated again.
    static QString hidDevice(const QString &sysClassHidraw, const QString &node);
    static QList<QByteArray> queries();
    static Reading parseReport(const QByteArray &report);
    // Stands in for write(2) on the receiver when set (tests).
    static inline ssize_t (*writeForTests)(int fd, const void *data, size_t size) = nullptr;

signals:
    void changed();
    void eagerChanged();

private:
    void close();
    void setState(State state);
    void updatePollRate();
    void readReports();
    void writeFailed(int error);
    void declareHung();
    void forgetFailures();

    QString m_sys, m_dev, m_device, m_hungDevice;
    QString m_failingDevice;  // HID device the current streak of failed writes is about
    int m_writeFailures = 0;
    bool m_onlyTimeouts = true;  // every failure since the last answer timed out
    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
    State m_state = NoDongle;
    int m_level = -1;
    bool m_eager = true;
    Judge m_judge;
    QTimer m_poll, m_answerTimeout, m_watch, m_confirm, m_retry, m_hungCheck;
};
