#include "audio.h"
#include "run.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <cmath>

namespace {
QString settingsPath() { return QDir::homePath() + "/.config/riasdelta/settings.ini"; }
}

Audio::Audio(QObject *parent) : QObject(parent) {
    dieWithApp(m_meter);
    dieWithApp(m_monitor);
    dieWithApp(m_subscribe);
    {
        QSettings ini(settingsPath(), QSettings::IniFormat);
        m_movedSink = ini.value("alerts/movedSink").toString();
        m_movedSource = ini.value("alerts/movedSource").toString();
    }
    m_refreshDebounce.setSingleShot(true);
    m_refreshDebounce.setInterval(60);
    connect(&m_refreshDebounce, &QTimer::timeout, this, &Audio::refresh);

    m_resubscribe.setSingleShot(true);
    m_resubscribe.setInterval(1000);
    connect(&m_resubscribe, &QTimer::timeout, this, &Audio::startSubscribe);

    m_volumeTimer.setInterval(30);
    connect(&m_volumeTimer, &QTimer::timeout, this, &Audio::flushVolumes);

    // The meter falls back smoothly when the recorder sends nothing (muted,
    // or the stream has not started yet).
    m_meterDecay.setInterval(50);
    connect(&m_meterDecay, &QTimer::timeout, this, [this] {
        if (m_level <= 0.001)
            return;
        m_level = std::max(0.0, m_level - 0.04);
        emit levelChanged();
    });

    connect(&m_meter, &QProcess::readyReadStandardOutput, this, [this] {
        m_meterCarry += m_meter.readAllStandardOutput();
        // Keep whole samples only; the odd byte waits for the next read.
        const qsizetype usable = m_meterCarry.size() & ~qsizetype(1);
        const double peak = peakLevel(m_meterCarry.left(usable));
        m_meterCarry.remove(0, usable);
        // Rise at once, fall gently, like a hardware meter.
        const double next = std::max(peak, m_level - 0.04);
        if (std::abs(next - m_level) > 0.002) {
            m_level = next;
            emit levelChanged();
        }
    });
    connect(&m_meter, &QProcess::finished, this, [this] { m_meterCarry.clear(); });

    connect(&m_monitor, &QProcess::finished, this, [this] {
        if (m_monitoring) {
            m_monitoring = false;
            emit monitoringChanged();
        }
    });

    if (QStandardPaths::findExecutable("pactl").isEmpty()) {
        m_error = tr("pactl was not found. Install libpulse to control the headset.");
        return;
    }
    startSubscribe();
    refresh();
}

Audio::~Audio() {
    stop(m_meter);
    stop(m_monitor);
    stop(m_subscribe);
}

void Audio::stop(QProcess &process) {
    if (process.state() == QProcess::NotRunning)
        return;
    process.terminate();
    if (!process.waitForFinished(500)) {
        process.kill();
        process.waitForFinished(500);
    }
}

void Audio::startSubscribe() {
    // pactl subscribe prints one line per change; any sink, source, card or
    // server change can move our volume, mute, presence or the defaults.
    m_subscribe.disconnect(this);
    connect(&m_subscribe, &QProcess::readyReadStandardOutput, this, [this] {
        while (m_subscribe.canReadLine()) {
            const QByteArray line = m_subscribe.readLine();
            if (line.contains(" sink") || line.contains(" source") || line.contains(" server") || line.contains(" card"))
                m_refreshDebounce.start();
        }
    });
    // pipewire-pulse restarts (for example after a filter change) end the
    // subscription; reconnect and read everything again once it is back.
    connect(&m_subscribe, &QProcess::finished, this, [this] { m_resubscribe.start(); m_refreshDebounce.start(); });
    m_subscribe.start("pactl", {"subscribe"});
}

void Audio::runQuery(const QStringList &args, std::function<void(const QByteArray &)> done) {
    auto *process = new QProcess(this);
    ++m_pendingQueries;
    connect(process, &QProcess::finished, this, [this, process, done](int code, QProcess::ExitStatus status) {
        done(code == 0 && status == QProcess::NormalExit ? process->readAllStandardOutput() : QByteArray());
        process->deleteLater();
        if (--m_pendingQueries == 0) {
            m_refreshed = true;
            applyWant();
            emit stateChanged();
            if (m_refreshAgain) {
                m_refreshAgain = false;
                refresh();
            }
        }
    });
    connect(process, &QProcess::errorOccurred, this, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emit process->finished(-1, QProcess::CrashExit);
    });
    process->start("pactl", QStringList{"-f", "json"} + args);
}

void Audio::refresh() {
    if (m_pendingQueries > 0) {
        m_refreshAgain = true;
        return;
    }
    const bool wasPresent = m_sink.found;
    runQuery({"list", "sinks"}, [this, wasPresent](const QByteArray &out) {
        m_sink = findNode(out, SinkPrefix);
        m_fallbackSink = fallbackNode(out, SinkPrefix);
        if (m_sink.found != wasPresent) {
            emit presenceChanged(m_sink.found);
            updateMeter();
            updateMonitor();
        }
    });
    runQuery({"list", "sources"}, [this](const QByteArray &out) {
        const QString before = m_source.name;
        m_source = findNode(out, SourcePrefix);
        m_fallbackSource = fallbackNode(out, SourcePrefix);
        if (m_source.name != before)
            updateMeter();
    });
    runQuery({"info"}, [this](const QByteArray &out) {
        m_defaultSink = defaultName(out, "default_sink_name");
        m_defaultSource = defaultName(out, "default_source_name");
    });
}

Audio::Node Audio::findNode(const QByteArray &pactlJson, const QString &prefix) {
    Node node;
    const QJsonArray list = QJsonDocument::fromJson(pactlJson).array();
    for (const auto &value : list) {
        const QJsonObject object = value.toObject();
        const QString name = object.value("name").toString();
        // Sources also list each sink's ".monitor"; that is not the microphone.
        if (!name.startsWith(prefix) || name.endsWith(".monitor"))
            continue;
        node.found = true;
        node.name = name;
        node.muted = object.value("mute").toBool();
        // Channels can differ after a balance change; show the loudest.
        const QJsonObject volume = object.value("volume").toObject();
        for (auto it = volume.begin(); it != volume.end(); ++it)
            node.volume = std::max(node.volume, it.value().toObject().value("value").toDouble() / 65536.0);
        // "s16le 2ch 48000Hz"
        static const QRegularExpression spec(R"(^[su](\d+)\w*\s+\d+ch\s+(\d+)Hz)");
        const auto match = spec.match(object.value("sample_specification").toString());
        if (match.hasMatch()) {
            node.bits = match.captured(1).toInt();
            node.rate = match.captured(2).toInt();
        }
        break;
    }
    return node;
}

QString Audio::fallbackNode(const QByteArray &pactlJson, const QString &headsetPrefix) {
    QString best;
    int bestPriority = -1;
    const QJsonArray list = QJsonDocument::fromJson(pactlJson).array();
    for (const auto &value : list) {
        const QJsonObject object = value.toObject();
        const QString name = object.value("name").toString();
        if (name.startsWith(headsetPrefix) || name.endsWith(".monitor") || name.startsWith("effect_"))
            continue;
        const QJsonObject props = object.value("properties").toObject();
        if (!props.contains("device.api"))
            continue;  // virtual sinks, loopbacks, null sinks
        const int priority = props.value("priority.session").toString().toInt();
        if (priority > bestPriority) {
            bestPriority = priority;
            best = name;
        }
    }
    return best;
}

void Audio::moveToFallback() {
    m_want = Fallback;
    applyWant();
}

void Audio::returnToHeadset() {
    if (m_movedSink.isEmpty() && m_movedSource.isEmpty())
        return;
    m_want = Headset;
    applyWant();
}

void Audio::applyWant() {
    // Acts once on fresh data, then leaves the defaults to the user.
    if (m_want == Leave || !m_refreshed || m_pendingQueries > 0)
        return;
    if (!m_sink.found) {
        if (m_want == Fallback)
            m_want = Leave;  // unplugged: WirePlumber has already moved on
        return;
    }
    if (m_want == Fallback) {
        if (m_defaultSink == m_sink.name && !m_fallbackSink.isEmpty()) {
            runQuiet("pactl", {"set-default-sink", m_fallbackSink});
            m_movedSink = m_fallbackSink;
        }
        if (m_source.found && m_defaultSource == m_source.name && !m_fallbackSource.isEmpty()) {
            runQuiet("pactl", {"set-default-source", m_fallbackSource});
            m_movedSource = m_fallbackSource;
        }
    } else {
        if (!m_movedSink.isEmpty() && m_defaultSink == m_movedSink)
            runQuiet("pactl", {"set-default-sink", m_sink.name});
        if (!m_movedSource.isEmpty() && m_source.found && m_defaultSource == m_movedSource)
            runQuiet("pactl", {"set-default-source", m_source.name});
        m_movedSink.clear();
        m_movedSource.clear();
    }
    m_want = Leave;
    saveMoved();
}

void Audio::saveMoved() {
    QDir().mkpath(QFileInfo(settingsPath()).absolutePath());
    QSettings ini(settingsPath(), QSettings::IniFormat);
    ini.setValue("alerts/movedSink", m_movedSink);
    ini.setValue("alerts/movedSource", m_movedSource);
}

QString Audio::defaultName(const QByteArray &infoJson, const char *key) {
    return QJsonDocument::fromJson(infoJson).object().value(QLatin1String(key)).toString();
}

double Audio::peakLevel(const QByteArray &samples) {
    const auto *data = reinterpret_cast<const qint16 *>(samples.constData());
    const qsizetype count = samples.size() / 2;
    int peak = 0;
    for (qsizetype i = 0; i < count; ++i)
        peak = std::max(peak, std::abs(int(data[i])));
    if (peak == 0)
        return 0;
    const double db = 20.0 * std::log10(peak / 32768.0);
    return std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
}

bool Audio::isDefault() const {
    return m_sink.found && m_source.found && m_defaultSink == m_sink.name && m_defaultSource == m_source.name;
}

QString Audio::format() const {
    if (!m_sink.found || !m_sink.rate)
        return {};
    // "48 kHz · 16-bit"; the kHz figure follows the language's decimal style.
    const QString khz = QLocale().toString(m_sink.rate / 1000.0, 'g', 4);
    return tr("%1 kHz · %2-bit").arg(khz).arg(m_sink.bits);
}

void Audio::setOutputVolume(double volume) {
    m_wantOutput = std::clamp(volume, 0.0, 1.5);
    if (!m_volumeTimer.isActive()) {
        flushVolumes();
        m_volumeTimer.start();
    }
}

void Audio::setInputVolume(double volume) {
    m_wantInput = std::clamp(volume, 0.0, 1.5);
    if (!m_volumeTimer.isActive()) {
        flushVolumes();
        m_volumeTimer.start();
    }
}

void Audio::flushVolumes() {
    if (m_wantOutput < 0 && m_wantInput < 0) {
        m_volumeTimer.stop();
        return;
    }
    if (m_wantOutput >= 0 && m_sink.found)
        runQuiet("pactl", {"set-sink-volume", m_sink.name, QString::number(qRound(m_wantOutput * 65536))});
    if (m_wantInput >= 0 && m_source.found)
        runQuiet("pactl", {"set-source-volume", m_source.name, QString::number(qRound(m_wantInput * 65536))});
    m_wantOutput = m_wantInput = -1;
}

void Audio::toggleOutputMute() {
    if (m_sink.found)
        runQuiet("pactl", {"set-sink-mute", m_sink.name, "toggle"});
}

void Audio::toggleInputMute() {
    if (m_source.found)
        runQuiet("pactl", {"set-source-mute", m_source.name, "toggle"});
}

void Audio::makeDefault() {
    if (m_sink.found)
        runQuiet("pactl", {"set-default-sink", m_sink.name});
    if (m_source.found)
        runQuiet("pactl", {"set-default-source", m_source.name});
}

void Audio::setMetering(bool on) {
    if (on == m_metering)
        return;
    m_metering = on;
    emit meteringChanged();
    updateMeter();
}

void Audio::updateMeter() {
    const bool want = m_metering && m_source.found;
    if (!want) {
        stop(m_meter);
        m_meterDecay.stop();
        if (m_level != 0) {
            m_level = 0;
            emit levelChanged();
        }
        return;
    }
    // Recording from the headset's source goes through the noise suppression
    // filter WirePlumber puts in front of it, so the meter shows what others
    // will hear. 16 kHz mono is plenty for a meter and costs next to nothing.
    const QStringList args{"--raw", "--rate", "16000", "--channels", "1", "--format", "s16", "--latency", "40ms",
                           "--target", m_source.name,
                           // pw-record takes its stream properties as one -P object; an
                           // unknown -p made it exit at once, so the meter never moved.
                           "-P", "{ media.role = Production node.name = riasdelta-meter }", "-"};
    if (m_meter.state() != QProcess::NotRunning && m_meter.arguments() == args)
        return;
    stop(m_meter);
    m_meter.start("pw-record", args);
    m_meterDecay.start();
}

void Audio::setMonitoring(bool on) {
    if (on == m_monitoring)
        return;
    m_monitoring = on;
    emit monitoringChanged();
    updateMonitor();
}

void Audio::updateMonitor() {
    if (!m_monitoring || !m_sink.found || !m_source.found) {
        stop(m_monitor);
        if (m_monitoring && !m_sink.found) {
            m_monitoring = false;
            emit monitoringChanged();
        }
        return;
    }
    if (m_monitor.state() != QProcess::NotRunning)
        return;
    // A short loopback from the (filtered) microphone into the (equalised)
    // headset: what a hardware sidetone would do, with ~20 ms of delay.
    m_monitor.start("pw-loopback", {"--latency", "20", "-n", "riasdelta-monitor",
                                    "-C", m_source.name, "-P", m_sink.name,
                                    // Property objects, not key=value: pw-loopback refused the
                                    // old form with a syntax error and exited.
                                    "--capture-props", "{ node.description = \"RiasDelta monitor\" }",
                                    "--playback-props", "{ media.role = Communication }"});
}
