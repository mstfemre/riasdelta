import QtQuick
import QtQuick.Layouts

// A labelled slider. Bipolar sliders (bass, treble) fill from their middle.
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
    readonly property real shown: pressed ? dragValue : value
    property real dragValue: 0
    signal moved(real value)

    Layout.fillWidth: true
    spacing: 8

    function snap(v) {
        v = Math.max(from, Math.min(to, v))
        return stepSize > 0 ? Math.round((v - from) / stepSize) * stepSize + from : v
    }
    function ratio(v) { return (v - from) / (to - from) }

    RowLayout {
        Layout.fillWidth: true
        visible: root.label !== ""
        Text {
            Layout.fillWidth: true
            text: root.label
            font.family: Style.family
            font.pixelSize: 13
            color: Style.secondary
            elide: Text.ElideRight
        }
        Text {
            text: root.valueText
            font.family: Style.family
            font.pixelSize: 13
            font.features: { "tnum": 1 }
            color: Style.label
        }
    }

    Item {
        Layout.fillWidth: true
        implicitHeight: 22

        Rectangle {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 6
            radius: 3
            color: Style.fill

            Rectangle {
                readonly property real zero: root.bipolar ? root.ratio(0) : 0
                readonly property real at: root.ratio(root.shown)
                x: Math.min(zero, at) * track.width
                width: Math.abs(at - zero) * track.width
                height: parent.height
                radius: 3
                color: theme.accent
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
            width: 18
            height: 18
            radius: 9
            anchors.verticalCenter: parent.verticalCenter
            x: root.ratio(root.shown) * (parent.width - width)
            color: "white"
            border.color: Qt.rgba(0, 0, 0, 0.25)
            scale: area.pressed ? 1.12 : 1
            Behavior on scale { NumberAnimation { duration: 100 } }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            anchors.topMargin: -6
            anchors.bottomMargin: -6
            preventStealing: true
            cursorShape: Qt.PointingHandCursor
            function update(mx) {
                root.dragValue = root.snap(root.from + Math.max(0, Math.min(1, (mx - 9) / (width - 18))) * (root.to - root.from))
                root.moved(root.dragValue)
            }
            onPressed: mouse => update(mouse.x)
            onPositionChanged: mouse => { if (pressed) update(mouse.x) }
            onDoubleClicked: if (root.bipolar) root.moved(0)
            onWheel: wheel => {
                const step = wheel.angleDelta.y > 0 ? root.wheelStep : -root.wheelStep
                root.moved(root.snap(root.value + step))
            }
        }
    }
}
