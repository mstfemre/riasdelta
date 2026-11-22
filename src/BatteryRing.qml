import QtQuick
import QtQuick.Shapes

// The headset's charge as a ring, green when healthy, yellow under 30 %,
// red under 15 %, with a bolt while charging. `level` < 0 means unknown.
Item {
    id: ring
    property int level: -1
    property bool charging: false
    property string placeholder: "—"

    implicitWidth: 64
    implicitHeight: 64

    readonly property color tone: level < 0 ? Style.tertiary
                                : charging ? Style.green
                                : level < 15 ? Style.red
                                : level < 30 ? Style.yellow : Style.green

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Style.fill
            strokeWidth: 5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc { centerX: ring.width / 2; centerY: ring.height / 2; radiusX: ring.width / 2 - 4; radiusY: radiusX; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: ring.tone
            strokeWidth: 5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: ring.width / 2; centerY: ring.height / 2
                radiusX: ring.width / 2 - 4; radiusY: radiusX
                startAngle: -90
                sweepAngle: ring.level < 0 ? 0 : Math.max(2, 3.6 * ring.level)
                Behavior on sweepAngle { NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
            }
        }
    }

    Column {
        anchors.centerIn: parent
        spacing: -2
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: ring.charging
            text: "\u{F140B}"
            font.family: Style.icons
            font.pixelSize: 11
            color: Style.green
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: ring.level < 0 ? ring.placeholder : Number(ring.level).toLocaleString(Qt.locale(), 'f', 0) + "%"
            font.family: Style.display
            font.pixelSize: ring.level < 0 ? 16 : 14
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
            color: Style.label
        }
    }
}
