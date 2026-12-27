import QtQuick
import EchoPlay

// Text in the theme's font. Setting QGuiApplication's font would not reach Text items that already exist.
Text {
    font.family: Theme.fontFamily
    property int textSize: Theme.tokens.type.body // as designed; the user's size for this part of EchoPlay comes on top
    font.pixelSize: Math.round(textSize * TextSize.scale)
    renderType: Text.NativeRendering
    elide: Text.ElideRight
    style: Theme.glassClear ? Text.Outline : Text.Normal
    styleColor: Theme.glassClear ? Theme.outline(color) : "transparent"
}
