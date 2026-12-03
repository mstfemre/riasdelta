import QtQuick
import QtQuick.Layouts

// A labelled slider row of a panel, as RiasPods lays one out: the title at
// 15 px, the value on the right in the secondary color, a 6 px track with a
// white knob. Bipolar sliders (bass, treble) fill from their middle.
// While the hand is on it the slider shows its own value, so updates coming
// back from PipeWire can't make it jump under the pointer.
ColumnLayout {
    id: root
    property string label
    property string valueText
    property real from: 0
    property real to: 1
    property real stepSize: 0
    property real value: 0
    property bool bipolar: false
    property real wheelStep: (to - from) / 20
    readonly property bool pressed: area.pressed
    // The page scrolls under the wheel; a slider takes it only right after
    // it was used (clicked or dragged) or with Ctrl held, so scrolling past a
    // slider no longer changes the volume or the EQ.
    property double armedUntil: 0
    property real wheelAccum: 0
    property real wheelTarget: 0
    property double wheelAt: 0
    readonly property real shown: pressed ? dragValue : value
    property real dragValue: 0
    signal moved(real value)

    Layout.fillWidth: true
    Layout.leftMargin: 18
    Layout.rightMargin: 16
    Layout.topMargin: 12
    Layout.bottomMargin: 10
    spacing: 6
    opacity: enabled ? 1 : 0.45

    function snap(v) {
        v = Math.max(from, Math.min(to, v))
        return stepSize > 0 ? Math.round((v - from) / stepSize) * stepSize + from : v
    }
    function ratio(v) { return (v - from) / (to - from) }

    RowLayout {
        Layout.fillWidth: true
        visible: root.label !== ""
        GlassText {
            Layout.fillWidth: true
            text: root.label
            font.pixelSize: 15
            elide: Text.ElideRight
        }
        GlassText {
            text: root.valueText
            font.pixelSize: 14
            font.features: { "tnum": 1 }
            color: Style.secondary
        }
    }

    Item {
        Layout.fillWidth: true
        implicitHeight: 26

        Rectangle {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 6
            radius: 3
            color: Qt.rgba(1, 1, 1, 0.18)

            Rectangle {
                readonly property real zero: root.bipolar ? root.ratio(0) : 0
                readonly property real at: root.ratio(root.shown)
                x: Math.min(zero, at) * track.width
                width: Math.abs(at - zero) * track.width
                height: parent.height
                radius: 3
                color: Qt.rgba(1, 1, 1, 0.9)
            }
            Rectangle {
                visible: root.bipolar
                x: root.ratio(0) * track.width - 1
                y: -3
                width: 2
                height: 12
                radius: 1
                color: Style.tertiary
            }
        }
        Rectangle {
            width: 22
            height: 22
            radius: 11
            anchors.verticalCenter: parent.verticalCenter
            x: root.ratio(root.shown) * (parent.width - width)
            color: "white"
            border.color: Qt.rgba(0, 0, 0, 0.12)
            scale: area.pressed ? 1.15 : 1
            Behavior on scale { NumberAnimation { duration: 140 } }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            anchors.topMargin: -6
            anchors.bottomMargin: -6
            preventStealing: true
            cursorShape: Qt.PointingHandCursor
            function update(mx) {
                root.dragValue = root.snap(root.from + Math.max(0, Math.min(1, (mx - 11) / (width - 22))) * (root.to - root.from))
                root.moved(root.dragValue)
            }
            onPressed: mouse => { root.armedUntil = Date.now() + 4000; update(mouse.x) }
            onReleased: root.armedUntil = Date.now() + 4000
            onPositionChanged: mouse => { if (pressed) update(mouse.x) }
            onDoubleClicked: if (root.bipolar) root.moved(0)
            onWheel: wheel => {
                const now = Date.now()
                if (wheel.angleDelta.y === 0 || (now > root.armedUntil && !(wheel.modifiers & Qt.ControlModifier))) {
                    wheel.accepted = false
                    return
                }
                root.armedUntil = now + 4000
                // Touchpads send many small deltas: one step per notch (120).
                root.wheelAccum += wheel.angleDelta.y
                const notches = Math.trunc(root.wheelAccum / 120)
                if (notches === 0)
                    return
                root.wheelAccum -= notches * 120
                // Fast turns build on the last value sent, not on the one
                // PipeWire has not confirmed yet.
                const base = now - root.wheelAt < 500 ? root.wheelTarget : root.value
                let next = base + notches * root.wheelStep
                // Above the slider's end (volume set over 100% elsewhere):
                // going up does nothing, and never pulls it down to 100%.
                if (notches > 0 && base >= root.to)
                    return
                next = root.snap(next)
                root.wheelTarget = next
                root.wheelAt = now
                root.moved(next)
            }
        }
    }
}
