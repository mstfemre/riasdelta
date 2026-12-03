#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

#include "alerts.h"
#include "audio.h"
#include "battery.h"
#include "processing.h"
#include "theme.h"
#include "translator.h"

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
        // A write that fails while the node is still listed (a hung receiver
        // answers ETIMEDOUT) used to rescan -> query -> rescan until the stack
        // overflowed. /dev/full stands in: every write to it fails.
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("hidraw4/device");
        write(dir.path() + "/hidraw4/device/uevent", "HID_ID=0003:00000B05:00001A31\n");
        write(dir.path() + "/hidraw4/device/report_descriptor", QByteArray("\x06\x00\xff\x09\x01", 5));
        QTemporaryDir dev;
        QVERIFY(QFile::link("/dev/full", dev.path() + "/hidraw4"));
        Battery battery(dir.path(), dev.path());
        QCOMPARE(battery.state(), Battery::Unresponsive);
        battery.rescan();  // same receiver, still hung: left alone
        QCOMPARE(battery.state(), Battery::Unresponsive);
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
