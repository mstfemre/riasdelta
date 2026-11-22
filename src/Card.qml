import QtQuick
import QtQuick.Layouts

// One section of the window: a soft glass panel with an icon, a title, an
// optional control on the right of the title, and its content below.
Rectangle {
    id: card
    property string icon
    property string title
    property bool dimmed: false
    default property alias content: body.data
    property alias trailing: trailingSlot.data

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 32
    radius: Math.min(16, theme.radius)
    color: Style.card
    border.color: Style.cardBorder
    border.width: 1

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: card.icon
                font.family: Style.icons
                font.pixelSize: 18
                color: theme.accent
                opacity: card.dimmed ? 0.4 : 1
            }
            Text {
                Layout.fillWidth: true
                text: card.title
                font.family: Style.display
                font.pixelSize: 15
                font.weight: Font.DemiBold
                color: Style.label
                elide: Text.ElideRight
            }
            Item {
                id: trailingSlot
                implicitWidth: childrenRect.width
                implicitHeight: childrenRect.height
            }
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 14
            opacity: card.dimmed ? 0.45 : 1
            enabled: !card.dimmed
            Behavior on opacity { NumberAnimation { duration: 160 } }
        }
    }
}
