pragma Singleton
import QtQuick

// Colors and type shared by every component, the same as RiasPods: Apple-like
// type (SF Pro when installed, Inter Display as the closest free match) and
// iOS dark-mode neutrals. The accent itself comes from the Omarchy theme.
QtObject {
    readonly property string family: pick(["SF Pro Display", "SF Pro Text", "Inter Display", "Inter", "Noto Sans"])
    readonly property string icons: "JetBrainsMono Nerd Font"

    readonly property color window: Qt.rgba(0.035, 0.035, 0.045, 0.84)
    readonly property color label: Qt.rgba(1, 1, 1, 0.96)
    readonly property color secondary: Qt.rgba(235 / 255, 235 / 255, 245 / 255, 0.62)
    readonly property color tertiary: Qt.rgba(235 / 255, 235 / 255, 245 / 255, 0.34)
    readonly property color separator: Qt.rgba(1, 1, 1, 0.10)
    readonly property color fill: Qt.rgba(1, 1, 1, 0.12)
    readonly property color well: Qt.rgba(0, 0, 0, 0.22)
    readonly property color green: "#30D158"
    readonly property color yellow: "#FFD60A"
    readonly property color red: "#FF453A"

    // Glass panels.
    readonly property color panel: Qt.rgba(1, 1, 1, 0.045)
    readonly property color panelRim: Qt.rgba(1, 1, 1, 0.10)
    readonly property int panelRadius: 16

    function pick(names) {
        const have = Qt.fontFamilies()
        for (let i = 0; i < names.length; i++)
            if (have.indexOf(names[i]) >= 0)
                return names[i]
        return ""
    }
}
