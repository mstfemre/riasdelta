pragma Singleton
import QtQuick

// Colors and type shared by every component. The accent itself comes from the
// Omarchy theme (the `theme` context property); these are the neutrals around it.
QtObject {
    // Inter is Omarchy's UI face; Inter Display reads better at title sizes.
    readonly property string family: pick(["Inter", "SF Pro Text", "Noto Sans"])
    readonly property string display: pick(["Inter Display", "Inter", "SF Pro Display", "Noto Sans"])
    readonly property string icons: "JetBrainsMono Nerd Font"

    readonly property color window: Qt.rgba(0.035, 0.035, 0.045, 0.84)
    readonly property color card: Qt.rgba(1, 1, 1, 0.055)
    readonly property color cardBorder: Qt.rgba(1, 1, 1, 0.08)
    readonly property color fill: Qt.rgba(1, 1, 1, 0.09)
    readonly property color fillStrong: Qt.rgba(1, 1, 1, 0.16)
    readonly property color label: Qt.rgba(1, 1, 1, 0.95)
    readonly property color secondary: Qt.rgba(235 / 255, 235 / 255, 245 / 255, 0.62)
    readonly property color tertiary: Qt.rgba(235 / 255, 235 / 255, 245 / 255, 0.32)
    readonly property color green: "#30D158"
    readonly property color yellow: "#FFD60A"
    readonly property color red: "#FF453A"

    function pick(names) {
        const have = Qt.fontFamilies()
        for (let i = 0; i < names.length; i++)
            if (have.indexOf(names[i]) >= 0)
                return names[i]
        return ""
    }
}
