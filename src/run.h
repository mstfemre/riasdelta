#pragma once

#include <QProcess>

#include <csignal>
#include <sys/prctl.h>

// Long-running helpers (pw-loopback, pw-record, pactl subscribe) are ended by
// the kernel when the app goes away, even if it crashes; otherwise "hear
// yourself" would keep playing the microphone into the headset.
inline void dieWithApp(QProcess &process) {
    process.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
}

// Fire-and-forget a command with its output thrown away: pw-cli echoes every
// parameter it sends, which would otherwise fill the journal on each slider move.
inline void runQuiet(const QString &program, const QStringList &arguments) {
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.startDetached();
}
