#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <functional>

// The headset's sound processing, done by PipeWire itself:
//
//   EQ   app -> [preamp -> 10 AutoEq bands -> bass -> treble -> limiter] -> headset
//   Mic  headset mic -> [80 Hz high-pass -> RNNoise | dry] -> mix (boost) -> app
//
// Both are filter-chain "smart filters": WirePlumber puts them in front of the
// headset whenever audio goes to or comes from it, and leaves them out when the
// dongle is unplugged. Their config files in ~/.config/pipewire/pipewire.conf.d
// are written by this class and hold the current settings as initial values;
// every change is also sent to the running filters with pw-cli, so nothing has
// to restart and the sound never drops out. A change to the graph itself
// (first run, an update, RNNoise or the limiter installed later) restarts
// only their own process, riasdelta-filters.service, so apps keep playing.
class Processing : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool eqEnabled READ eqEnabled WRITE setEqEnabled NOTIFY changed)
    Q_PROPERTY(QString preset READ preset WRITE setPreset NOTIFY changed)
    Q_PROPERTY(QVariantList presets READ presets CONSTANT)
    Q_PROPERTY(double bass READ bass WRITE setBass NOTIFY changed)
    Q_PROPERTY(double treble READ treble WRITE setTreble NOTIFY changed)
    Q_PROPERTY(double preamp READ preamp NOTIFY changed)
    Q_PROPERTY(QVariantList curve READ curve NOTIFY changed)
    Q_PROPERTY(bool noiseAvailable READ noiseAvailable NOTIFY loadedChanged)
    Q_PROPERTY(bool limiterAvailable READ limiterAvailable NOTIFY loadedChanged)
    Q_PROPERTY(bool noiseEnabled READ noiseEnabled WRITE setNoiseEnabled NOTIFY changed)
    Q_PROPERTY(double noiseStrength READ noiseStrength WRITE setNoiseStrength NOTIFY changed)
    Q_PROPERTY(double micBoost READ micBoost WRITE setMicBoost NOTIFY changed)
    Q_PROPERTY(bool needsRestart READ needsRestart NOTIFY loadedChanged)
    Q_PROPERTY(bool restarting READ restarting NOTIFY loadedChanged)

public:
    struct Band {
        char type;  // 'L' low shelf, 'P' peaking, 'H' high shelf
        double freq, gain, q;
    };
    struct Preset {
        QString id;
        QString name;
        QList<Band> bands;  // always BandCount, in the slot order below
    };
    struct Settings {
        bool eqEnabled = true;
        QString preset = "harman-leather";
        double bass = 0, treble = 0;
        bool noiseEnabled = true;
        double noiseStrength = 50;  // RNNoise voice-activity threshold, %
        double micBoost = 0;        // dB
    };
    using Param = QPair<QString, double>;

    // The band slots are fixed so presets can be switched live: a running
    // filter can change its numbers but not its filter types.
    static constexpr int BandCount = 10;
    static constexpr char SlotTypes[BandCount + 1] = "LPPPPHPPPP";
    static constexpr double BassFreq = 105, TrebleFreq = 8000, HighPassFreq = 80;
    static constexpr const char *EqNode = "effect_input.delta_s_eq";
    static constexpr const char *MicNode = "effect_input.delta_s_mic";
    static constexpr const char *FilterService = "riasdelta-filters.service";

    // configDirectory: where the PipeWire drop-ins go; settingsFile: the app's
    // own settings; live: send changes to the running PipeWire (off in tests).
    explicit Processing(const QString &configDirectory = {}, const QString &settingsFile = {},
                        bool live = true, const QString &rnnoisePlugin = {}, const QString &limiterPlugin = {},
                        QObject *parent = nullptr);

    bool eqEnabled() const { return m_s.eqEnabled; }
    QString preset() const { return m_s.preset; }
    QVariantList presets() const;
    double bass() const { return m_s.bass; }
    double treble() const { return m_s.treble; }
    double preamp() const { return preampFor(m_s, m_limiter); }
    QVariantList curve() const;
    bool noiseAvailable() const { return m_rnnoise; }
    bool limiterAvailable() const { return m_limiter; }
    bool noiseEnabled() const { return m_s.noiseEnabled; }
    double noiseStrength() const { return m_s.noiseStrength; }
    double micBoost() const { return m_s.micBoost; }
    bool needsRestart() const { return m_needsRestart; }
    bool restarting() const { return m_restarting; }

    void setEqEnabled(bool on);
    void setPreset(const QString &id);
    void setBass(double db);
    void setTreble(double db);
    void setNoiseEnabled(bool on);
    void setNoiseStrength(double percent);
    void setMicBoost(double db);

    // Restart PipeWire, needed once to unload filters left in the daemon by
    // 0.3.0 and older. The sound drops for about a second.
    Q_INVOKABLE void restartAudio();
    // Restart only the filter process so a new graph loads; apps keep playing.
    void restartFilters();
    // Look at what the running filters are, and push the settings to them.
    Q_INVOKABLE void sync();

    // Pure functions, for tests.
    static const QList<Preset> &allPresets();
    static const Preset &presetById(const QString &id);
    static QList<Band> activeBands(const Settings &s);  // bands + bass + treble, gains zeroed when off
    static double responseDb(const QList<Band> &bands, double freq, double rate = 48000);
    // With the limiter, the curve may rise this far above full scale before
    // the preamp lowers everything; the limiter catches what goes over.
    static constexpr double LimiterAllowance = 6, LimitDb = -1;
    static double preampFor(const Settings &s, bool limiter = false);
    static QList<Param> eqParams(const Settings &s, bool limiter = false);
    static QList<Param> micParams(const Settings &s, bool rnnoise);
    static QString eqConfig(const Settings &s, const QString &sinkName, bool limiter = false);
    static QString micConfig(const Settings &s, bool rnnoise, const QString &sourceName);
    static QString propsArgument(const QList<Param> &params);
    static Settings loadSettings(const QString &path);
    static void saveSettings(const QString &path, const Settings &s);

signals:
    void changed();
    void loadedChanged();

private:
    void settingsChanged(bool eq, bool mic);
    void writeConfigs();
    void pushLive();
    void checkLoaded();
    void probeFilters();
    void probeNode(const char *node, std::function<void(const QByteArray &)> done);
    static bool writeIfDifferent(const QString &path, const QString &content);

    QString m_configDirectory, m_settingsFile, m_rnnoisePath, m_limiterPath;
    bool m_live;
    bool m_rnnoise = false, m_limiter = false;
    Settings m_s;
    bool m_eqDirty = false, m_micDirty = false;
    bool m_needsRestart = false, m_restarting = false;
    bool m_eqLoaded = false, m_micLoaded = false, m_legacyLoaded = false;
    int m_autoTries = 0;
    QTimer m_pushTimer, m_saveTimer, m_restartTimer;
};
