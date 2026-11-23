import QtQuick
import QtQuick.Shapes

// RiasPods' battery ring: green, red at 20 % and under. `level` < 0 means
// unknown and draws only the track. (No charging bolt: the headset doesn't say.)
Item {
    id: root
    property int level: -1

    implicitWidth: 52
    implicitHeight: 52

    readonly property color tone: level < 0 ? Style.tertiary
                                : level <= 20 ? Style.red : Style.green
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

}
