import QtQuick
import QtQuick.Effects
import EchoPlay

// The video, small and blurred, once per frame for all glass panels: each panel samples its own part of it.
// Blurring per panel left a thin bar unblurred and cost a pass per panel. Runs only while a panel shows.
// Theme.blurScale (Settings > Appearance > Blur) is how much; at 0 the panels get the video itself, sharp.
Item {
    id: backdrop

    required property Item source
    property bool active: false
    readonly property bool sharp: Theme.blurScale === 0
    readonly property Item texture: sharp ? frame : result
    readonly property size frameSize: Qt.size(640, 360) // the video's detail is gone after the blur anyway

    ShaderEffectSource {
        id: frame
        visible: false
        sourceItem: backdrop.source
        textureSize: backdrop.sharp ? Qt.size(0, 0) : backdrop.frameSize // 0: every pixel of it
        live: backdrop.active
    }
    MultiEffect {
        id: blurred
        visible: false
        width: backdrop.frameSize.width
        height: backdrop.frameSize.height
        source: frame
        autoPaddingEnabled: false
        blurEnabled: true
        blur: Math.min(1, Theme.blurScale)
        blurMultiplier: Math.max(0, Theme.blurScale - 1) // past blurMax's cap of 64, at no extra cost
        // The token is a CSS blur on a 1280 wide window. MultiEffect's radius reaches about half as far on this
        // half-size frame, so the look needs about twice the token (checked against the boards).
        blurMax: Math.min(64, Theme.tokens.blur.panel * 2.3)
    }
    ShaderEffectSource {
        id: result
        visible: false
        sourceItem: blurred
        textureSize: backdrop.frameSize
        live: backdrop.active && !backdrop.sharp
    }
}
