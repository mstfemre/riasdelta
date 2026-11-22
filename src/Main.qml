import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import RiasDelta

ApplicationWindow {
    id: win
    width: 420
    height: 880
    minimumWidth: 380
    minimumHeight: 560
    visible: true
    title: "RiasDelta"
    color: "transparent"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    readonly property bool present: audio.present

    function percent(v) { return Number(Math.round(v * 100)).toLocaleString(Qt.locale(), 'f', 0) + "%" }
    function decibels(v) {
        const sign = v > 0 ? "+" : v < 0 ? "−" : ""
        return qsTr("%1 dB").arg(sign + Number(Math.abs(v)).toLocaleString(Qt.locale(), 'f', Math.abs(v) % 1 ? 1 : 0))
    }

    // Coming back to the window is when things may have changed behind our
    // back: the receiver replugged, a package installed, PipeWire restarted.
    onActiveChanged: if (active) { audio.refresh(); battery.rescan(); processing.sync() }

    // The meter records from the microphone only while someone can see it.
    Binding { target: audio; property: "metering"; value: win.active && win.visible && win.present }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: win.helpVisible; onActivated: win.helpVisible = false }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; onActivated: audio.toggleOutputMute() }
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; onActivated: audio.toggleInputMute() }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; onActivated: audio.setOutputVolume(Math.min(1, audio.outputVolume + 0.05)) }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; onActivated: audio.setOutputVolume(Math.max(0, audio.outputVolume - 0.05)) }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; onActivated: processing.eqEnabled = !processing.eqEnabled }
    Shortcut { sequence: "N"; context: Qt.ApplicationShortcut; enabled: processing.noiseAvailable; onActivated: processing.noiseEnabled = !processing.noiseEnabled }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; onActivated: audio.monitoring = !audio.monitoring }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: processing.preset = processing.presets[0].id }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; onActivated: processing.preset = processing.presets[1].id }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; onActivated: processing.preset = processing.presets[2].id }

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
            contentHeight: page.implicitHeight + 32
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
                id: page
                x: 16
                y: 16
                width: flick.width - 32
                spacing: 12

                // ---- header: the headset and its battery -------------------
                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 4
                    spacing: 14

                    Rectangle {
                        implicitWidth: 56
                        implicitHeight: 56
                        radius: Math.min(16, theme.radius)
                        color: Style.fill
                        Text {
                            anchors.centerIn: parent
                            text: "\u{F02CB}"
                            font.family: Style.icons
                            font.pixelSize: 30
                            color: win.present ? theme.accent : Style.tertiary
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Text {
                            Layout.fillWidth: true
                            text: "ROG Delta S Wireless"
                            font.family: Style.display
                            font.pixelSize: 19
                            font.weight: Font.Bold
                            color: Style.label
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            spacing: 6
                            Rectangle {
                                implicitWidth: 7
                                implicitHeight: 7
                                radius: 3.5
                                color: !win.present ? Style.tertiary
                                     : battery.state === Battery.HeadsetOff ? Style.yellow : Style.green
                            }
                            Text {
                                Layout.fillWidth: true
                                text: !win.present ? qsTr("Receiver not plugged in")
                                    : battery.state === Battery.HeadsetOff ? qsTr("Headset is off")
                                    : qsTr("Connected · 2.4 GHz")
                                font.family: Style.family
                                font.pixelSize: 13
                                color: Style.secondary
                                elide: Text.ElideRight
                            }
                        }
                        Text {
                            visible: win.present && audio.format !== ""
                            text: audio.format
                            font.family: Style.family
                            font.pixelSize: 12
                            color: Style.tertiary
                        }
                    }
                    BatteryRing {
                        level: battery.state === Battery.Known ? battery.level : -1
                        charging: battery.charging
                        placeholder: battery.state === Battery.Waiting ? "…" : "—"
                    }
                }

                // ---- things that need the user ------------------------------
                Notice {
                    visible: audio.error !== ""
                    tone: Style.red
                    text: audio.error
                }
                Notice {
                    visible: audio.error === "" && !win.present
                    icon: "\u{F02CB}"
                    tone: Style.tertiary
                    text: qsTr("Plug in the ROG Delta S Wireless receiver. Settings below are kept and apply as soon as it is back.")
                }
                Notice {
                    visible: processing.needsRestart || processing.restarting
                    icon: "\u{F0450}"
                    busy: processing.restarting
                    text: processing.restarting ? qsTr("Restarting the sound service…")
                        : qsTr("The EQ and microphone filters were updated. Restart the sound service once to load them; sound drops for a second.")
                    action: qsTr("Restart")
                    onTriggered: processing.restartAudio()
                }
                Notice {
                    visible: win.present && battery.state === Battery.NoPermission
                    icon: "\u{F0079}"
                    text: qsTr("The battery can't be read: the receiver is only accessible to root. Reinstall the riasdelta package (it adds a udev rule), then unplug and replug the receiver.")
                }

                // ---- output ---------------------------------------------------
                Card {
                    icon: audio.outputMuted ? "\u{F0581}" : "\u{F057E}"
                    title: qsTr("Sound")
                    dimmed: !win.present
                    trailing: IconButton {
                        icon: audio.outputMuted ? "\u{F0581}" : "\u{F057E}"
                        active: audio.outputMuted
                        onClicked: audio.toggleOutputMute()
                    }

                    LevelSlider {
                        label: qsTr("Volume")
                        valueText: audio.outputMuted ? qsTr("Muted") : win.percent(shown)
                        value: audio.outputVolume
                        from: 0; to: 1; stepSize: 0.01; wheelStep: 0.05
                        onMoved: v => audio.setOutputVolume(v)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: audio.isDefault ? qsTr("Default sound and microphone device")
                                                  : qsTr("Another device is the default")
                            font.family: Style.family
                            font.pixelSize: 12
                            color: audio.isDefault ? Style.secondary : Style.yellow
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: !audio.isDefault
                            implicitWidth: makeDefault.implicitWidth + 20
                            implicitHeight: 26
                            radius: Math.min(8, theme.radius)
                            color: theme.accent
                            Text {
                                id: makeDefault
                                anchors.centerIn: parent
                                text: qsTr("Make default")
                                font.family: Style.family
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: theme.accentForeground
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: audio.makeDefault()
                            }
                        }
                    }
                }

                // ---- EQ ---------------------------------------------------------
                Card {
                    icon: "\u{F066A}"
                    title: qsTr("Equalizer")
                    trailing: Toggle {
                        checked: processing.eqEnabled
                        onToggled: processing.eqEnabled = !processing.eqEnabled
                    }

                    Segments {
                        options: processing.presets
                        current: processing.preset
                        enabled: processing.eqEnabled
                        opacity: enabled ? 1 : 0.45
                        onPicked: id => processing.preset = id
                    }
                    EqCurve {
                        Layout.fillWidth: true
                        points: processing.curve
                        opacity: processing.eqEnabled ? 1 : 0.4
                    }
                    Text {
                        Layout.fillWidth: true
                        text: processing.eqEnabled
                              ? (processing.preset === "flat"
                                 ? qsTr("The headset's own sound, with your bass and treble.")
                                 : qsTr("Corrected to the Harman target from measurements of this headset (AutoEq). Pick the pads you use."))
                              : qsTr("EQ is off: the headset plays unprocessed.")
                        wrapMode: Text.WordWrap
                        font.family: Style.family
                        font.pixelSize: 12
                        color: Style.tertiary
                    }
                    LevelSlider {
                        enabled: processing.eqEnabled
                        opacity: enabled ? 1 : 0.45
                        label: qsTr("Bass")
                        valueText: win.decibels(shown)
                        bipolar: true
                        from: -6; to: 6; stepSize: 0.5; wheelStep: 0.5
                        value: processing.bass
                        onMoved: v => processing.bass = v
                    }
                    LevelSlider {
                        enabled: processing.eqEnabled
                        opacity: enabled ? 1 : 0.45
                        label: qsTr("Treble")
                        valueText: win.decibels(shown)
                        bipolar: true
                        from: -6; to: 6; stepSize: 0.5; wheelStep: 0.5
                        value: processing.treble
                        onMoved: v => processing.treble = v
                    }
                    Text {
                        visible: processing.eqEnabled && processing.preamp < 0
                        text: qsTr("Headroom %1 so loud tracks never clip").arg(win.decibels(processing.preamp))
                        font.family: Style.family
                        font.pixelSize: 11
                        color: Style.tertiary
                    }
                }

                // ---- microphone -------------------------------------------------
                Card {
                    icon: audio.inputMuted ? "\u{F036D}" : "\u{F036C}"
                    title: qsTr("Microphone")
                    dimmed: !win.present
                    trailing: IconButton {
                        icon: audio.inputMuted ? "\u{F036D}" : "\u{F036C}"
                        active: audio.inputMuted
                        onClicked: audio.toggleInputMute()
                    }

                    LevelSlider {
                        label: qsTr("Level")
                        valueText: audio.inputMuted ? qsTr("Muted") : win.percent(shown)
                        value: audio.inputVolume
                        from: 0; to: 1; stepSize: 0.01; wheelStep: 0.05
                        onMoved: v => audio.setInputVolume(v)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        LevelMeter {
                            Layout.fillWidth: true
                            level: audio.inputMuted ? 0 : audio.level
                        }
                        Text {
                            text: audio.inputMuted ? qsTr("Microphone is muted")
                                                   : qsTr("Speak to test: this is what others hear")
                            font.family: Style.family
                            font.pixelSize: 11
                            color: audio.inputMuted ? Style.red : Style.tertiary
                        }
                    }

                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Style.cardBorder }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("Noise suppression")
                                font.family: Style.family
                                font.pixelSize: 14
                                color: Style.label
                            }
                            Text {
                                Layout.fillWidth: true
                                text: processing.noiseAvailable
                                      ? qsTr("Removes keyboard, fan and room noise (RNNoise)")
                                      : qsTr("Install noise-suppression-for-voice to enable")
                                wrapMode: Text.WordWrap
                                font.family: Style.family
                                font.pixelSize: 12
                                color: processing.noiseAvailable ? Style.tertiary : Style.yellow
                            }
                        }
                        Toggle {
                            enabled: processing.noiseAvailable
                            checked: processing.noiseAvailable && processing.noiseEnabled
                            onToggled: processing.noiseEnabled = !processing.noiseEnabled
                        }
                    }
                    LevelSlider {
                        visible: processing.noiseAvailable && processing.noiseEnabled
                        label: qsTr("Voice gate")
                        valueText: shown < 1 ? qsTr("Off") : win.percent(shown / 100)
                        from: 0; to: 95; stepSize: 5; wheelStep: 5
                        value: processing.noiseStrength
                        onMoved: v => processing.noiseStrength = v
                    }
                    Text {
                        visible: processing.noiseAvailable && processing.noiseEnabled
                        Layout.fillWidth: true
                        text: qsTr("Higher closes the microphone between words more firmly. Lower it if quiet words get cut.")
                        wrapMode: Text.WordWrap
                        font.family: Style.family
                        font.pixelSize: 11
                        color: Style.tertiary
                    }
                    LevelSlider {
                        label: qsTr("Boost")
                        valueText: win.decibels(shown)
                        from: 0; to: 12; stepSize: 1; wheelStep: 1
                        value: processing.micBoost
                        onMoved: v => processing.micBoost = v
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("Hear yourself")
                                font.family: Style.family
                                font.pixelSize: 14
                                color: Style.label
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Plays the microphone in the headset while this is on")
                                wrapMode: Text.WordWrap
                                font.family: Style.family
                                font.pixelSize: 12
                                color: Style.tertiary
                            }
                        }
                        Toggle {
                            checked: audio.monitoring
                            onToggled: audio.monitoring = !audio.monitoring
                        }
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 2
                    text: qsTr("Press ? for keyboard shortcuts")
                    font.family: Style.family
                    font.pixelSize: 11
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
                radius: Math.min(16, theme.radius)
                color: "#18181b"
                border.color: Style.cardBorder

                ColumnLayout {
                    id: help
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10
                    Text {
                        text: qsTr("Keyboard shortcuts")
                        font.family: Style.display
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: Style.label
                    }
                    Repeater {
                        model: [
                            ["Space", qsTr("Mute sound")],
                            ["↑ ↓", qsTr("Volume")],
                            ["M", qsTr("Mute microphone")],
                            ["E", qsTr("EQ on or off")],
                            ["1 2 3", qsTr("EQ presets")],
                            ["N", qsTr("Noise suppression on or off")],
                            ["L", qsTr("Hear yourself")],
                            ["?", qsTr("This help")],
                            ["Q", qsTr("Quit")],
                        ]
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Rectangle {
                                implicitWidth: Math.max(44, key.implicitWidth + 14)
                                implicitHeight: 24
                                radius: Math.min(6, theme.radius)
                                color: Style.fill
                                Text {
                                    id: key
                                    anchors.centerIn: parent
                                    text: modelData[0]
                                    font.family: Style.family
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: Style.label
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                Layout.leftMargin: 8
                                text: modelData[1]
                                font.family: Style.family
                                font.pixelSize: 13
                                color: Style.secondary
                            }
                        }
                    }
                }
            }
        }
    }
}
