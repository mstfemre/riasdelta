#pragma once

#include <QObject>
#include <QTimer>

#include "battery.h"

class Audio;

// What happens to the headset while nobody is looking at the window: the app
// keeps running in the background (autostarted with --hide), and this class
// turns battery and connection changes into desktop notifications and, if
// wanted, moves sound to the laptop while the headset is off.
//
// The receiver stays plugged in and its sound card stays present when the
// headset is switched off, runs flat or walks out of range, so without this
// the sound silently goes nowhere.
class Alerts : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool notifications READ notifications WRITE setNotifications NOTIFY changed)
    Q_PROPERTY(bool speakerFallback READ speakerFallback WRITE setSpeakerFallback NOTIFY changed)

public:
    enum Event { Connected, Disconnected, Low, ReceiverHung };
    Q_ENUM(Event)

    // The decisions, without timers or side effects, so tests can drive them.
    struct Tracker {
        enum Link { Unknown, On, Off };
        Link link = Unknown;
        int warnedAt = 101;  // lowest threshold already warned about
        bool hungWarned = false;

        // A settled battery state (an Off has already lasted DisconnectDelay).
        // Returns the events to announce; Low carries the threshold in *low.
        QList<Event> update(Battery::State state, int level, int *low = nullptr);
    };
    static constexpr int Thresholds[] = {20, 10, 5};
    // ms an "off" must last: longer than two background polls, so a headset
    // that comes straight back is seen before anything is announced.
    static constexpr int DisconnectDelay = 8000;

    Alerts(Battery *battery, Audio *audio, const QString &settingsFile = {}, bool live = true,
           QObject *parent = nullptr);

    bool notifications() const { return m_notifications; }
    void setNotifications(bool on);
    bool speakerFallback() const { return m_speakerFallback; }
    void setSpeakerFallback(bool on);

signals:
    void changed();
    // Every event settled, whether or not a notification is shown.
    void announced(Alerts::Event event, int level);

private:
    void batteryChanged();
    void settle();
    void notify(const QString &title, const QString &body, bool urgent);
    void save();

    Battery *m_battery;
    Audio *m_audio;
    QString m_settingsFile;
    bool m_live;  // false: no notifications, no sound moves, no settings writes (screenshots)
    bool m_notifications = true, m_speakerFallback = false;
    Tracker m_tracker;
    QTimer m_offDelay;
};
