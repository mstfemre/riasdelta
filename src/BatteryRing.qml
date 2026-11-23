import QtQuick
import QtQuick.Shapes

// RiasPods' battery ring: green, red at 20 % and under unless charging, with a
// bolt inside while charging. `level` < 0 means unknown and draws only the track.
Item {
    id: root
    property int level: -1
    property bool charging: false

    implicitWidth: 52
    implicitHeight: 52

    readonly property color tone: level < 0 ? Style.tertiary
                                : level <= 20 && !charging ? Style.red : Style.green
    readonly property real sweep: level < 0 ? 0 : 360 * Math.max(0.02, level / 100)

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: Qt.rgba(root.tone.r, root.tone.g, root.tone.b, 0.22)
            strokeWidth: 4
            PathAngleArc { centerX: root.width / 2; centerY: root.height / 2; radiusX: root.width / 2 - 3; radiusY: root.height / 2 - 3; startAngle: -90; sweepAngle: 360 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: root.tone
            strokeWidth: 4
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: root.width / 2; centerY: root.height / 2
                radiusX: root.width / 2 - 3; radiusY: root.height / 2 - 3
                startAngle: -90
                sweepAngle: root.sweep
                Behavior on sweepAngle { NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
            }
        }
    }

    Shape {
        visible: root.charging
        anchors.centerIn: parent
        width: 16; height: 22
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: root.tone
            strokeColor: "transparent"
            startX: 10; startY: 0
            PathLine { x: 1; y: 12.5 }
            PathLine { x: 7.2; y: 12.5 }
            PathLine { x: 5.5; y: 22 }
            PathLine { x: 15; y: 8.5 }
            PathLine { x: 8.8; y: 8.5 }
            PathLine { x: 10; y: 0 }
        }
    }
}
