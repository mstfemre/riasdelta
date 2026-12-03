#pragma once

#include <QObject>

// Things about the app's own life: whether it starts at login and quitting it.
class Session : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool startAtLogin READ startAtLogin WRITE setStartAtLogin NOTIFY changed)

public:
    // The package installs /etc/xdg/autostart/<AutostartName>; an override
    // with the same name in `autostartDirectory` (default ~/.config/autostart) wins.
    explicit Session(const QString &autostartDirectory = {}, QObject *parent = nullptr);

    bool startAtLogin() const;
    void setStartAtLogin(bool on);
    Q_INVOKABLE void quit();

signals:
    void changed();

private:
    QString overridePath() const;
    QString m_directory;
};
