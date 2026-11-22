import QtQuick
import QtQuick.Layouts

// A segmented picker: one pill per option, the chosen one filled with the accent.
Rectangle {
    id: root
    property var options: []      // [{ id, name }]
    property string current: ""
    signal picked(string id)

    Layout.fillWidth: true
    implicitHeight: 34
    radius: Math.min(10, theme.radius)
    color: Style.fill

    RowLayout {
        anchors.fill: parent
        anchors.margins: 3
        spacing: 3
        Repeater {
            model: root.options
            delegate: Rectangle {
                required property var modelData
                readonly property bool chosen: modelData.id === root.current
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Math.max(0, root.radius - 3)
                color: chosen ? theme.accent : area.containsMouse ? Style.fill : "transparent"
                Behavior on color { ColorAnimation { duration: 120 } }
                Text {
                    anchors.centerIn: parent
                    width: parent.width - 8
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData.name
                    elide: Text.ElideRight
                    font.family: Style.family
                    font.pixelSize: 12
                    font.weight: chosen ? Font.DemiBold : Font.Normal
                    color: chosen ? theme.accentForeground : Style.secondary
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.picked(modelData.id)
                }
            }
        }
    }
}
