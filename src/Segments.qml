import QtQuick
import QtQuick.Layouts

// A glass segmented control with a sliding thumb, as in RiasPods.
Rectangle {
    id: root
    property var options: []      // [{ id, name }]
    property string current: ""
    signal picked(string id)

    readonly property int index: {
        for (let i = 0; i < options.length; i++)
            if (options[i].id === current)
                return i
        return -1
    }
    readonly property real segment: (width - 6) / Math.max(1, options.length)

    Layout.fillWidth: true
    implicitHeight: 40
    radius: height / 2
    color: Style.well
    border.color: Qt.rgba(1, 1, 1, 0.12)

    Rectangle {
        visible: root.index >= 0
        x: 3 + root.index * root.segment
        y: 3
        width: root.segment
        height: parent.height - 6
        radius: height / 2
        color: Qt.rgba(1, 1, 1, 0.24)
        border.color: Qt.rgba(1, 1, 1, 0.38)
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.34) }
            GradientStop { position: 0.6; color: Qt.rgba(1, 1, 1, 0.22) }
        }
        Behavior on x { SpringAnimation { spring: 4.5; damping: 0.38; mass: 0.9 } }
    }

    Row {
        x: 3
        y: 3
        Repeater {
            model: root.options
            delegate: Item {
                required property var modelData
                required property int index
                width: root.segment
                height: root.height - 6
                GlassText {
                    anchors.centerIn: parent
                    width: parent.width - 10
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData.name
                    elide: Text.ElideRight
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: index === root.index ? Style.label : Style.secondary
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.picked(modelData.id)
                }
            }
        }
    }
}
