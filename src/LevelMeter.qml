import QtQuick

// Live microphone level: green for speech, yellow when loud, red near clipping
// (level 0..1 maps -60..0 dBFS).
Item {
    id: meter
    property real level: 0
    implicitHeight: 6

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Qt.rgba(1, 1, 1, 0.12)
        clip: true

        Rectangle {
            height: parent.height
            width: parent.width * meter.level
            radius: height / 2
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Style.green }
                GradientStop { position: 0.75; color: Style.green }
                GradientStop { position: 0.88; color: Style.yellow }
                GradientStop { position: 1.0; color: Style.red }
            }
        }
    }
}
