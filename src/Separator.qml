import QtQuick
import QtQuick.Layouts

// The hairline between two rows of a panel, inset from the left like iOS lists.
Rectangle {
    Layout.fillWidth: true
    Layout.leftMargin: 18
    implicitHeight: 1
    color: Style.separator
}
