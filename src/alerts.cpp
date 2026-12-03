#include "alerts.h"

#include "audio.h"
#include "run.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

QList<Alerts::Event> Alerts::Tracker::update(Battery::State state, int level, int *low) {
    QList<Event> events;
    if (state == Battery::Unresponsive) {
        if (!hungWarned)
            events << ReceiverHung;
        hungWarned = true;
        return events;
    }
    hungWarned = false;

    if (state == Battery::NoDongle || state == Battery::NoPermission) {
        // Unplugged: PipeWire falls back on its own; start afresh when back.
        link = Unknown;
        return events;
    }
    if (state == Battery::HeadsetOff) {
        // The first answer after start-up only sets the scene.
        if (link == On)
            events << Disconnected;
        link = Off;
        return events;
    }
    if (state != Battery::Known)
        return events;  // Waiting: nothing settled yet

    if (link == Off)
        events << Connected;
    link = On;

    // Warn once per threshold on the way down; the level is frozen while the
    // headset charges and jumps up afterwards, which re-arms the warnings.
    if (level >= warnedAt + 5)
        warnedAt = 101;
    for (int i = std::size(Thresholds) - 1; i >= 0; --i) {
        const int t = Thresholds[i];
        if (level <= t && warnedAt > t) {
            warnedAt = t;
            events << Low;
            if (low)
                *low = t;
            break;
        }
    }
    return events;
}

Alerts::Alerts(Battery *battery, Audio *audio, const QString &settingsFile, bool live, QObject *parent)
    : QObject(parent),
      m_battery(battery),
      m_audio(audio),
      m_settingsFile(settingsFile.isEmpty() ? QDir::homePath() + "/.config/riasdelta/settings.ini" : settingsFile),
      m_live(live) {
    QSettings ini(m_settingsFile, QSettings::IniFormat);
    m_notifications = ini.value("alerts/notifications", m_notifications).toBool();
    m_speakerFallback = ini.value("alerts/speakerFallback", m_speakerFallback).toBool();

    // A headset that wakes up answers "no level" for a moment, and one at the
    // edge of range can drop out briefly: an off has to last before it counts.
    m_offDelay.setSingleShot(true);
    m_offDelay.setInterval(DisconnectDelay);
    connect(&m_offDelay, &QTimer::timeout, this, &Alerts::settle);
    connect(m_battery, &Battery::changed, this, &Alerts::batteryChanged);
    batteryChanged();
}

void Alerts::setNotifications(bool on) {
    if (on == m_notifications) return;
    m_notifications = on;
    save();
    emit changed();
}

void Alerts::setSpeakerFallback(bool on) {
    if (on == m_speakerFallback) return;
    m_speakerFallback = on;
    save();
    emit changed();
    if (!m_live)
        return;
    if (!on)
        m_audio->returnToHeadset();  // undo a switch made earlier, if any
    else if (m_tracker.link == Tracker::Off)
        m_audio->moveToFallback();
}

void Alerts::save() {
    if (!m_live)
        return;
    QDir().mkpath(QFileInfo(m_settingsFile).absolutePath());
    QSettings ini(m_settingsFile, QSettings::IniFormat);
    ini.setValue("alerts/notifications", m_notifications);
    ini.setValue("alerts/speakerFallback", m_speakerFallback);
}

void Alerts::batteryChanged() {
    if (m_battery->state() == Battery::HeadsetOff) {
        if (!m_offDelay.isActive() && m_tracker.link != Tracker::Off)
            m_offDelay.start();
        return;
    }
    m_offDelay.stop();
    settle();
}

void Alerts::settle() {
    const Battery::State state = m_battery->state();
    int low = 0;
    const auto events = m_tracker.update(state, m_battery->level(), &low);

    // Sound follows the headset: away while it is off, back once it answers.
    if (m_live && m_speakerFallback && m_tracker.link == Tracker::Off)
        m_audio->moveToFallback();
    if (m_live && m_tracker.link == Tracker::On)
        m_audio->returnToHeadset();

    for (const Event e : events) {
        emit announced(e, e == Low ? low : m_battery->level());
        switch (e) {
        case Connected:
            notify(tr("Headset connected"), tr("Battery %1%").arg(m_battery->level()), false);
            break;
        case Disconnected:
            notify(tr("Headset disconnected"),
                   m_speakerFallback ? tr("Sound moved to the computer until it is back.")
                                     : tr("It is off or out of range; sound still goes to it."),
                   false);
            break;
        case Low:
            notify(low <= 5 ? tr("Headset battery almost empty") : tr("Headset battery low"),
                   tr("%1% left. Charge it soon.").arg(m_battery->level()), low <= 10);
            break;
        case ReceiverHung:
            notify(tr("Headset receiver not responding"),
                   tr("Unplug the receiver, wait a few seconds and plug it back in."), true);
            break;
        }
    }
}

void Alerts::notify(const QString &title, const QString &body, bool urgent) {
    if (!m_live || !m_notifications)
        return;
    // The synchronous hint lets a newer notice replace the previous one
    // instead of stacking up when the headset goes in and out of range.
    runQuiet("notify-send", {"--app-name=RiasDelta", "--icon=riasdelta", "--urgency=" + QString(urgent ? "critical" : "normal"),
                             "--hint=string:x-canonical-private-synchronous:riasdelta", title, body});
}
