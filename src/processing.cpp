#include "processing.h"
#include "run.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <complex>
#include <cmath>

namespace {

// The smart filters find the receiver by its sound card's name and the node's
// class. WirePlumber only matches exact values, and the node names carry the
// receiver's serial, so matching on them would leave the EQ and the mic filter
// out on any other receiver.
QString targetFor(const QString &nodeName, const char *mediaClass) {
    if (!nodeName.isEmpty())
        return QString("node.name = \"%1\"").arg(nodeName);
    return QString("api.alsa.card.name = \"ROG DELTA S WIRELESS\" media.class = \"%1\"").arg(mediaClass);
}

QString num(double v) {
    QString s = QString::number(v, 'f', 4);
    while (s.endsWith('0')) s.chop(1);
    if (s.endsWith('.')) s.chop(1);
    return s == "-0" ? "0" : s;
}

// swh-plugins' lookahead limiter (stereo-linked; here one per channel).
const char *const LimiterFile = "fast_lookahead_limiter_1913.so";

// PipeWire looks for LADSPA plugins in these directories, in this order.
QString findLadspa(const QString &file) {
    for (const char *dir : {"/usr/lib64/ladspa", "/usr/lib/ladspa", "/usr/local/lib/ladspa"})
        if (QFileInfo::exists(QString(dir) + "/" + file))
            return QString(dir) + "/" + file;
    return "/usr/lib/ladspa/" + file;
}

const char *labelFor(char type) {
    return type == 'L' ? "bq_lowshelf" : type == 'H' ? "bq_highshelf" : "bq_peaking";
}

}  // namespace

const QList<Processing::Preset> &Processing::allPresets() {
    // AutoEq results for the ROG Delta S Core measured by Filk (same 50 mm
    // ASUS Essence driver and shell as the Delta S Wireless), corrected to the
    // Harman over-ear target. Bands are reordered into the fixed slot types.
    static const QList<Preset> presets{
        // The default: the fabric-pad correction at about half strength. The
        // full AutoEq curves are for the Core, not this headset, and their
        // narrow +5..+7 dB peaks and broad cut around 250 Hz sounded harsh,
        // hollow and quiet on it (the cut plus a ~11 dB bass shelf forced the
        // mids ~8.5 dB down). This stays under the limiter's allowance, so
        // nothing is turned down at all.
        {"balanced", QT_TR_NOOP("Balanced"),
         {{'L', 105, 3.5, 0.70}, {'P', 261, -1.0, 0.41}, {'P', 4271, 3.5, 1.87}, {'P', 1719, 2.5, 1.12},
          {'P', 2698, -3.0, 1.57}, {'H', 10000, 1.0, 0.70}, {'P', 9616, -0.5, 2.37}, {'P', 65, 0, 2.00},
          {'P', 120, 0.5, 2.79}, {'P', 207, 0, 3.28}}},
        {"harman-leather", QT_TR_NOOP("Leather pads"),
         {{'L', 105, 9.1, 0.70}, {'P', 89, -6.3, 0.23}, {'P', 1415, 4.5, 1.73}, {'P', 4359, 7.3, 0.94},
          {'P', 2807, -6.4, 1.98}, {'H', 10000, 2.3, 0.70}, {'P', 9850, -1.5, 2.28}, {'P', 46, -0.5, 1.93},
          {'P', 364, 1.0, 2.57}, {'P', 616, -0.8, 1.72}}},
        {"harman-fabric", QT_TR_NOOP("Fabric pads"),
         {{'L', 105, 6.1, 0.70}, {'P', 261, -4.0, 0.41}, {'P', 4271, 7.1, 1.87}, {'P', 1719, 5.3, 1.12},
          {'P', 2698, -6.0, 1.57}, {'H', 10000, 1.5, 0.70}, {'P', 9616, -1.0, 2.37}, {'P', 65, -0.7, 2.00},
          {'P', 120, 1.1, 2.79}, {'P', 207, -0.7, 3.28}}},
        // The headset as it comes, so bass and treble can be used on their own.
        {"flat", QT_TR_NOOP("Original"),
         {{'L', 105, 0, 0.70}, {'P', 250, 0, 1}, {'P', 1000, 0, 1}, {'P', 2500, 0, 1}, {'P', 4000, 0, 1},
          {'H', 10000, 0, 0.70}, {'P', 6000, 0, 1}, {'P', 60, 0, 1}, {'P', 500, 0, 1}, {'P', 8000, 0, 1}}},
    };
    return presets;
}

const Processing::Preset &Processing::presetById(const QString &id) {
    for (const auto &p : allPresets())
        if (p.id == id)
            return p;
    return allPresets().first();
}

Processing::Processing(const QString &configDirectory, const QString &settingsFile, bool live,
                       const QString &rnnoisePlugin, const QString &limiterPlugin, QObject *parent)
    : QObject(parent),
      m_configDirectory(configDirectory.isEmpty() ? QDir::homePath() + "/.config/pipewire/riasdelta-filters.conf.d"
                                                  : configDirectory),
      m_settingsFile(settingsFile.isEmpty() ? QDir::homePath() + "/.config/riasdelta/settings.ini" : settingsFile),
      m_rnnoisePath(rnnoisePlugin.isEmpty() ? findLadspa("librnnoise_ladspa.so") : rnnoisePlugin),
      m_limiterPath(limiterPlugin.isEmpty() ? findLadspa(LimiterFile) : limiterPlugin),
      m_live(live) {
    m_rnnoise = QFileInfo::exists(m_rnnoisePath);
    m_limiter = QFileInfo::exists(m_limiterPath);
    m_s = loadSettings(m_settingsFile);

    // Up to 0.3.0 the filters lived inside the PipeWire daemon itself
    // (pipewire.conf.d), so loading a changed graph meant restarting all of
    // PipeWire, and apps such as Spotify lost their sound until restarted.
    // They now run in their own process (riasdelta-filters.service); the old
    // drop-ins go, and the daemon is restarted one last time to drop them.
    if (configDirectory.isEmpty()) {
        const QString old = QDir::homePath() + "/.config/pipewire/pipewire.conf.d/";
        for (const char *name : {"20-delta-s-eq.conf", "21-delta-s-mic.conf"}) {
            QFile file(old + name);
            if (file.open(QIODevice::ReadOnly) && file.read(64).contains("Written by RiasDelta")) {
                file.close();
                file.remove();
            }
        }
    }

    // Slider drags change values many times a second; the running filters get
    // the newest value every 40 ms, the disk only once the hand rests.
    m_pushTimer.setSingleShot(true);
    m_pushTimer.setInterval(40);
    connect(&m_pushTimer, &QTimer::timeout, this, &Processing::pushLive);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(600);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] {
        saveSettings(m_settingsFile, m_s);
        writeConfigs();
    });
    m_restartTimer.setSingleShot(true);
    m_restartTimer.setInterval(2500);
    connect(&m_restartTimer, &QTimer::timeout, this, [this] {
        m_restarting = false;
        checkLoaded();
    });

    writeConfigs();
    if (m_live)
        checkLoaded();
}

QVariantList Processing::presets() const {
    QVariantList list;
    for (const auto &p : allPresets())
        list << QVariantMap{{"id", p.id}, {"name", p.name}};  // translated in QML, so it follows a language change
    return list;
}

// ---- settings ----------------------------------------------------------------

void Processing::setEqEnabled(bool on) {
    if (on == m_s.eqEnabled) return;
    m_s.eqEnabled = on;
    settingsChanged(true, false);
}

void Processing::setPreset(const QString &id) {
    const QString known = presetById(id).id;
    if (known == m_s.preset) return;
    m_s.preset = known;
    settingsChanged(true, false);
}

void Processing::setBass(double db) {
    db = std::clamp(std::round(db * 2) / 2, -6.0, 6.0);
    if (db == m_s.bass) return;
    m_s.bass = db;
    settingsChanged(true, false);
}

void Processing::setTreble(double db) {
    db = std::clamp(std::round(db * 2) / 2, -6.0, 6.0);
    if (db == m_s.treble) return;
    m_s.treble = db;
    settingsChanged(true, false);
}

void Processing::setNoiseEnabled(bool on) {
    if (on == m_s.noiseEnabled) return;
    m_s.noiseEnabled = on;
    settingsChanged(false, true);
}

void Processing::setNoiseStrength(double percent) {
    percent = std::clamp(std::round(percent), 0.0, 95.0);
    if (percent == m_s.noiseStrength) return;
    m_s.noiseStrength = percent;
    settingsChanged(false, true);
}

void Processing::setMicBoost(double db) {
    db = std::clamp(std::round(db), 0.0, 12.0);
    if (db == m_s.micBoost) return;
    m_s.micBoost = db;
    settingsChanged(false, true);
}

void Processing::settingsChanged(bool eq, bool mic) {
    m_eqDirty |= eq;
    m_micDirty |= mic;
    emit changed();
    if (!m_pushTimer.isActive())
        m_pushTimer.start();
    m_saveTimer.start();
}

Processing::Settings Processing::loadSettings(const QString &path) {
    QSettings ini(path, QSettings::IniFormat);
    Settings s;
    s.eqEnabled = ini.value("eq/enabled", s.eqEnabled).toBool();
    s.preset = presetById(ini.value("eq/preset", s.preset).toString()).id;
    s.bass = std::clamp(ini.value("eq/bass", s.bass).toDouble(), -6.0, 6.0);
    s.treble = std::clamp(ini.value("eq/treble", s.treble).toDouble(), -6.0, 6.0);
    s.noiseEnabled = ini.value("mic/noiseSuppression", s.noiseEnabled).toBool();
    s.noiseStrength = std::clamp(ini.value("mic/strength", s.noiseStrength).toDouble(), 0.0, 95.0);
    s.micBoost = std::clamp(ini.value("mic/boost", s.micBoost).toDouble(), 0.0, 12.0);
    return s;
}

void Processing::saveSettings(const QString &path, const Settings &s) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSettings ini(path, QSettings::IniFormat);
    ini.setValue("eq/enabled", s.eqEnabled);
    ini.setValue("eq/preset", s.preset);
    ini.setValue("eq/bass", s.bass);
    ini.setValue("eq/treble", s.treble);
    ini.setValue("mic/noiseSuppression", s.noiseEnabled);
    ini.setValue("mic/strength", s.noiseStrength);
    ini.setValue("mic/boost", s.micBoost);
    ini.sync();
}

// ---- math --------------------------------------------------------------------

QList<Processing::Band> Processing::activeBands(const Settings &s) {
    QList<Band> bands = presetById(s.preset).bands;
    bands << Band{'L', BassFreq, s.bass, 0.70} << Band{'H', TrebleFreq, s.treble, 0.70};
    if (!s.eqEnabled)
        for (auto &b : bands) b.gain = 0;
    return bands;
}

// Magnitude of the cascade at one frequency, from the RBJ cookbook biquads
// PipeWire's bq_* filters use.
double Processing::responseDb(const QList<Band> &bands, double freq, double rate) {
    const std::complex<double> z1 = std::polar(1.0, -2 * M_PI * freq / rate);
    const std::complex<double> z2 = z1 * z1;
    double total = 0;
    for (const auto &b : bands) {
        if (b.gain == 0) continue;
        const double A = std::pow(10, b.gain / 40), w0 = 2 * M_PI * b.freq / rate;
        const double cs = std::cos(w0), alpha = std::sin(w0) / (2 * b.q);
        double b0, b1, b2, a0, a1, a2;
        if (b.type == 'P') {
            b0 = 1 + alpha * A; b1 = -2 * cs; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cs; a2 = 1 - alpha / A;
        } else {
            const double sq = 2 * std::sqrt(A) * alpha;
            if (b.type == 'L') {
                b0 = A * ((A + 1) - (A - 1) * cs + sq); b1 = 2 * A * ((A - 1) - (A + 1) * cs);
                b2 = A * ((A + 1) - (A - 1) * cs - sq);
                a0 = (A + 1) + (A - 1) * cs + sq; a1 = -2 * ((A - 1) + (A + 1) * cs);
                a2 = (A + 1) + (A - 1) * cs - sq;
            } else {
                b0 = A * ((A + 1) + (A - 1) * cs + sq); b1 = -2 * A * ((A - 1) + (A + 1) * cs);
                b2 = A * ((A + 1) + (A - 1) * cs - sq);
                a0 = (A + 1) - (A - 1) * cs + sq; a1 = 2 * ((A - 1) - (A + 1) * cs);
                a2 = (A + 1) - (A - 1) * cs - sq;
            }
        }
        const auto h = (b0 + b1 * z1 + b2 * z2) / (a0 + a1 * z1 + a2 * z2);
        total += 20 * std::log10(std::abs(h));
    }
    return total;
}

// Headroom. Without a limiter everything is lowered by the curve's highest
// boost, so no band can push a full-scale track into clipping. That boost is
// mostly a bass shelf: AutoEq's plus the bass slider stack up to ~+12 dB below
// 100 Hz, and lowering the whole range by that much left the headset quiet and
// thin even at full volume (its own volume control only spans 0.5 dB). With
// the limiter the preamp keeps LimiterAllowance less headroom, and the limiter
// at the end catches the few bass peaks that still go over. Computed rather
// than fixed, so it stays right when bass or treble are raised.
double Processing::preampFor(const Settings &s, bool limiter) {
    if (!s.eqEnabled) return 0;
    const auto bands = activeBands(s);
    double peak = 0;
    for (int i = 0; i <= 400; ++i)
        peak = std::max(peak, responseDb(bands, 20 * std::pow(1000.0, i / 400.0)));
    if (limiter)
        peak = std::max(0.0, peak - LimiterAllowance);
    return peak == 0 ? 0 : -std::ceil(peak * 10) / 10;
}

QVariantList Processing::curve() const {
    const auto bands = activeBands(m_s);
    QVariantList points;
    for (int i = 0; i < 128; ++i)
        points << responseDb(bands, 20 * std::pow(1000.0, i / 127.0));
    return points;
}

// ---- PipeWire ------------------------------------------------------------------

QList<Processing::Param> Processing::eqParams(const Settings &s, bool limiter) {
    QList<Param> params{{"pre:Mult", std::pow(10, preampFor(s, limiter) / 20)}};
    const auto bands = activeBands(s);
    for (int i = 0; i < BandCount; ++i) {
        const QString n = QString("b%1:").arg(i + 1);
        params << Param{n + "Freq", bands[i].freq} << Param{n + "Q", bands[i].q} << Param{n + "Gain", bands[i].gain};
    }
    params << Param{"bass:Gain", bands[BandCount].gain} << Param{"treble:Gain", bands[BandCount + 1].gain};
    return params;
}

QList<Processing::Param> Processing::micParams(const Settings &s, bool rnnoise) {
    const double boost = std::pow(10, s.micBoost / 20);
    if (!rnnoise)
        return {{"mix:Gain 1", boost}};
    const bool on = s.noiseEnabled;
    return {{"rn:VAD Threshold (%)", s.noiseStrength}, {"mix:Gain 1", on ? boost : 0}, {"mix:Gain 2", on ? 0 : boost}};
}

QString Processing::propsArgument(const QList<Param> &params) {
    QStringList parts;
    // Always with a decimal point: pw-cli turns "1" into an Int, and the
    // filter's float controls ignore an Int.
    for (const auto &[name, value] : params) {
        QString v = num(value);
        if (!v.contains('.'))
            v += ".0";
        parts << "\"" + name + "\" " + v;
    }
    return "{ params = [ " + parts.join(' ') + " ] }";
}

QString Processing::eqConfig(const Settings &s, const QString &sinkName, bool limiter) {
    const auto bands = activeBands(s);
    QString nodes = QString("                    { type = builtin name = pre label = linear control = { \"Mult\" = %1 } }\n")
                        .arg(num(std::pow(10, preampFor(s, limiter) / 20)));
    QStringList chain{"pre"};
    for (int i = 0; i < BandCount + 2; ++i) {
        const QString name = i < BandCount ? QString("b%1").arg(i + 1) : i == BandCount ? "bass" : "treble";
        const Band &b = bands[i];
        nodes += QString("                    { type = builtin name = %1 label = %2 control = { \"Freq\" = %3 \"Q\" = %4 \"Gain\" = %5 } }\n")
                     .arg(name, labelFor(b.type), num(b.freq), num(b.q), num(b.gain));
        chain << name;
    }
    QString links;
    for (int i = 0; i + 1 < chain.size(); ++i)
        links += QString("                    { output = \"%1:Out\" input = \"%2:In\" }\n").arg(chain[i], chain[i + 1]);
    QString output = "treble:Out";
    if (limiter) {
        // The graph runs once per channel, so each copy limits one channel
        // through the plugin's first input; its second input gets silence.
        // A slow release keeps the gain from following single bass cycles.
        nodes += QString("                    { type = ladspa name = lim plugin = \"fast_lookahead_limiter_1913\" label = fastLookaheadLimiter\n"
                         "                      control = { \"Input gain (dB)\" = 0 \"Limit (dB)\" = %1 \"Release time (s)\" = 0.25 } }\n")
                     .arg(num(LimitDb));
        links += "                    { output = \"treble:Out\" input = \"lim:Input 1\" }\n";
        output = "lim:Output 1";
    }

    return QString(R"(## Written by RiasDelta (riasdelta) — change the EQ in the app, not here.
## ROG Delta S Wireless headphone EQ: preamp, 10 AutoEq bands (Harman over-ear
## target, ROG Delta S Core measurements by Filk), bass and treble%5.
## A smart filter: WirePlumber puts it in front of the headset only.
context.modules = [
    { name = libpipewire-module-filter-chain
        flags = [ nofail ]
        args = {
            node.description = "ROG Delta S EQ"
            media.name       = "ROG Delta S EQ"
            filter.graph = {
                nodes = [
%1                ]
                links = [
%2                ]
                inputs  = [ "pre:In" ]
                outputs = [ "%6" ]
            }
            audio.channels = 2
            audio.position = [ FL FR ]
            capture.props = {
                node.name   = "%3"
                media.class = Audio/Sink
                filter.smart = true
                filter.smart.name = "riasdelta-eq"
                filter.smart.target = { %4 }
            }
            playback.props = {
                node.name    = "effect_output.delta_s_eq"
                node.passive = true
                stream.dont-remix = true
            }
        }
    }
]
)").arg(nodes, links, EqNode, targetFor(sinkName, "Audio/Sink"),
         limiter ? ", limiter" : "", output);
}

QString Processing::micConfig(const Settings &s, bool rnnoise, const QString &sourceName) {
    const auto params = micParams(s, rnnoise);
    auto value = [&](const QString &name, double fallback) {
        for (const auto &[n, v] : params) if (n == name) return v;
        return fallback;
    };
    QString nodes = QString("                    { type = builtin name = hp label = bq_highpass control = { \"Freq\" = %1 \"Q\" = 0.707 } }\n")
                        .arg(num(HighPassFreq));
    QString links;
    if (rnnoise) {
        // RNNoise and the dry signal both feed the mixer; the switch only
        // changes which of the two the mixer lets through, so it works live.
        nodes += QString("                    { type = ladspa name = rn plugin = \"librnnoise_ladspa\" label = noise_suppressor_mono\n"
                         "                      control = { \"VAD Threshold (%)\" = %1 \"VAD Grace Period (ms)\" = 200 \"Retroactive VAD Grace (ms)\" = 20 } }\n")
                     .arg(num(value("rn:VAD Threshold (%)", 50)));
        nodes += QString("                    { type = builtin name = mix label = mixer control = { \"Gain 1\" = %1 \"Gain 2\" = %2 } }\n")
                     .arg(num(value("mix:Gain 1", 1)), num(value("mix:Gain 2", 0)));
        links = "                    { output = \"hp:Out\" input = \"rn:Input\" }\n"
                "                    { output = \"rn:Output\" input = \"mix:In 1\" }\n"
                "                    { output = \"hp:Out\" input = \"mix:In 2\" }\n";
    } else {
        nodes += QString("                    { type = builtin name = mix label = mixer control = { \"Gain 1\" = %1 } }\n")
                     .arg(num(value("mix:Gain 1", 1)));
        links = "                    { output = \"hp:Out\" input = \"mix:In 1\" }\n";
    }

    return QString(R"(## Written by RiasDelta (riasdelta) — change the microphone in the app, not here.
## ROG Delta S Wireless microphone: 80 Hz high-pass, RNNoise noise suppression%1,
## and a boost. A smart filter: apps recording from the headset get the clean signal.
context.modules = [
    { name = libpipewire-module-filter-chain
        flags = [ nofail ]
        args = {
            node.description = "ROG Delta S Mic"
            media.name       = "ROG Delta S Mic"
            filter.graph = {
                nodes = [
%2                ]
                links = [
%3                ]
                inputs  = [ "hp:In" ]
                outputs = [ "mix:Out" ]
            }
            audio.rate     = 48000
            audio.channels = 1
            audio.position = [ MONO ]
            capture.props = {
                node.name    = "%4"
                node.passive = true
            }
            playback.props = {
                node.name   = "effect_output.delta_s_mic"
                media.class = Audio/Source
                filter.smart = true
                filter.smart.name = "riasdelta-mic"
                filter.smart.target = { %5 }
            }
        }
    }
]
)").arg(rnnoise ? "" : " (not installed: noise-suppression-for-voice)", nodes, links, MicNode,
        targetFor(sourceName, "Audio/Source"));
}

bool Processing::writeIfDifferent(const QString &path, const QString &content) {
    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == content.toUtf8())
        return false;
    current.close();
    QDir().mkpath(QFileInfo(path).absolutePath());
    // Written beside the target and renamed over it, so PipeWire never reads half a file.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(content.toUtf8());
    return file.commit();
}

void Processing::writeConfigs() {
    writeIfDifferent(m_configDirectory + "/20-delta-s-eq.conf", eqConfig(m_s, {}, m_limiter));
    writeIfDifferent(m_configDirectory + "/21-delta-s-mic.conf", micConfig(m_s, m_rnnoise, {}));
}

void Processing::probeNode(const char *node, std::function<void(const QByteArray &)> done) {
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [process, done] {
        done(process->readAllStandardOutput());
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            done({});
            process->deleteLater();
        }
    });
    process->start("pw-cli", {"e", node, "Props"});
}

void Processing::sync() {
    // RNNoise or the limiter may have been installed while the app was open.
    const bool rnnoise = QFileInfo::exists(m_rnnoisePath), limiter = QFileInfo::exists(m_limiterPath);
    if (rnnoise != m_rnnoise || limiter != m_limiter) {
        m_rnnoise = rnnoise;
        m_limiter = limiter;
        writeConfigs();
        emit loadedChanged();
        emit changed();
    }
    if (m_live && !m_restarting)
        checkLoaded();
}

// A filter counts as loaded when the running one has the controls this
// version writes. An old or missing graph only needs the filter process
// restarted, which the app does by itself; filters still loaded in the
// PipeWire daemon by 0.3.0 and older (two of each node) need PipeWire
// restarted once, which is left to the user since it cuts every app's sound.
void Processing::checkLoaded() {
    auto *list = new QProcess(this);
    connect(list, &QProcess::finished, this, [this, list] {
        const QByteArray out = list->readAllStandardOutput();
        list->deleteLater();
        m_legacyLoaded = out.count(QByteArray("node.name = \"") + EqNode + "\"") > 1
                         || out.count(QByteArray("node.name = \"") + MicNode + "\"") > 1;
        probeFilters();
    });
    list->start("pw-cli", {"ls", "Node"});
}

void Processing::probeFilters() {
    probeNode(EqNode, [this](const QByteArray &out) {
        m_eqLoaded = out.contains("\"b1:Gain\"") && out.contains("\"treble:Gain\"") && out.contains("\"pre:Mult\"")
                     && out.contains("\"lim:Limit (dB)\"") == m_limiter;
        probeNode(MicNode, [this](const QByteArray &out) {
            const bool hasRn = out.contains("\"rn:VAD Threshold (%)\"");
            m_micLoaded = out.contains("\"mix:Gain 1\"") && hasRn == m_rnnoise;
            const bool stale = !(m_eqLoaded && m_micLoaded);
            if (!stale)
                m_autoTries = 0;  // the limit is for one broken graph, not for the app's lifetime
            m_needsRestart = m_legacyLoaded;
            emit loadedChanged();
            // A new graph (app update, a plugin installed) loads at once;
            // tries are limited so a broken graph can't restart it forever.
            if (stale && !m_legacyLoaded && !m_restarting && m_autoTries < 3) {
                ++m_autoTries;
                restartFilters();
                return;
            }
            m_eqDirty = m_micDirty = true;
            pushLive();
        });
    });
}

void Processing::pushLive() {
    if (!m_live) return;
    if (m_eqDirty && m_eqLoaded)
        runQuiet("pw-cli", {"s", EqNode, "Props", propsArgument(eqParams(m_s, m_limiter))});
    if (m_micDirty && m_micLoaded)
        runQuiet("pw-cli", {"s", MicNode, "Props", propsArgument(micParams(m_s, m_rnnoise))});
    m_eqDirty = m_micDirty = false;
}

void Processing::restartAudio() {
    if (m_restarting) return;
    saveSettings(m_settingsFile, m_s);
    writeConfigs();
    m_restarting = true;
    emit loadedChanged();
    // The filter service is bound to PipeWire and comes back with it.
    runQuiet("systemctl", {"--user", "restart", "pipewire", "pipewire-pulse", "wireplumber"});
    m_restartTimer.start();
}

void Processing::restartFilters() {
    if (!m_live || m_restarting) return;
    writeConfigs();
    m_restarting = true;
    emit loadedChanged();
    // Only the filter process: streams fall back to the plain headset for a
    // moment and every app keeps its connection.
    runQuiet("systemctl", {"--user", "restart", FilterService});
    m_restartTimer.start();
}
