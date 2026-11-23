#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <memory>

// Battery level of the headset, read from the dongle's vendor HID interface
// (usage page FF00, 64-byte reports, interface 4 of 0B05:1A31). Reading needs
// access to its /dev/hidraw node, which the package's udev rule grants to the
// logged-in user.
class Battery : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(int level READ level NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)

public:
    enum State {
        NoDongle,      // the receiver is not plugged in
        NoPermission,  // found, but /dev/hidrawN is root-only (udev rule missing)
        Waiting,       // asked, no answer yet
        HeadsetOff,    // the receiver answered that the headset is not connected
        Known,         // level is valid
    };
    Q_ENUM(State)

    struct Reading {
        bool valid = false;
        bool headsetOff = false;
        int level = -1;
        bool charging = false;
    };

    explicit Battery(const QString &sysClassHidraw = "/sys/class/hidraw", const QString &devDirectory = "/dev",
                     QObject *parent = nullptr);
    ~Battery() override;

    State state() const { return m_state; }
    int level() const { return m_level; }
    bool charging() const { return m_charging; }
    QString device() const { return m_device; }

    // Look for the receiver again (it was plugged in, or permissions changed).
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void query();

    // Pure parts, for tests.
    static QString findControlNode(const QString &sysClassHidraw);
    static QList<QByteArray> queries();
    static Reading parseReport(const QByteArray &report);
    // The headset never says it is charging; a level that went up means it is,
    // one that went down means it is not, and an unchanged one keeps the guess.
    static bool inferCharging(int previousLevel, int level, bool wasCharging);

signals:
    void changed();

private:
    void close();
    void setState(State state);
    void readReports();

    QString m_sys, m_dev, m_device;
    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
    State m_state = NoDongle;
    int m_level = -1;
    bool m_charging = false;
    QTimer m_poll, m_answerTimeout;
};
