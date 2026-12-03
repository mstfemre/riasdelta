#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

// The headset as PipeWire sees it: the dongle's playback sink and microphone
// source, their volume and mute, whether they are the defaults, a live
// microphone level, and "hear yourself" monitoring. Everything goes through
// pactl and the pw-* tools, so the app needs no PipeWire client library and
// keeps nothing running while the window is closed.
class Audio : public QObject {
    Q_OBJECT
    // False until pactl has answered once: "not plugged in" is not known before.
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool present READ present NOTIFY stateChanged)
    Q_PROPERTY(QString sinkName READ sinkName NOTIFY stateChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY stateChanged)
    Q_PROPERTY(double outputVolume READ outputVolume NOTIFY stateChanged)
    Q_PROPERTY(bool outputMuted READ outputMuted NOTIFY stateChanged)
    Q_PROPERTY(double inputVolume READ inputVolume NOTIFY stateChanged)
    Q_PROPERTY(bool inputMuted READ inputMuted NOTIFY stateChanged)
    Q_PROPERTY(bool isDefault READ isDefault NOTIFY stateChanged)
    Q_PROPERTY(QString format READ format NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(bool metering READ metering WRITE setMetering NOTIFY meteringChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    Q_PROPERTY(bool monitoring READ monitoring WRITE setMonitoring NOTIFY monitoringChanged)

public:
    // The dongle names its nodes after the product and a serial; matching the
    // prefix keeps working if another dongle with a different serial is used.
    static constexpr const char *SinkPrefix = "alsa_output.usb-Generic_ROG_DELTA_S_WIRELESS";
    static constexpr const char *SourcePrefix = "alsa_input.usb-Generic_ROG_DELTA_S_WIRELESS";

    struct Node {
        bool found = false;
        QString name;
        double volume = 0;  // 1.0 = 100 %
        bool muted = false;
        int rate = 0;
        int bits = 0;
    };

    explicit Audio(QObject *parent = nullptr);
    ~Audio() override;

    bool ready() const { return m_refreshed; }
    bool present() const { return m_sink.found; }
    QString sinkName() const { return m_sink.name; }
    QString sourceName() const { return m_source.name; }
    double outputVolume() const { return m_sink.volume; }
    bool outputMuted() const { return m_sink.muted; }
    double inputVolume() const { return m_source.volume; }
    bool inputMuted() const { return m_source.muted; }
    bool isDefault() const;
    QString format() const;
    QString error() const { return m_error; }
    bool metering() const { return m_metering; }
    void setMetering(bool on);
    double level() const { return m_level; }
    bool monitoring() const { return m_monitoring; }
    void setMonitoring(bool on);

    Q_INVOKABLE void setOutputVolume(double volume);
    Q_INVOKABLE void setInputVolume(double volume);
    Q_INVOKABLE void toggleOutputMute();
    Q_INVOKABLE void toggleInputMute();
    Q_INVOKABLE void makeDefault();
    Q_INVOKABLE void refresh();

    // While the headset is off, sound and microphone can go to the next best
    // device (laptop, or Bluetooth headphones), and come back afterwards. Only
    // a switch this class made is undone, so a choice made by hand stays.
    void moveToFallback();
    void returnToHeadset();

    // Pure parsing, kept static so tests can feed recorded pactl output.
    static Node findNode(const QByteArray &pactlJson, const QString &prefix);
    static QString defaultName(const QByteArray &infoJson, const char *key);
    // The device PipeWire would pick without the headset: the highest
    // priority.session that is neither the headset nor a filter or monitor.
    static QString fallbackNode(const QByteArray &pactlJson, const QString &headsetPrefix);
    // Peak of a block of signed 16-bit samples, mapped from -60..0 dBFS to 0..1.
    static double peakLevel(const QByteArray &samples);

signals:
    void stateChanged();
    void meteringChanged();
    void levelChanged();
    void monitoringChanged();
    // The dongle was plugged in or pulled out.
    void presenceChanged(bool present);

private:
    void startSubscribe();
    void runQuery(const QStringList &args, std::function<void(const QByteArray &)> done);
    void flushVolumes();
    void updateMeter();
    void updateMonitor();
    void applyWant();
    void saveMoved();
    static void stop(QProcess &process);

    Node m_sink, m_source;
    QString m_defaultSink, m_defaultSource;
    QString m_fallbackSink, m_fallbackSource;
    QString m_movedSink, m_movedSource;  // defaults we switched to, to undo later
    enum Want { Leave, Fallback, Headset } m_want = Leave;
    bool m_refreshed = false;
    QString m_error;
    int m_pendingQueries = 0;
    bool m_refreshAgain = false;
    QProcess m_subscribe;
    QTimer m_refreshDebounce, m_resubscribe;

    // Slider drags send many values; only the latest one is applied, at most
    // every 30 ms, so pactl never queues up behind the hand.
    double m_wantOutput = -1, m_wantInput = -1;
    QTimer m_volumeTimer;

    bool m_metering = false;
    double m_level = 0;
    QProcess m_meter;
    QByteArray m_meterCarry;
    QTimer m_meterDecay;

    bool m_monitoring = false;
    QProcess m_monitor;
};
