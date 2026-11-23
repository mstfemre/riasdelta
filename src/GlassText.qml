import QtQuick

// All text in the window: one face, rendered natively and unhinted, as in RiasPods.
Text {
    color: Style.label
    font.family: Style.family
    font.pixelSize: 14
    renderType: Text.NativeRendering
    font.hintingPreference: Font.PreferNoHinting
}
