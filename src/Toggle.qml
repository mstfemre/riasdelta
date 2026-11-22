import QtQuick

// A switch in the style of the rest of the desktop: the track takes the theme
// accent when on.
Item {
    id: toggle
    property bool checked: false
    signal toggled()

    implicitWidth: 44
    implicitHeight: 26
    opacity: enabled ? 1 : 0.4

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: toggle.checked ? theme.accent : Style.fillStrong
        Behavior on color { ColorAnimation { duration: 140 } }
    }
    Rectangle {
        width: parent.height - 6
        height: width
        radius: width / 2
        y: 3
        x: toggle.checked ? parent.width - width - 3 : 3
        color: toggle.checked && theme.accentForeground === "black" ? "#101012" : "white"
        Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
    }
    MouseArea {
        anchors.fill: parent
        anchors.margins: -6
        cursorShape: Qt.PointingHandCursor
        onClicked: toggle.toggled()
    }
}
