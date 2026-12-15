#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <memory>
#include <fcntl.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

#include "alerts.h"
#include "audio.h"
#include "battery.h"
#include "processing.h"
#include "session.h"
#include "theme.h"
#include "translator.h"

// A fake receiver on a pseudo-terminal: Battery writes its 65-byte requests
// into the slave, this reads them from the master and answers from a script.
struct FakePty {
    int master = -1, slave = -1;
    QString slavePath;
    std::unique_ptr<QSocketNotifier> notifier;
    QByteArray pending;
    QList<QByteArray> queue;  // one-off answers, used first
    QByteArray sticky;        // answer once the queue is empty
    bool silent = false;
    int asked = 0;

    static QByteArray on(int level) { return QByteArray("\x12\x07\x00\x00\x02", 5) + char(level); }
    static QByteArray off() { return QByteArray("\xff\xaa", 2); }

    bool open()
    {
        master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0)
            return false;
        slavePath = QString::fromLocal8Bit(ptsname(master));
        // Our own slave fd keeps the raw settings for the whole test.
        slave = ::open(slavePath.toLocal8Bit().constData(), O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (slave < 0)
            return false;
        termios t;
        tcgetattr(slave, &t);
        cfmakeraw(&t);
        t.c_lflag &= ~(ECHO | ICANON);
        tcsetattr(slave, TCSANOW, &t);
        notifier = std::make_unique<QSocketNotifier>(master, QSocketNotifier::Read);
        QObject::connect(notifier.get(), &QSocketNotifier::activated, notifier.get(), [this] { readRequests(); });
        return true;
    }

    void close()
    {
        notifier.reset();
        if (master >= 0) ::close(master);
        if (slave >= 0) ::close(slave);
        master = slave = -1;
    }

    void readRequests()
    {
        char buffer[512];
        const ssize_t n = ::read(master, buffer, sizeof buffer);
        if (n <= 0) {
            if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
                notifier->setEnabled(false);
            return;
        }
        pending.append(buffer, int(n));
        while (pending.size() >= 65) {
            const QByteArray request = pending.left(65);
            pending.remove(0, 65);
            if (request.left(3) != QByteArray("\x00\x12\x07", 3))
                continue;
            ++asked;
            if (silent)
                continue;
            const QByteArray reply = queue.isEmpty() ? sticky : queue.takeFirst();
            if (!reply.isEmpty())
                (void)::write(master, reply.constData(), reply.size());
        }
    }
};

struct Rig {
    QTemporaryDir sys, dev, settings;
    FakePty fake;
    std::unique_ptr<Battery> battery;
    std::unique_ptr<Alerts> alerts;
    std::unique_ptr<QSignalSpy> events;
    QList<QPair<Battery::State, int>> log;  // every change of state/level
    QElapsedTimer clock;

    void makeSysNode()
    {
        QDir(sys.path()).mkpath("hidraw4/device");
        writeFile(sys.path() + "/hidraw4/device/uevent", "HID_ID=0003:00000B05:00001A31\n");
        writeFile(sys.path() + "/hidraw4/device/report_descriptor", QByteArray("\x06\x00\xff\x09\x01", 5));
    }
    bool plugIn()
    {
        if (!fake.open()) return false;
        makeSysNode();
        return QFile::link(fake.slavePath, dev.path() + "/hidraw4");
    }
    void unplug()
    {
        QDir(sys.path() + "/hidraw4").removeRecursively();
        QFile::remove(dev.path() + "/hidraw4");
        fake.close();
    }
    bool start(const QByteArray &sticky, bool eager = false)
    {
        fake.sticky = sticky;
        if (!plugIn()) return false;
        battery = std::make_unique<Battery>(sys.path(), dev.path());
        battery->setEager(eager);
        QObject::connect(battery.get(), &Battery::changed, battery.get(),
                         [this] { log << qMakePair(battery->state(), battery->level()); });
        alerts = std::make_unique<Alerts>(battery.get(), nullptr, settings.path() + "/s.ini", false);
        events = std::make_unique<QSignalSpy>(alerts.get(), &Alerts::announced);
        clock.start();
        return true;
    }
    QList<int> eventsOf(Alerts::Event e) const
    {
        QList<int> levels;
        for (const auto &args : *events)
            if (args.at(0).value<Alerts::Event>() == e)
                levels << args.at(1).toInt();
        return levels;
    }
    bool everLeftKnownAfterFirstKnown() const
    {
        bool seen = false;
        for (const auto &[state, level] : log) {
            if (state == Battery::Known) seen = true;
            else if (seen) return true;
        }
        return false;
    }
    static void writeFile(const QString &path, const QByteArray &contents)
    {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(contents);
    }
};


class RiasDeltaTests : public QObject {
    Q_OBJECT

private slots:
    // ---- processing ------------------------------------------------------------

    void flatPresetIsTransparent()
    {
        Processing::Settings s;
        s.preset = "flat";
        QCOMPARE(Processing::preampFor(s), 0.0);
        for (double f : {30.0, 1000.0, 15000.0})
            QVERIFY(std::abs(Processing::responseDb(Processing::activeBands(s), f)) < 1e-9);
    }

    void preampMatchesAutoEq()
    {
        // AutoEq gives -6.1 dB for both pad presets; ours is computed from the
        // curve, so it may round a tenth further down but never less headroom.
        for (const char *id : {"harman-leather", "harman-fabric"}) {
            Processing::Settings s;
            s.preset = id;
            const double preamp = Processing::preampFor(s);
            QVERIFY2(preamp <= -6.0 && preamp >= -6.6, qPrintable(QString::number(preamp)));
        }
    }

    void balancedNeedsNoPreampWithTheLimiter()
    {
        // The default must not turn the headset down: that is what made the
        // pad presets quiet. Without a limiter it still keeps full headroom.
        Processing::Settings s;
        QCOMPARE(s.preset, QString("balanced"));
        QCOMPARE(Processing::preampFor(s, true), 0.0);
        QVERIFY(Processing::preampFor(s) < -3);
        const auto bands = Processing::activeBands(s);
        for (double f : {200.0, 300.0, 500.0})
            QVERIFY(std::abs(Processing::responseDb(bands, f)) < 1.5);  // mids stay where they are
    }

    void bassBoostAddsHeadroom()
    {
        Processing::Settings s;
        const double before = Processing::preampFor(s);
        s.bass = 6;
        QVERIFY(Processing::preampFor(s) < before - 3);
    }

    void limiterKeepsLessHeadroom()
    {
        // The user's settings that sounded quiet: -11.2 dB without a limiter.
        Processing::Settings s;
        s.preset = "harman-fabric";
        s.bass = 5;
        s.treble = 1;
        const double plain = Processing::preampFor(s), limited = Processing::preampFor(s, true);
        QVERIFY2(plain <= -11, qPrintable(QString::number(plain)));
        QVERIFY(std::abs(limited - (plain + Processing::LimiterAllowance)) < 0.15);
        // The preset alone rises a little over the allowance: almost no preamp.
        s.bass = 0;
        s.treble = 0;
        const double preset = Processing::preampFor(s, true);
        QVERIFY2(preset <= 0 && preset > -1, qPrintable(QString::number(preset)));
        // A curve that never rises above the allowance needs none at all.
        s.preset = "flat";
        s.bass = 4;
        QCOMPARE(Processing::preampFor(s, true), 0.0);
        s.eqEnabled = false;
        QCOMPARE(Processing::preampFor(s, true), 0.0);
    }

    void limiterEndsTheGraph()
    {
        Processing::Settings s;
        const QString eq = Processing::eqConfig(s, "sink.x", true);
        QVERIFY(eq.contains("plugin = \"fast_lookahead_limiter_1913\" label = fastLookaheadLimiter"));
        QVERIFY(eq.contains("{ output = \"treble:Out\" input = \"lim:Input 1\" }"));
        QVERIFY(eq.contains("outputs = [ \"lim:Output 1\" ]"));
        const QString plain = Processing::eqConfig(s, "sink.x");
        QVERIFY(!plain.contains("lim"));
        QVERIFY(plain.contains("outputs = [ \"treble:Out\" ]"));
    }

    // ---- alerts ----------------------------------------------------------------

    void alertsStayQuietAtStartup()
    {
        Alerts::Tracker t;
        QVERIFY(t.update(Battery::Known, 80).isEmpty());  // already on at login
        Alerts::Tracker u;
        QVERIFY(u.update(Battery::HeadsetOff, -1).isEmpty());  // already off at login
        QCOMPARE(u.update(Battery::Known, 80), QList<Alerts::Event>{Alerts::Connected});
    }

    void alertsFollowTheHeadset()
    {
        Alerts::Tracker t;
        t.update(Battery::Known, 80);
        QCOMPARE(t.update(Battery::HeadsetOff, -1), QList<Alerts::Event>{Alerts::Disconnected});
        QVERIFY(t.update(Battery::HeadsetOff, -1).isEmpty());  // once
        QCOMPARE(t.update(Battery::Known, 79), QList<Alerts::Event>{Alerts::Connected});
        // Unplugging the receiver is not "headset off"; plugging back is quiet.
        QVERIFY(t.update(Battery::NoDongle, -1).isEmpty());
        QVERIFY(t.update(Battery::Known, 79).isEmpty());
    }

    void lowBatteryWarnsOncePerThreshold()
    {
        Alerts::Tracker t;
        int low = 0;
        QVERIFY(t.update(Battery::Known, 25, &low).isEmpty());
        QCOMPARE(t.update(Battery::Known, 20, &low), QList<Alerts::Event>{Alerts::Low});
        QCOMPARE(low, 20);
        QVERIFY(t.update(Battery::Known, 19, &low).isEmpty());
        QVERIFY(t.update(Battery::Known, 15, &low).isEmpty());
        QCOMPARE(t.update(Battery::Known, 10, &low), QList<Alerts::Event>{Alerts::Low});
        QCOMPARE(low, 10);
        // Starting low warns once, at the lowest threshold crossed.
        Alerts::Tracker u;
        QCOMPARE(u.update(Battery::Known, 4, &low), QList<Alerts::Event>{Alerts::Low});
        QCOMPARE(low, 5);
        QVERIFY(u.update(Battery::Known, 3, &low).isEmpty());
        // Charged: the level jumps up and the warnings re-arm.
        QVERIFY(u.update(Battery::Known, 90, &low).isEmpty());
        QCOMPARE(u.update(Battery::Known, 20, &low), QList<Alerts::Event>{Alerts::Low});
    }

    void hungReceiverWarnsOnce()
    {
        Alerts::Tracker t;
        QCOMPARE(t.update(Battery::Unresponsive, -1), QList<Alerts::Event>{Alerts::ReceiverHung});
        QVERIFY(t.update(Battery::Unresponsive, -1).isEmpty());
        t.update(Battery::NoDongle, -1);
        QCOMPARE(t.update(Battery::Unresponsive, -1), QList<Alerts::Event>{Alerts::ReceiverHung});
    }

    void fallbackSkipsHeadsetFiltersAndMonitors()
    {
        const QByteArray sinks = R"([
            {"name":"alsa_output.usb-Generic_ROG_DELTA_S_WIRELESS_X-00.analog-stereo","properties":{"device.api":"alsa","priority.session":"1009"}},
            {"name":"effect_input.delta_s_eq","properties":{"priority.session":"5000"}},
            {"name":"alsa_output.pci-0000_00_1f.3.analog-stereo","properties":{"device.api":"alsa","priority.session":"2000"}},
            {"name":"alsa_output.pci-0000_01_00.1.hdmi-stereo","properties":{"device.api":"alsa","priority.session":"1100"}},
            {"name":"rdtest_null","properties":{"priority.session":"9000"}}])";
        QCOMPARE(Audio::fallbackNode(sinks, Audio::SinkPrefix), QString("alsa_output.pci-0000_00_1f.3.analog-stereo"));
        const QByteArray sources = R"([
            {"name":"alsa_output.pci-0000_00_1f.3.analog-stereo.monitor","properties":{"device.api":"alsa","priority.session":"3000"}},
            {"name":"effect_output.delta_s_mic","properties":{"device.api":"alsa","priority.session":"3000"}},
            {"name":"alsa_input.pci-0000_00_1f.3.analog-stereo","properties":{"device.api":"alsa","priority.session":"2009"}}])";
        QCOMPARE(Audio::fallbackNode(sources, Audio::SourcePrefix), QString("alsa_input.pci-0000_00_1f.3.analog-stereo"));
        QCOMPARE(Audio::fallbackNode("[]", Audio::SinkPrefix), QString());
    }

    void eqOffZeroesEverything()
    {
        Processing::Settings s;
        s.eqEnabled = false;
        s.bass = 6;
        for (const auto &[name, value] : Processing::eqParams(s)) {
            if (name.endsWith(":Gain"))
                QCOMPARE(value, 0.0);
            if (name == "pre:Mult")
                QCOMPARE(value, 1.0);
        }
    }

    void presetsFitTheSlots()
    {
        for (const auto &p : Processing::allPresets()) {
            QCOMPARE(p.bands.size(), Processing::BandCount);
            for (int i = 0; i < Processing::BandCount; ++i)
                QCOMPARE(p.bands[i].type, Processing::SlotTypes[i]);
        }
        QCOMPARE(Processing::presetById("nonsense").id, QString("balanced"));
    }

    void noiseSwitchPicksTheMixerInput()
    {
        Processing::Settings s;
        s.micBoost = 6;
        auto get = [](const QList<Processing::Param> &ps, const QString &n) {
            for (const auto &[name, v] : ps) if (name == n) return v;
            return -1.0;
        };
        const double boost = std::pow(10, 6 / 20.0);
        auto on = Processing::micParams(s, true);
        QCOMPARE(get(on, "mix:Gain 1"), boost);
        QCOMPARE(get(on, "mix:Gain 2"), 0.0);
        s.noiseEnabled = false;
        auto off = Processing::micParams(s, true);
        QCOMPARE(get(off, "mix:Gain 1"), 0.0);
        QCOMPARE(get(off, "mix:Gain 2"), boost);
        // Without RNNoise the dry signal is the only input.
        QCOMPARE(Processing::micParams(s, false).size(), 1);
    }

    void configsDescribeTheGraph()
    {
        Processing::Settings s;
        const QString eq = Processing::eqConfig(s, "sink.x");
        QVERIFY(eq.contains("name = b10 label = bq_peaking"));
        QVERIFY(eq.contains("{ output = \"bass:Out\" input = \"treble:In\" }"));
        QVERIFY(eq.contains("filter.smart.target = { node.name = \"sink.x\" }"));
        // Without a name: any Delta S receiver, whatever its serial.
        QVERIFY(Processing::eqConfig(s, {}).contains(
            "filter.smart.target = { api.alsa.card.name = \"ROG DELTA S WIRELESS\" media.class = \"Audio/Sink\" }"));
        QVERIFY(Processing::micConfig(s, true, {}).contains(
            "filter.smart.target = { api.alsa.card.name = \"ROG DELTA S WIRELESS\" media.class = \"Audio/Source\" }"));
        const QString mic = Processing::micConfig(s, true, "src.x");
        QVERIFY(mic.contains("label = noise_suppressor_mono"));
        QVERIFY(mic.contains("{ output = \"hp:Out\" input = \"mix:In 2\" }"));
        QVERIFY(!Processing::micConfig(s, false, {}).contains("rnnoise_ladspa"));
    }

    void propsArgumentQuotesNames()
    {
        QCOMPARE(Processing::propsArgument({{"rn:VAD Threshold (%)", 50}, {"mix:Gain 1", 0.5}}),
                 QString("{ params = [ \"rn:VAD Threshold (%)\" 50.0 \"mix:Gain 1\" 0.5 ] }"));
    }

    void settingsRoundTripAndWriteConfigs()
    {
        QTemporaryDir dir;
        {
            Processing p(dir.path() + "/conf.d", dir.path() + "/settings.ini", false, dir.path() + "/missing.so");
            QVERIFY(QFile::exists(dir.path() + "/conf.d/20-delta-s-eq.conf"));
            QVERIFY(QFile::exists(dir.path() + "/conf.d/21-delta-s-mic.conf"));
            QVERIFY(!p.noiseAvailable());
            p.setPreset("harman-fabric");
            p.setBass(2.3);  // snaps to 0.5 dB steps
            QCOMPARE(p.bass(), 2.5);
            QTRY_VERIFY(QFile::exists(dir.path() + "/settings.ini"));
        }
        const auto s = Processing::loadSettings(dir.path() + "/settings.ini");
        QCOMPARE(s.preset, QString("harman-fabric"));
        QCOMPARE(s.bass, 2.5);
    }

    // ---- audio -----------------------------------------------------------------

    void findsTheHeadsetInPactlJson()
    {
        const QByteArray json = R"([
          {"name":"alsa_output.pci-0000_00_1f.3.analog-stereo","mute":false,"volume":{"front-left":{"value":65536}},"sample_specification":"s32le 2ch 48000Hz"},
          {"name":"alsa_output.usb-Generic_ROG_DELTA_S_WIRELESS_X-00.analog-stereo","mute":true,
           "volume":{"front-left":{"value":32768},"front-right":{"value":39322}},"sample_specification":"s16le 2ch 48000Hz"}
        ])";
        const auto node = Audio::findNode(json, Audio::SinkPrefix);
        QVERIFY(node.found);
        QVERIFY(node.muted);
        QCOMPARE(node.rate, 48000);
        QCOMPARE(node.bits, 16);
        QVERIFY(std::abs(node.volume - 0.6) < 0.001);
    }

    void skipsMonitorSources()
    {
        const QByteArray json = R"([{"name":"alsa_input.usb-Generic_ROG_DELTA_S_WIRELESS_X.monitor","mute":false,"volume":{}}])";
        QVERIFY(!Audio::findNode(json, Audio::SourcePrefix).found);
    }

    void peakLevelMapsDecibels()
    {
        QCOMPARE(Audio::peakLevel(QByteArray(64, '\0')), 0.0);
        qint16 full[2] = {32767, -32768};
        QVERIFY(Audio::peakLevel(QByteArray(reinterpret_cast<char *>(full), 4)) > 0.99);
        qint16 quiet[1] = {33};  // about -60 dBFS
        QVERIFY(Audio::peakLevel(QByteArray(reinterpret_cast<char *>(quiet), 2)) < 0.01);
    }

    // ---- battery ---------------------------------------------------------------

    void zeroPercentMeansNoLevel()
    {
        QByteArray answer(64, '\0');
        answer.replace(0, 6, QByteArray("\x12\x07\x00\x00\x02\x00", 6));
        const auto r = Battery::parseReport(answer);
        QVERIFY(r.valid);
        QVERIFY(r.headsetOff);
    }

    void oneOffAnswerIsNotADisconnect()
    {
        Battery::Judge j;
        Battery::Reading off;
        off.valid = off.headsetOff = true;
        Battery::Reading on;
        on.valid = true;
        on.level = 74;
        // A single "no level" while on is asked again, and a good answer clears it.
        QCOMPARE(j.judge(Battery::Known, 75, off), Battery::Judge::AskAgain);
        QCOMPARE(j.judge(Battery::Known, 75, on), Battery::Judge::Accept);
        QCOMPARE(j.judge(Battery::Known, 74, off), Battery::Judge::AskAgain);
        QCOMPARE(j.judge(Battery::Known, 74, off), Battery::Judge::AskAgain);
        // The third in a row counts.
        QCOMPARE(j.judge(Battery::Known, 74, off), Battery::Judge::Accept);
        // When the level is not known yet there is nothing to doubt.
        Battery::Judge k;
        QCOMPARE(k.judge(Battery::Waiting, -1, off), Battery::Judge::Accept);
    }

    void suddenDropIsConfirmedFirst()
    {
        Battery::Judge j;
        Battery::Reading r;
        r.valid = true;
        r.level = 3;
        QCOMPARE(j.judge(Battery::Known, 75, r), Battery::Judge::AskAgain);
        r.level = 75;  // it was a glitch
        QCOMPARE(j.judge(Battery::Known, 75, r), Battery::Judge::Accept);
        r.level = 3;
        QCOMPARE(j.judge(Battery::Known, 75, r), Battery::Judge::AskAgain);
        QCOMPARE(j.judge(Battery::Known, 75, r), Battery::Judge::Accept);  // said twice: real
        r.level = 72;  // normal drain is taken at once
        QCOMPARE(j.judge(Battery::Known, 75, r), Battery::Judge::Accept);
    }

    void findsTheVendorInterface()
    {
        QTemporaryDir dir;
        auto node = [&](const QString &name, const QByteArray &id, const QByteArray &descriptor) {
            QDir(dir.path()).mkpath(name + "/device");
            write(dir.path() + "/" + name + "/device/uevent", "DRIVER=hid-generic\nHID_ID=" + id + "\n");
            write(dir.path() + "/" + name + "/device/report_descriptor", descriptor);
        };
        node("hidraw3", "0003:00000B05:00001A31", QByteArray("\x05\x0c\x09\x01", 4));  // media keys
        node("hidraw4", "0003:00000B05:00001A31", QByteArray("\x06\x00\xff\x09\x01", 5));
        node("hidraw5", "0003:0000046D:0000C52B", QByteArray("\x06\x00\xff\x09\x01", 5));
        QCOMPARE(Battery::findControlNode(dir.path()), QString("hidraw4"));
    }

    void readsTheLevelFromTheStatusAnswer()
    {
        QCOMPARE(Battery::queries(), QList<QByteArray>{QByteArray("\x12\x07", 2)});
        // Captured from a Delta S Wireless at 90 %.
        QByteArray answer(64, '\0');
        answer.replace(0, 6, QByteArray("\x12\x07\x00\x00\x02\x5a", 6));
        auto r = Battery::parseReport(answer);
        QVERIFY(r.valid);
        QVERIFY(!r.headsetOff);
        QCOMPARE(r.level, 90);

        answer[5] = char(0xFE);  // not reported yet
        QVERIFY(Battery::parseReport(answer).headsetOff);
        QVERIFY(Battery::parseReport(QByteArray("\xff\xaa", 2)).headsetOff);
        // Answers to other commands are left alone.
        QVERIFY(!Battery::parseReport(QByteArray("\x12\x00\x00\x00\x14\x00", 6)).valid);
    }

    void noReceiverMeansNoDongle()
    {
        QTemporaryDir dir;
        Battery battery(dir.path(), dir.path());
        QCOMPARE(battery.state(), Battery::NoDongle);
        QCOMPARE(battery.level(), -1);
    }

    void hungReceiverDoesNotRecurse()
    {
        // A write that fails while the node is still listed used to rescan ->
        // query -> rescan until the stack overflowed. Here every write fails
        // (EIO) and nothing ever answers.
        Battery::writeForTests = [](int, const void *, size_t) -> ssize_t {
            errno = EIO;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(FakePty::on(60)));
        // Not at the first failed write: it is tried twice more first.
        QVERIFY(r.battery->state() != Battery::Unresponsive);
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Unresponsive, 10000);
        r.battery->rescan();  // not a timeout: tried again, still failing
        Battery::writeForTests = nullptr;
        QCOMPARE(r.battery->state(), Battery::Unresponsive);
    }

    void timedOutReceiverIsLeftAlone()
    {
        // ETIMEDOUT is the real firmware hang: every write blocks for seconds,
        // so the receiver is not touched again until it is enumerated anew.
        static int writes = 0;
        writes = 0;
        Battery::writeForTests = [](int, const void *, size_t) -> ssize_t {
            ++writes;
            errno = ETIMEDOUT;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(FakePty::off()));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Unresponsive, 10000);
        const int before = writes;
        r.battery->rescan();
        QTest::qWait(3500);  // a watch round
        Battery::writeForTests = nullptr;
        QCOMPARE(r.battery->state(), Battery::Unresponsive);
        QCOMPARE(writes, before);
        QCOMPARE(r.eventsOf(Alerts::ReceiverHung).size(), 1);
    }

    void protocolErrorsWithAnswersAreNotAHang()
    {
        // Captured 2026-12-15 with the headset off: now and then a write fails
        // with EPROTO although the receiver took it and answers. Closing the
        // node on it lost those answers, three in a row counted as a hung
        // receiver, and the app sat in Unresponsive all day with a critical
        // notice up. Worst case here: every write says EPROTO.
        Battery::writeForTests = [](int fd, const void *data, size_t size) -> ssize_t {
            if (::write(fd, data, size) < 0)
                return -1;
            errno = EPROTO;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(QByteArray("\x12\x07\x00\x00\x00\x00", 6)));  // off, as captured
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::HeadsetOff, 3000);
        QTest::qWait(12000);
        Battery::writeForTests = nullptr;
        for (const auto &entry : r.log)
            QVERIFY(entry.first != Battery::Unresponsive);
        QVERIFY(r.events->isEmpty());
        QVERIFY(r.fake.asked >= 3);
    }

    void lateAnswerToTheThirdFailureCounts()
    {
        // Two failed writes nobody answers, then ones that fail with EPROTO
        // but are answered: the answer to the third must still be read.
        static int writes = 0;
        writes = 0;
        Battery::writeForTests = [](int fd, const void *data, size_t size) -> ssize_t {
            if (++writes > 2 && ::write(fd, data, size) < 0)
                return -1;
            errno = EPROTO;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(FakePty::on(70)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 10000);
        QTest::qWait(3000);
        Battery::writeForTests = nullptr;
        for (const auto &entry : r.log)
            QVERIFY(entry.first != Battery::Unresponsive);
        QVERIFY(r.eventsOf(Alerts::ReceiverHung).isEmpty());
    }

    void mixedFailuresAreNotLockedOut()
    {
        // EPROTO, EPROTO, then a timeout: not all timeouts, so not the
        // firmware hang; the app keeps trying and recovers by itself.
        static int writes = 0;
        writes = 0;
        Battery::writeForTests = [](int, const void *, size_t) -> ssize_t {
            errno = ++writes % 3 == 0 ? ETIMEDOUT : EPROTO;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(FakePty::on(55)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Unresponsive, 12000);
        Battery::writeForTests = nullptr;
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 15000);
        QCOMPARE(r.battery->level(), 55);
    }

    void unresponsiveWithoutTimeoutComesBack()
    {
        // Writes that fail with no answer (not a timeout) for a while, then work.
        Battery::writeForTests = [](int, const void *, size_t) -> ssize_t {
            errno = EIO;
            return -1;
        };
        Rig r;
        QVERIFY(r.start(FakePty::on(60)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Unresponsive, 10000);
        Battery::writeForTests = nullptr;
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 15000);
        QCOMPARE(r.battery->level(), 60);
        QCOMPARE(r.eventsOf(Alerts::ReceiverHung).size(), 1);
    }

    // ---- battery + alerts against a fake receiver --------------------------------

    void fakeStartupOn()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        QCOMPARE(r.battery->level(), 75);
        QTest::qWait(500);
        QVERIFY(r.events->isEmpty());
        QVERIFY(r.fake.asked >= 1);
    }

    void fakeStartupOffThenOn()
    {
        Rig r;
        QVERIFY(r.start(FakePty::off()));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::HeadsetOff, 3000);
        QTest::qWait(8600);  // the first settled off only sets the scene
        QVERIFY(r.events->isEmpty());
        r.fake.sticky = FakePty::on(75);
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 5000);  // background poll, 3 s
        QCOMPARE(r.battery->level(), 75);
        QTest::qWait(500);
        QCOMPARE(r.eventsOf(Alerts::Connected).size(), 1);
        QCOMPARE(r.events->size(), 1);
    }

    void fakeSingleNoLevelAnswerIsIgnored()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.queue << QByteArray("\x12\x07\x00\x00\x02\xfe", 6);
        r.battery->query();  // stands in for the 30 s poll
        QTRY_VERIFY_WITH_TIMEOUT(r.fake.asked >= 3 && r.fake.queue.isEmpty(), 3000);
        QTest::qWait(1500);  // the confirming ask comes 600 ms later
        QCOMPARE(r.battery->state(), Battery::Known);
        QCOMPARE(r.battery->level(), 75);
        QVERIFY(!r.everLeftKnownAfterFirstKnown());
        QVERIFY(r.events->isEmpty());
    }

    void fakeSingleGlitchLevelIsIgnored()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.queue << FakePty::on(3);
        r.battery->query();
        QTest::qWait(2000);
        QCOMPARE(r.battery->state(), Battery::Known);
        QCOMPARE(r.battery->level(), 75);
        for (const auto &[state, level] : r.log)
            QVERIFY(level != 3);
        QVERIFY(!r.everLeftKnownAfterFirstKnown());
        QVERIFY(r.events->isEmpty());
    }

    void fakeZeroPercentForeverIsOffNotLow()
    {
        // "Battery empty" plus "disconnected" when the headset was switched off.
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.sticky = FakePty::on(0);
        r.battery->query();
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::HeadsetOff, 4000);  // 3 answers, 600 ms apart
        QElapsedTimer sinceOff;
        sinceOff.start();
        QTest::qWait(7000);
        QVERIFY(r.events->isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(r.eventsOf(Alerts::Disconnected).size(), 1, 3000);
        QVERIFY2(sinceOff.elapsed() >= 7000, qPrintable(QString::number(sinceOff.elapsed())));
        QTest::qWait(4000);
        QCOMPARE(r.events->size(), 1);
        QVERIFY(r.eventsOf(Alerts::Low).isEmpty());
    }

    void fakeRealOffThenOn()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.sticky = FakePty::off();
        r.battery->query();
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::HeadsetOff, 4000);
        QElapsedTimer sinceOff;
        sinceOff.start();
        QTest::qWait(7000);
        QVERIFY(r.events->isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(r.eventsOf(Alerts::Disconnected).size(), 1, 3000);
        QVERIFY2(sinceOff.elapsed() >= 7000, qPrintable(QString::number(sinceOff.elapsed())));
        r.fake.sticky = FakePty::on(70);
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(r.eventsOf(Alerts::Connected).size(), 1, 1000);
        QTest::qWait(1000);
        QCOMPARE(r.events->size(), 2);
        QVERIFY(r.eventsOf(Alerts::Low).isEmpty());
    }

    void fakeShortDropAnnouncesNothing()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.sticky = FakePty::off();
        r.battery->query();
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::HeadsetOff, 4000);
        QTest::qWait(2000);
        r.fake.sticky = FakePty::on(75);  // back after ~3 s; the 3 s poll sees it
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 5000);
        QTest::qWait(9000);  // longer than DisconnectDelay: nothing may fire late
        QVERIFY(r.events->isEmpty());
    }

    void fakeLowBatteryPath()
    {
        Rig r;
        QVERIFY(r.start(FakePty::on(25)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        QVERIFY(r.events->isEmpty());
        for (int level : {20, 19, 10, 5}) {
            r.fake.sticky = FakePty::on(level);
            r.battery->query();
            QTRY_COMPARE_WITH_TIMEOUT(r.battery->level(), level, 2000);  // steps of <=10: no confirmation
        }
        QTest::qWait(1000);
        QCOMPARE(r.eventsOf(Alerts::Low), (QList<int>{20, 10, 5}));
        QCOMPARE(r.events->size(), 3);
    }

    void fakeSilentReceiverWhileKnown()
    {
        // Documents current behaviour: no answer is not an off while Known.
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.fake.silent = true;
        const int asked = r.fake.asked;
        r.battery->query();
        QTRY_VERIFY_WITH_TIMEOUT(r.fake.asked > asked, 1000);
        QTest::qWait(12000);
        QCOMPARE(r.battery->state(), Battery::Known);
        QCOMPARE(r.battery->level(), 75);
        QVERIFY(r.events->isEmpty());
    }

    void fakeUnplugAndReplug()
    {
        // A pty can't fail a write with ENODEV, but closing its master makes the
        // slave read fail (EIO), which is the other way an unplug shows.
        Rig r;
        QVERIFY(r.start(FakePty::on(75)));
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        r.unplug();
        r.battery->query();  // poll after the unplug
        QTRY_VERIFY_WITH_TIMEOUT(r.battery->state() == Battery::NoDongle, 4000);
        QTest::qWait(500);
        QVERIFY(r.events->isEmpty());
        // Replug: new node, new pty.
        r.fake.sticky = FakePty::on(60);
        QVERIFY(r.plugIn());
        r.battery->rescan();
        QTRY_COMPARE_WITH_TIMEOUT(r.battery->state(), Battery::Known, 3000);
        QCOMPARE(r.battery->level(), 60);
        QTest::qWait(1000);
        QVERIFY(r.events->isEmpty());
    }

    // ---- session ---------------------------------------------------------------

    void startAtLoginWritesAndRemovesOnlyItsOwnOverride()
    {
        QTemporaryDir dir;
        Session session(dir.path());
        QVERIFY(session.startAtLogin());  // no override: the system entry runs
        session.setStartAtLogin(false);
        QVERIFY(!session.startAtLogin());
        QFile written(dir.path() + "/riasdelta.desktop");
        QVERIFY(written.open(QIODevice::ReadOnly));
        QVERIFY(written.readAll().contains("Hidden=true"));
        written.close();
        session.setStartAtLogin(true);
        QVERIFY(session.startAtLogin());
        QVERIFY(!QFile::exists(dir.path() + "/riasdelta.desktop"));
        // An override the user wrote is never deleted.
        write(dir.path() + "/riasdelta.desktop", "[Desktop Entry]\nHidden=true\n");
        Session other(dir.path());
        QVERIFY(!other.startAtLogin());
        other.setStartAtLogin(true);
        QVERIFY(QFile::exists(dir.path() + "/riasdelta.desktop"));
    }

    // ---- theme and language ----------------------------------------------------

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void translatorUsesAppDefaultWithoutOmarchyLanguage()
    {
        QTemporaryDir dir;
        write(dir.path() + "/tr.json", R"({"Sound": "Ses"})");
        Translator translator(dir.path() + "/language", dir.path(), "tr");
        QCOMPARE(translator.language(), QString("tr"));
        QCOMPARE(translator.translate("Main", "Sound"), QString("Ses"));
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "da\n");
        write(dir.path() + "/tr.json", R"({"Sound": "Ses"})");
        Translator translator(dir.path() + "/language", dir.path(), "tr");
        QCOMPARE(translator.language(), QString("da"));
        QVERIFY(translator.translate("Main", "Sound").isNull());
    }

    void turkishCatalogCoversEveryString()
    {
        // Every qsTr() in the QML and every tr() / QT_TR_NOOP() in the C++ has
        // a Turkish entry, so nothing shows in English.
        QFile catalog(QStringLiteral(SRCDIR) + "/../src/i18n/tr.json");
        QVERIFY(catalog.open(QIODevice::ReadOnly));
        const auto object = QJsonDocument::fromJson(catalog.readAll()).object();
        // A plain literal: moc's tokenizer loses track inside custom-delimiter raw strings.
        const QRegularExpression call("(?:qsTr|\\btr|QT_TR_NOOP)\\(\"((?:[^\"\\\\]|\\\\.)*)\"\\)");
        for (const auto &info : QDir(QStringLiteral(SRCDIR) + "/../src").entryInfoList({"*.qml", "*.cpp"})) {
            QFile qml(info.filePath());
            QVERIFY(qml.open(QIODevice::ReadOnly));
            auto it = call.globalMatch(QString::fromUtf8(qml.readAll()));
            while (it.hasNext()) {
                const QString key = it.next().captured(1);
                QVERIFY2(object.contains(key), qPrintable(info.fileName() + ": " + key));
            }
        }
    }

private:
    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
};

QTEST_MAIN(RiasDeltaTests)
#include "riasdelta_tests.moc"
