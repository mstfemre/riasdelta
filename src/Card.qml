import QtQuick
import QtQuick.Layouts

// One section of the window: a small-capitals label, then a glass panel with
// the section's rows. Rows are separated by hairlines (`Separator`).
ColumnLayout {
    id: card
    property string title
    property bool dimmed: false
    property string footer
    default property alias content: body.data

    Layout.fillWidth: true
    spacing: 8

    SectionLabel {
        text: card.title
        visible: card.title !== ""
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: body.implicitHeight + 8
        radius: Math.min(Style.panelRadius, Math.max(theme.radius, 8))
        color: Style.panel
        border.color: Style.panelRim
        border.width: 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.085) }
            GradientStop { position: 0.45; color: Qt.rgba(1, 1, 1, 0.035) }
            GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.05) }
        }

        ColumnLayout {
            id: body
            x: 0
            y: 4
            width: parent.width
            spacing: 0
            opacity: card.dimmed ? 0.45 : 1
            enabled: !card.dimmed
            Behavior on opacity { NumberAnimation { duration: 160 } }
        }
    }

    GlassText {
        Layout.fillWidth: true
        visible: card.footer !== ""
        leftPadding: 6
        rightPadding: 6
        text: card.footer
        color: Style.tertiary
        font.pixelSize: 12
        wrapMode: Text.WordWrap
        lineHeight: 1.1
    }
}
