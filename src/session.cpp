#include "session.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace {
constexpr auto AutostartName = "riasdelta.desktop";
constexpr auto Marker = "# Written by RiasDelta";

// True for an override this app wrote to turn the autostart entry off.
bool isOurs(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QString text = QString::fromUtf8(file.readAll());
    return text.contains(Marker) && text.contains("Hidden=true");
}
}

Session::Session(const QString &autostartDirectory, QObject *parent)
    : QObject(parent),
      m_directory(autostartDirectory.isEmpty() ? QDir::homePath() + "/.config/autostart" : autostartDirectory) {}

QString Session::overridePath() const {
    return m_directory + "/" + AutostartName;
}

bool Session::startAtLogin() const {
    // Only a Hidden=true override turns the system entry off.
    QFile file(overridePath());
    if (!file.open(QIODevice::ReadOnly))
        return true;
    return !QString::fromUtf8(file.readAll()).contains(QRegularExpression("^Hidden=true\\s*$",
                                                       QRegularExpression::MultilineOption));
}

void Session::setStartAtLogin(bool on) {
    if (on == startAtLogin())
        return;
    const QString path = overridePath();
    if (on) {
        // A user's own override is left alone; only ours is removed.
        if (!isOurs(path) || !QFile::remove(path))
            return;
    } else {
        QDir().mkpath(m_directory);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return;
        file.write(QByteArray(Marker) + "\n[Desktop Entry]\nHidden=true\n");
    }
    emit changed();
}

void Session::quit() {
    QCoreApplication::quit();
}
