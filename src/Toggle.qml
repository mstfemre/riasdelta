import QtQuick

// An iOS switch, as in RiasPods: green when on.
Item {
    id: toggle
    property bool checked: false
    signal toggled()

    implicitWidth: 52
    implicitHeight: 32
    opacity: enabled ? 1 : 0.4

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: toggle.checked ? Style.green : Qt.rgba(1, 1, 1, 0.20)
        border.width: 1
        border.color: toggle.checked ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.18)
        Behavior on color { ColorAnimation { duration: 220 } }

        Rectangle {
            width: area.pressed ? 32 : 28
            height: 28
            radius: 14
            y: 2
            x: toggle.checked ? parent.width - width - 2 : 2
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#FFFFFF" }
                GradientStop { position: 1.0; color: "#E6E7EC" }
            }
            Behavior on x { NumberAnimation { duration: 260; easing.type: Easing.OutBack; easing.overshoot: 1.1 } }
            Behavior on width { NumberAnimation { duration: 140 } }
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        anchors.margins: -6
        cursorShape: Qt.PointingHandCursor
        onClicked: toggle.toggled()
    }
}
