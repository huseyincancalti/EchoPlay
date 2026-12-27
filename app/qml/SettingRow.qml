import QtQuick
import EchoPlay

// One setting: what it is on the left, its control on the right (below the text when the panel is narrow). It shows
// on its own tab, or anywhere while its words match the search.
Item {
    id: row

    required property var settings // SettingsOverlay: tab, search
    required property string tab
    required property string title
    property string description
    property color descriptionColor: colors.textMuted
    // One of the finer settings under a tab's "Detailed settings": it shows once those are open, or when the search finds it.
    property bool detail: false
    default property alias control: holder.data

    readonly property bool narrow: width < 480 * TextSize.scale
    readonly property real inset: detail && !settings.search ? 18 : 0
    readonly property var colors: Theme.colors

    objectName: "settingRow"
    visible: settings.search ? (title + " " + description).toLowerCase().includes(settings.search) : tab === settings.tab && (!detail || settings.detailsOpen)
    width: parent ? parent.width : 0
    height: 1 + 16 + (narrow ? words.height + 12 + holder.height : Math.max(words.height, holder.height)) + 16

    Rectangle {
        width: parent.width
        height: 1
        color: row.colors.hairline
    }
    Rectangle { // they hang on their heading
        visible: row.inset > 0
        width: 2
        height: parent.height
        color: row.colors.controlStrong
    }
    Column {
        id: words
        x: row.inset
        y: row.narrow ? 17 : (row.height + 1 - height) / 2
        width: (row.narrow ? parent.width : parent.width - holder.width - 24) - row.inset
        spacing: 3
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: row.title
            color: row.colors.text
            textSize: Theme.tokens.type.label
            font.weight: Font.Bold
        }
        Label {
            objectName: "settingDescription"
            visible: row.description !== ""
            width: parent.width
            // A folder path has no spaces: Text.Wrap breaks it anywhere when it does not fit. No zero-width space after
            // its separators: the UI font lacks one, and Windows' font fallback for it froze the video ~300 ms to 1.5 s.
            wrapMode: Text.Wrap
            lineHeight: Math.round(18 * TextSize.scale)
            lineHeightMode: Text.FixedHeight
            text: row.description
            color: row.descriptionColor
            textSize: Theme.tokens.type.small
        }
    }
    Item {
        id: holder
        x: row.narrow ? row.inset : parent.width - width
        y: row.narrow ? 17 + words.height + 12 : (row.height + 1 - height) / 2
        width: childrenRect.width
        height: childrenRect.height
    }
}
