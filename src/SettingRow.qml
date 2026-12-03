import QtQuick
import QtQuick.Layouts

// A row of a panel: a title, an optional line under it, and a control on the right.
Item {
    id: row
    property string title
    property string subtitle
    property color subtitleColor: Style.secondary
    default property alias trailing: slot.data

    Layout.fillWidth: true
    implicitHeight: Math.round(Math.max(54, text.implicitHeight + 22))  // whole pixels keep the hairline below crisp

    ColumnLayout {
        id: text
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.right: slot.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        opacity: row.enabled ? 1 : 0.45
        GlassText {
            Layout.fillWidth: true
            text: row.title
            font.pixelSize: 15
            elide: Text.ElideRight
        }
        GlassText {
            Layout.fillWidth: true
            visible: row.subtitle !== ""
            text: row.subtitle
            color: row.subtitleColor
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
    }
    Item {
        id: slot
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: childrenRect.width
        height: childrenRect.height
    }
}
