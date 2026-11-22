import QtQuick
import QtQuick.Layouts

// A message across the window for something that needs the user: the
// receiver is unplugged, PipeWire must restart once, a permission is missing.
Rectangle {
    id: notice
    property string icon: "\u{F0026}"
    property string text
    property string action
    property color tone: Style.yellow
    property bool busy: false
    signal triggered()

    Layout.fillWidth: true
    implicitHeight: row.implicitHeight + 24
    radius: Math.min(12, theme.radius)
    color: Qt.rgba(tone.r, tone.g, tone.b, 0.12)
    border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.35)

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10
        Text {
            text: notice.icon
            font.family: Style.icons
            font.pixelSize: 16
            color: notice.tone
            Layout.alignment: Qt.AlignTop
        }
        Text {
            Layout.fillWidth: true
            text: notice.text
            wrapMode: Text.WordWrap
            font.family: Style.family
            font.pixelSize: 12
            color: Style.label
            lineHeight: 1.15
        }
        Rectangle {
            visible: notice.action !== ""
            implicitWidth: label.implicitWidth + 20
            implicitHeight: 28
            radius: Math.min(8, theme.radius)
            color: area.containsMouse ? Qt.lighter(notice.tone, 1.1) : notice.tone
            opacity: notice.busy ? 0.5 : 1
            Text {
                id: label
                anchors.centerIn: parent
                text: notice.action
                font.family: Style.family
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: "#111"
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                enabled: !notice.busy
                cursorShape: Qt.PointingHandCursor
                onClicked: notice.triggered()
            }
        }
    }
}
