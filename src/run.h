#pragma once

#include <QProcess>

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
