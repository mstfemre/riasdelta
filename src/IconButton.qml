import QtQuick

// A round icon button, used for mute. `active` paints it in warning red, so a
// muted output or microphone can't be missed.
Rectangle {
    id: button
    property string icon
    property bool active: false
    signal clicked()

    implicitWidth: 32
    implicitHeight: 32
    radius: 16
    color: active ? Qt.rgba(1, 0.27, 0.23, 0.18) : area.containsMouse ? Style.fillStrong : Style.fill
    Behavior on color { ColorAnimation { duration: 120 } }

    Text {
        anchors.centerIn: parent
        text: button.icon
        font.family: Style.icons
        font.pixelSize: 16
        color: button.active ? Style.red : Style.label
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.clicked()
    }
}
