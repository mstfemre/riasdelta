import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import RiasDelta

ApplicationWindow {
    id: win
    width: 440
    height: 900
    minimumWidth: 380
    minimumHeight: 560
    // Autostarted with --hide: it waits in the background (battery alerts)
    // until the app is launched again. Closing the window only hides it.
    visible: !startHidden
    title: "RiasDelta"
    color: "transparent"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    // The receiver counts as plugged in when PipeWire sees its sound card or
    // its HID node is there: one of them can be missing for a moment (a
    // PipeWire restart, the HID node coming up later) without it being gone.
    readonly property bool present: audio.present || battery.state !== Battery.NoDongle
    // Nothing is known yet at start-up: no "not plugged in" flash.
    readonly property bool starting: !audio.ready && battery.state === Battery.NoDongle
    // Volume, mute, default device, meter and monitor need the sound card.
    readonly property bool sinkReady: audio.present

    function percentOf(n) { return qsTr("%1%").arg(Number(Math.round(n)).toLocaleString(Qt.locale(), 'f', 0)) }
    function percent(v) { return percentOf(v * 100) }
    function pickPreset(i) { if (i < processing.presets.length) processing.preset = processing.presets[i].id }

    // Up/Down build on the last volume asked for, so held keys don't lose
    // steps while PipeWire catches up, and a volume set above 100% elsewhere
    // is never pulled down by pressing Up.
    property real volumeTarget: 0
    property double volumeAt: 0
    function stepVolume(d) {
        const now = Date.now()
        const base = now - volumeAt < 600 ? volumeTarget : audio.outputVolume
        const next = d > 0 ? (base >= 1 ? base : Math.min(1, base + d)) : Math.max(0, base + d)
        volumeTarget = next
        volumeAt = now
        audio.setOutputVolume(next)
    }
    function decibels(v) {
        const sign = v > 0 ? "+" : v < 0 ? "−" : ""
        return qsTr("%1 dB").arg(sign + Number(Math.abs(v)).toLocaleString(Qt.locale(), 'f', Math.abs(v) % 1 ? 1 : 0))
    }

    // Coming back to the window is when things may have changed behind our
    // back: the receiver replugged, a package installed, PipeWire restarted.
    onActiveChanged: if (active) { audio.refresh(); battery.rescan(); processing.sync() }

    // Hidden: nobody hears themselves by accident, and the battery is asked
    // less often.
    onVisibleChanged: if (!visible) audio.monitoring = false
    Binding { target: battery; property: "eager"; value: win.visible }
    // The corner radius follows Hyprland only while the window is shown.
    Binding { target: theme; property: "polling"; value: win.visible }

    // The meter records from the microphone only while someone can see it.
    Binding { target: audio; property: "metering"; value: win.active && win.visible && win.present }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: win.helpVisible; onActivated: win.helpVisible = false }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Space"; context: Qt.ApplicationShortcut; onActivated: audio.toggleOutputMute() }
    Shortcut { sequence: "Ctrl+M"; context: Qt.ApplicationShortcut; onActivated: audio.toggleInputMute() }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; onActivated: win.stepVolume(0.05) }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; onActivated: win.stepVolume(-0.05) }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; onActivated: processing.eqEnabled = !processing.eqEnabled }
    Shortcut { sequence: "N"; context: Qt.ApplicationShortcut; enabled: processing.noiseAvailable; onActivated: processing.noiseEnabled = !processing.noiseEnabled }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; onActivated: audio.monitoring = !audio.monitoring }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: win.pickPreset(0) }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; onActivated: win.pickPreset(1) }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; onActivated: win.pickPreset(2) }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; onActivated: win.pickPreset(3) }

    Rectangle {
        anchors.fill: parent
        color: Style.window
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Flickable {
            id: flick
            anchors.fill: parent
            contentHeight: page.implicitHeight + 56
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            // A thin overlay bar like macOS: only while scrolling or under the
            // pointer, and never wider than 6 px.
            ScrollBar.vertical: ScrollBar {
                id: vbar
                policy: ScrollBar.AsNeeded
                padding: 3
                rightPadding: 3
                implicitWidth: 12
                background: Item {}
                contentItem: Rectangle {
                    implicitWidth: vbar.hovered || vbar.pressed ? 6 : 4
                    radius: width / 2
                    color: Qt.rgba(1, 1, 1, vbar.pressed ? 0.5 : vbar.hovered ? 0.38 : 0.24)
                    opacity: vbar.active || vbar.hovered ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 400 } }
                    Behavior on implicitWidth { NumberAnimation { duration: 120 } }
                }
            }

            ColumnLayout {
                id: page
                x: 24
                y: 30
                width: flick.width - 48
                spacing: 22

                // ---- header: name and connection, as RiasPods ---------------
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    GlassText {
                        Layout.fillWidth: true
                        text: "ROG Delta S Wireless"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        font.letterSpacing: -0.5
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        spacing: 7
                        Rectangle {
                            implicitWidth: 8
                            implicitHeight: 8
                            radius: 4
                            color: win.starting ? Style.tertiary
                                 : !win.present || battery.state === Battery.Unresponsive ? Style.red
                                 : battery.state === Battery.HeadsetOff ? Style.yellow
                                 : battery.state === Battery.Known ? Style.green : Style.tertiary
                        }
                        GlassText {
                            Layout.fillWidth: true
                            text: win.starting ? qsTr("Checking…")
                                : !win.present ? qsTr("Receiver not plugged in")
                                : battery.state === Battery.Unresponsive ? qsTr("Receiver not responding")
                                : battery.state === Battery.HeadsetOff ? qsTr("Headset is off")
                                : battery.state === Battery.Known ? qsTr("Connected · 2.4 GHz")
                                : battery.state === Battery.NoPermission ? qsTr("Connection unknown")
                                : qsTr("Checking…")
                            color: Style.secondary
                            font.pixelSize: 14
                            elide: Text.ElideRight
                        }
                    }
                }

                // ---- battery --------------------------------------------------
                Card {
                    title: qsTr("Battery")
                    footer: qsTr("This headset does not report charging, and its level is not updated while it charges; the light on the headset shows it.")

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 16
                        Layout.topMargin: 12
                        Layout.bottomMargin: 12
                        spacing: 16
                        BatteryRing {
                            level: battery.state === Battery.Known ? battery.level : -1
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            GlassText {
                                text: battery.state === Battery.Known ? win.percentOf(battery.level) : "—"
                                font.pixelSize: 22
                                font.weight: Font.Medium
                                font.features: { "tnum": 1 }
                            }
                            GlassText {
                                Layout.fillWidth: true
                                text: win.starting ? qsTr("Reading…")
                                    : !win.present ? qsTr("Receiver not plugged in")
                                    : battery.state === Battery.Known ? qsTr("Battery level")
                                    : battery.state === Battery.HeadsetOff ? qsTr("Headset is off")
                                    : battery.state === Battery.NoPermission ? qsTr("No access to the receiver")
                                    : battery.state === Battery.Unresponsive ? qsTr("Receiver not responding")
                                    : qsTr("Reading…")
                                color: Style.secondary
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                        }
                        GlassText {
                            visible: win.sinkReady && audio.format !== ""
                            Layout.alignment: Qt.AlignTop
                            text: audio.format
                            color: Style.tertiary
                            font.pixelSize: 12
                            font.features: { "tnum": 1 }
                        }
                    }
                    Separator {}
                    SettingRow {
                        title: qsTr("Notifications")
                        subtitle: qsTr("Low battery (20, 10, 5%), connected, disconnected")
                        Toggle {
                            checked: alerts.notifications
                            onToggled: alerts.notifications = !alerts.notifications
                        }
                    }
                }

                // ---- things that need the user ------------------------------
                Notice {
                    visible: audio.error !== ""
                    tone: Style.red
                    text: audio.error
                }
                Notice {
                    visible: audio.error === "" && !win.starting && !win.present
                    icon: "\u{F02CB}"
                    tone: Style.secondary
                    text: qsTr("Plug in the ROG Delta S Wireless receiver. Settings below are kept and apply as soon as it is back.")
                }
                Notice {
                    visible: processing.needsRestart || processing.restarting
                    icon: "\u{F0450}"
                    busy: processing.restarting
                    text: processing.restarting ? qsTr("Restarting the sound service…")
                        : qsTr("The EQ and microphone filters moved to their own service. Restart the sound service once to finish; sound drops for a second, and apps such as Spotify may need to be reopened.")
                    action: qsTr("Restart")
                    onTriggered: processing.restartAudio()
                }
                Notice {
                    visible: win.present && battery.state === Battery.Unresponsive
                    tone: Style.red
                    text: qsTr("The receiver stopped responding (its firmware is stuck). Unplug it, wait a few seconds and plug it back in; the app picks it up again by itself.")
                }
                Notice {
                    visible: win.present && battery.state === Battery.NoPermission
                    icon: "\u{F0079}"
                    text: qsTr("The battery can't be read: the receiver is only accessible to root. Reinstall the riasdelta package (it adds a udev rule), then unplug and replug the receiver.")
                }

                // ---- output ---------------------------------------------------
                Card {
                    title: qsTr("Sound")

                    LevelSlider {
                        enabled: win.sinkReady
                        label: qsTr("Volume")
                        valueText: audio.outputMuted ? qsTr("Muted") : win.percent(shown)
                        value: audio.outputVolume
                        from: 0; to: 1; stepSize: 0.01; wheelStep: 0.05
                        onMoved: v => audio.setOutputVolume(v)
                    }
                    Separator {}
                    SettingRow {
                        enabled: win.sinkReady
                        title: qsTr("Mute sound")
                        Toggle {
                            checked: audio.outputMuted
                            onToggled: audio.toggleOutputMute()
                        }
                    }
                    Separator {}
                    SettingRow {
                        enabled: win.sinkReady
                        title: qsTr("Default device")
                        subtitle: audio.isDefault ? qsTr("Sound and microphone go through this headset")
                                                  : qsTr("Another device is the default")
                        subtitleColor: audio.isDefault ? Style.secondary : Style.yellow
                        Rectangle {
                            visible: !audio.isDefault
                            implicitWidth: makeDefault.implicitWidth + 24
                            implicitHeight: 30
                            radius: height / 2
                            color: Qt.rgba(1, 1, 1, 0.9)
                            GlassText {
                                id: makeDefault
                                anchors.centerIn: parent
                                text: qsTr("Make default")
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: "#111"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: audio.makeDefault()
                            }
                        }
                    }
                    Separator {}
                    SettingRow {
                        title: qsTr("Computer while headset is off")
                        subtitle: qsTr("Sound and microphone move to the computer when the headset turns off, and come back when it is on")
                        Toggle {
                            checked: alerts.speakerFallback
                            onToggled: alerts.speakerFallback = !alerts.speakerFallback
                        }
                    }
                }

                // ---- EQ ---------------------------------------------------------
                Card {
                    title: qsTr("Equalizer")
                    footer: !processing.eqEnabled ? qsTr("EQ is off: the headset plays unprocessed.")
                          : (processing.preset === "flat"
                             ? qsTr("The headset's own sound, with your bass and treble.")
                             : processing.preset === "balanced"
                             ? qsTr("A gentle Harman-style correction: fuller bass, clearer voices, nothing turned down.")
                             : qsTr("The full Harman correction from AutoEq, measured on the ROG Delta S Core (same driver). Pick the pads you use."))
                            + (!processing.eqEnabled ? ""
                               : processing.limiterAvailable
                                 ? " " + (processing.preamp < 0 ? qsTr("Headroom %1, and a limiter catches the loudest peaks").arg(win.decibels(processing.preamp))
                                                                : qsTr("A limiter catches the loudest peaks")) + "."
                                 : (processing.preamp < 0 ? " " + qsTr("Headroom %1 so loud tracks never clip").arg(win.decibels(processing.preamp)) + "." : "")
                                   + " " + qsTr("Install swh-plugins for a louder EQ."))

                    SettingRow {
                        title: qsTr("Use EQ")
                        Toggle {
                            checked: processing.eqEnabled
                            onToggled: processing.eqEnabled = !processing.eqEnabled
                        }
                    }
                    Separator {}
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: 14
                        spacing: 14
                        enabled: processing.eqEnabled
                        opacity: enabled ? 1 : 0.45
                        Segments {
                            options: processing.presets.map(p => ({ id: p.id, name: qsTranslate("Processing", p.name) }))
                            current: processing.preset
                            onPicked: id => processing.preset = id
                        }
                        EqCurve {
                            Layout.fillWidth: true
                            points: processing.curve
                        }
                    }
                    Separator {}
                    LevelSlider {
                        enabled: processing.eqEnabled
                        label: qsTr("Bass")
                        valueText: win.decibels(shown)
                        bipolar: true
                        from: -6; to: 6; stepSize: 0.5; wheelStep: 0.5
                        value: processing.bass
                        onMoved: v => processing.bass = v
                    }
                    Separator {}
                    LevelSlider {
                        enabled: processing.eqEnabled
                        label: qsTr("Treble")
                        valueText: win.decibels(shown)
                        bipolar: true
                        from: -6; to: 6; stepSize: 0.5; wheelStep: 0.5
                        value: processing.treble
                        onMoved: v => processing.treble = v
                    }
                }

                // ---- microphone -------------------------------------------------
                Card {
                    title: qsTr("Microphone")
                    footer: processing.noiseAvailable && processing.noiseEnabled
                            ? qsTr("Higher closes the microphone between words more firmly. Lower it if quiet words get cut.")
                            : ""

                    LevelSlider {
                        enabled: win.sinkReady
                        label: qsTr("Level")
                        valueText: audio.inputMuted ? qsTr("Muted") : win.percent(shown)
                        value: audio.inputVolume
                        from: 0; to: 1; stepSize: 0.01; wheelStep: 0.05
                        onMoved: v => audio.setInputVolume(v)
                    }
                    ColumnLayout {
                        enabled: win.sinkReady
                        opacity: enabled ? 1 : 0.45
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 16
                        Layout.bottomMargin: 14
                        spacing: 6
                        LevelMeter {
                            Layout.fillWidth: true
                            level: audio.inputMuted ? 0 : audio.level
                        }
                        GlassText {
                            text: audio.inputMuted ? qsTr("Microphone is muted")
                                                   : qsTr("Speak to test: this is what others hear")
                            font.pixelSize: 12
                            color: audio.inputMuted ? Style.red : Style.tertiary
                        }
                    }
                    Separator {}
                    SettingRow {
                        enabled: win.sinkReady
                        title: qsTr("Mute microphone")
                        Toggle {
                            checked: audio.inputMuted
                            onToggled: audio.toggleInputMute()
                        }
                    }
                    Separator {}
                    SettingRow {
                        title: qsTr("Noise suppression")
                        subtitle: processing.noiseAvailable
                                  ? qsTr("Removes keyboard, fan and room noise (RNNoise)")
                                  : qsTr("Install noise-suppression-for-voice to enable")
                        subtitleColor: processing.noiseAvailable ? Style.secondary : Style.yellow
                        Toggle {
                            enabled: processing.noiseAvailable
                            checked: processing.noiseAvailable && processing.noiseEnabled
                            onToggled: processing.noiseEnabled = !processing.noiseEnabled
                        }
                    }
                    Separator { visible: processing.noiseAvailable && processing.noiseEnabled }
                    LevelSlider {
                        id: gate
                        visible: processing.noiseAvailable && processing.noiseEnabled
                        label: qsTr("Voice gate")
                        valueText: shown < 1 ? qsTr("Off") : win.percent(shown / 100)
                        from: 0; to: 95; stepSize: 5; wheelStep: 5
                        value: processing.noiseStrength
                        onMoved: v => processing.noiseStrength = v
                    }
                    Separator {}
                    LevelSlider {
                        label: qsTr("Boost")
                        valueText: win.decibels(shown)
                        from: 0; to: 12; stepSize: 1; wheelStep: 1
                        value: processing.micBoost
                        onMoved: v => processing.micBoost = v
                    }
                    Separator {}
                    SettingRow {
                        enabled: win.sinkReady
                        title: qsTr("Hear yourself")
                        subtitle: qsTr("Plays the microphone in the headset while this is on")
                        Toggle {
                            checked: audio.monitoring
                            onToggled: audio.monitoring = !audio.monitoring
                        }
                    }
                }

                // ---- the app itself ---------------------------------------------
                Card {
                    title: qsTr("App")
                    footer: qsTr("Closing the window keeps RiasDelta running in the background for battery alerts.")

                    SettingRow {
                        title: qsTr("Start at login")
                        subtitle: qsTr("Runs in the background from login, for battery alerts")
                        Toggle {
                            checked: session.startAtLogin
                            onToggled: session.startAtLogin = !session.startAtLogin
                        }
                    }
                    Separator {}
                    SettingRow {
                        title: qsTr("Quit RiasDelta")
                        subtitle: qsTr("No alerts until it is opened again")
                        Rectangle {
                            implicitWidth: quitLabel.implicitWidth + 24
                            implicitHeight: 30
                            radius: height / 2
                            color: Qt.rgba(1, 1, 1, 0.12)
                            border.color: Qt.rgba(1, 1, 1, 0.18)
                            GlassText {
                                id: quitLabel
                                anchors.centerIn: parent
                                text: qsTr("Quit")
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: Style.red
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: session.quit()
                            }
                        }
                    }
                }

                GlassText {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Press ? for keyboard shortcuts")
                    font.pixelSize: 12
                    color: Style.tertiary
                }
            }
        }

        // ---- shortcuts overlay -------------------------------------------------
        Rectangle {
            anchors.fill: parent
            visible: win.helpVisible
            color: Qt.rgba(0, 0, 0, 0.6)
            MouseArea { anchors.fill: parent; onClicked: win.helpVisible = false }

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 340)
                implicitHeight: help.implicitHeight + 40
                radius: Style.panelRadius
                color: "#1c1c22"
                border.color: Style.panelRim

                ColumnLayout {
                    id: help
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10
                    GlassText {
                        text: qsTr("Keyboard shortcuts")
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                        font.letterSpacing: -0.3
                    }
                    Repeater {
                        model: [
                            ["Ctrl+Space", qsTr("Mute sound")],
                            ["↑ ↓", qsTr("Volume")],
                            ["Ctrl+M", qsTr("Mute microphone")],
                            ["E", qsTr("EQ on or off")],
                            ["1 2 3 4", qsTr("EQ presets")],
                            ["N", qsTr("Noise suppression on or off")],
                            ["L", qsTr("Hear yourself")],
                            ["?", qsTr("This help")],
                            ["Q", qsTr("Close window")],
                        ]
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Rectangle {
                                implicitWidth: Math.max(44, key.implicitWidth + 14)
                                implicitHeight: 24
                                radius: 8
                                color: Style.fill
                                GlassText {
                                    id: key
                                    anchors.centerIn: parent
                                    text: modelData[0]
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }
                            GlassText {
                                Layout.fillWidth: true
                                Layout.leftMargin: 8
                                text: modelData[1]
                                font.pixelSize: 14
                                color: Style.secondary
                            }
                        }
                    }
                }
            }
        }
    }
}
